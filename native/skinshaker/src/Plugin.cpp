#include "Diagnostics.hpp"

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

namespace {

struct PluginState {
    explicit PluginState(const std::filesystem::path& logPath)
        : diagnostics(logPath),
          lifecycleLogger(diagnostics.CreateLogger("lifecycle", spdlog::level::info))
    {
    }

    SkinShaker::Diagnostics diagnostics;
    std::shared_ptr<spdlog::logger> lifecycleLogger;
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

} // namespace

/** [RED4ext lifecycle] Returns the supported RED4ext plugin API version. */
RED4EXT_C_EXPORT uint32_t RED4EXT_CALL Supports()
{
    return RED4EXT_API_VERSION_1;
}

/**
 * [RED4ext lifecycle] Populates pluginInfo with metadata required by the loader.
 * Runtime independence is valid here because we only use RED4ext as a loader.
 */
RED4EXT_C_EXPORT void RED4EXT_CALL Query(RED4ext::v1::PluginInfo* pluginInfo)
{
    pluginInfo->name = L"SkinShaker";
    pluginInfo->author = L"mibli";
    pluginInfo->version = RED4EXT_V1_SEMVER(0, 0, 0);
    pluginInfo->runtime = RED4EXT_V1_RUNTIME_VERSION_INDEPENDENT;
    pluginInfo->sdk = RED4EXT_V1_SDK_VERSION_CURRENT;
}

/**
 * [RED4ext lifecycle] Initializes diagnostics and reports the native scaffold's
 * status. On unload, releases the module loggers and drains the logging worker
 * before the DLL can be unloaded. Returns false on initialization failure.
 */
RED4EXT_C_EXPORT bool RED4EXT_CALL Main(RED4ext::v1::PluginHandle pluginHandle,
                                        RED4ext::v1::EMainReason reason,
                                        const RED4ext::v1::Sdk* sdk)
{
    try {
        if (reason == RED4ext::v1::EMainReason::Unload) {
            std::unique_ptr<PluginState> state(std::exchange(pluginState, nullptr));

            if (state) {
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
            "SkinShaker native initialized; IronFixer linked (scaffold only).");
        state->lifecycleLogger->flush();
        pluginState = state.release();

        return true;
    } catch (const std::exception& error) {
        // The loader logger is the fallback when the native sink cannot start.
        // Never call it from the async logging worker.
        sdk->logger->ErrorF(pluginHandle, "[lifecycle] SkinShaker: %s", error.what());

        return false;
    }
}
