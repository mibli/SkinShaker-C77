#include "Diagnostics.hpp"
#include "ExecutionHost.hpp"
#include "RecordProbe.hpp"

#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <ironfixer/BuildStage.hpp>

// Common.hpp selects the SDK header-only implementation before the API headers.
#include <RED4ext/Common.hpp>

#include <RED4ext/Api/ApiVersion.hpp>
#include <RED4ext/Api/v1/EMainReason.hpp>
#include <RED4ext/Api/v1/PluginInfo.hpp>
#include <RED4ext/Api/v1/Runtime.hpp>
#include <RED4ext/Api/v1/Sdk.hpp>
#include <RED4ext/Api/v1/Version.hpp>
#include <RED4ext/GameStates.hpp>

namespace {

struct PluginState {
    explicit PluginState(const std::filesystem::path& logPath)
        : diagnostics(logPath),
          lifecycleLogger(diagnostics.CreateLogger("lifecycle", spdlog::level::info)),
          probeLogger(diagnostics.CreateLogger("ironfixer", spdlog::level::info))
    {
    }

    SkinShaker::Diagnostics diagnostics;
    std::shared_ptr<spdlog::logger> lifecycleLogger;
    std::shared_ptr<spdlog::logger> probeLogger;
    SkinShaker::ExecutionHost execution;
    bool probeCompleted = false;
};

// RED4ext owns the load/unload boundary. Do not join the logging worker from
// a static destructor under the Windows loader lock if the process terminates.
PluginState* pluginState = nullptr;

std::filesystem::path GetLogPath(RED4ext::v1::PluginHandle pluginHandle)
{
    std::wstring modulePath(32768, L'\0');
    const auto length =
        GetModuleFileNameW(pluginHandle, modulePath.data(), static_cast<DWORD>(modulePath.size()));

    if (length == 0 || length == modulePath.size()) {
        throw std::runtime_error("Could not resolve SkinShaker's DLL path.");
    }

    modulePath.resize(length);

    return std::filesystem::path(modulePath).parent_path() / L"SkinShaker.log";
}

// [Temporary] Running is the SDK's post-initialization game-state callback.
// Keep the probe synchronous with the game callback; only the logger's sink is async.
bool OnRunning(RED4ext::CGameApplication*)
{
    if (!pluginState || pluginState->probeCompleted) {
        return true;
    }

    pluginState->probeCompleted = true;

    try {
        SkinShaker::RunRecordViewProbe(*pluginState->probeLogger);
    } catch (const std::exception& error) {
        pluginState->probeLogger->error("Record view probe failed: {}", error.what());
        pluginState->probeLogger->flush();
    }

    return true;
}

} // namespace

/** [RED4ext lifecycle] Returns the supported RED4ext plugin API version. */
RED4EXT_C_EXPORT uint32_t RED4EXT_CALL Supports()
{
    return RED4EXT_API_VERSION_1;
}

/**
 * [RED4ext lifecycle] Populates pluginInfo with metadata required by the loader.
 * The native record views uses version-specific SDK engine interfaces.
 */
RED4EXT_C_EXPORT void RED4EXT_CALL Query(RED4ext::v1::PluginInfo* pluginInfo)
{
    pluginInfo->name = L"SkinShaker";
    pluginInfo->author = L"mibli";
    pluginInfo->version = RED4EXT_V1_SEMVER(0, 0, 0);
    pluginInfo->runtime = RED4EXT_V1_RUNTIME_VERSION_2_51;
    pluginInfo->sdk = RED4EXT_V1_SDK_VERSION_CURRENT;
}

/**
 * [RED4ext lifecycle] Initializes diagnostics and the domain worker, and registers the one-shot
 * record view probe. On unload, stops the value-operation host before draining diagnostics.
 * Returns false on initialization failure.
 */
RED4EXT_C_EXPORT bool RED4EXT_CALL Main(RED4ext::v1::PluginHandle pluginHandle,
                                        RED4ext::v1::EMainReason reason,
                                        const RED4ext::v1::Sdk* sdk)
{
    try {
        if (reason == RED4ext::v1::EMainReason::Unload) {
            std::unique_ptr<PluginState> state(std::exchange(pluginState, nullptr));

            if (state) {
                state->execution.Join();
                state->lifecycleLogger->info("SkinShaker native shutting down.");
                state->lifecycleLogger->flush();
            }

            return true;
        }

        if (IronFixer::GetBuildStage() != IronFixer::BuildStage::Scaffold) {
            throw std::runtime_error("Unexpected IronFixer build stage.");
        }

        auto state = std::make_unique<PluginState>(GetLogPath(pluginHandle));
        state->lifecycleLogger->info(
            "SkinShaker native initialized; execution host running; record view probe enabled.");
        state->lifecycleLogger->flush();

        RED4ext::v1::GameState runningState{
            .OnEnter = OnRunning, .OnUpdate = nullptr, .OnExit = nullptr};

        if (!sdk->gameStates->Add(pluginHandle, RED4ext::EGameStateType::Running, &runningState)) {
            throw std::runtime_error(
                "Could not register the record view probe's Running callback.");
        }

        pluginState = state.release();

        return true;
    } catch (const std::exception& error) {
        // The loader logger is the fallback when the native sink cannot start.
        // Never call it from the async logging worker.
        sdk->logger->ErrorF(pluginHandle, "[lifecycle] SkinShaker: %s", error.what());

        return false;
    }
}
