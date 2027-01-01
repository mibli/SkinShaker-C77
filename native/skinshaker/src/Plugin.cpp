#include "Diagnostics.hpp"
#include "EngineNotificationBridge.hpp"
#include "ExecutionHost.hpp"
#include "ResolutionCoordinator.hpp"

#include <chrono>
#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <ironfixer/BuildStage.hpp>
#include <ironfixer/ComponentApplication.hpp>
#include <ironfixer/NativeFlightRegistry.hpp>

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
          notificationLogger(diagnostics.CreateLogger("notifications", spdlog::level::debug)),
          resolutionLogger(diagnostics.CreateLogger("resolution", spdlog::level::debug)),
          resolution(flights->GetRequestFactory(), native.GetPoster(), resolutionLogger)
    {
    }

    SkinShaker::Diagnostics diagnostics;
    std::shared_ptr<spdlog::logger> lifecycleLogger;
    std::shared_ptr<spdlog::logger> notificationLogger;
    std::shared_ptr<spdlog::logger> resolutionLogger;
    IronFixer::NativeExecutionBoundary native;
    std::unique_ptr<SkinShaker::ExecutionHost> execution;
    // Native flight retirement remains independent of session visibility.
    std::unique_ptr<IronFixer::NativeFlightRegistry> flights =
        std::make_unique<IronFixer::NativeFlightRegistry>();
    SkinShaker::LifecycleCoordinator lifecycle;
    SkinShaker::EngineNotificationBridge notifications;
    SkinShaker::ResolutionCoordinator resolution;
    bool resolutionDirty = false;
    bool contextWarning = false;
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

// [Temporary, VerifiedEngineContext] Diagnostic only: a missing declaration must not disable
// the already validated appearance pipeline. The async sink owns the formatted messages.
void LogPreviewLoaderCapabilities(spdlog::logger& sink)
{
    try {
        const auto inspection = IronFixer::InspectPreviewLoaderCapabilities();
        std::size_t missingTargets = 0;
        std::size_t methods = 0;
        std::size_t properties = 0;
        for (const auto& target : inspection.targets) {
            missingTargets += !target.found;
            sink.info("[Temporary] [PLI] target; requested={}; found={}; resolved={}; "
                      "source={}",
                      target.requested, target.found, target.resolvedName, target.source);
        }

        for (const auto& type : inspection.classes) {
            methods += type.methods.size();
            properties += type.properties.size();
            sink.info("[Temporary] [PLI] class; name={}; parent={}; native={}; abstract={}; "
                      "declaredMethods={}; capturedMethods={}; declaredProperties={}; "
                      "capturedProperties={}",
                      type.name, type.parent, type.native, type.abstract, type.declaredMethods,
                      type.methods.size(), type.declaredProperties, type.properties.size());

            for (const auto& method : type.methods) {
                sink.info(
                    "[Temporary] [PLI] method; class={}; declaringClass={}; name={}; "
                    "fullName={}; signature={}; parameters=[{}]; native={}; static={}; public={}; "
                    "protected={}; private={}; event={}; const={}",
                    type.name, method.declaringClass, method.name, method.fullName,
                    method.signature, method.parameters, method.native, method.staticMethod,
                    method.publicMethod, method.protectedMethod, method.privateMethod, method.event,
                    method.constMethod);
            }

            for (const auto& property : type.properties) {
                sink.info("[Temporary] [PLI] property; class={}; declaringClass={}; name={}; "
                          "type={}; scripted={}; public={}; protected={}; private={}; "
                          "notSerializable={}; overriding={}",
                          type.name, property.declaringClass, property.name, property.type,
                          property.scripted, property.publicProperty, property.protectedProperty,
                          property.privateProperty, property.notSerializable, property.overriding);
            }
        }

        for (const auto& method : inspection.globals) {
            sink.info("[Temporary] [PLI] global; name={}; fullName={}; signature={}; "
                      "parameters=[{}]; native={}; static={}; public={}; protected={}; "
                      "private={}; event={}; const={}",
                      method.name, method.fullName, method.signature, method.parameters,
                      method.native, method.staticMethod, method.publicMethod,
                      method.protectedMethod, method.privateMethod, method.event,
                      method.constMethod);
        }

        sink.info("[Temporary] [PLI] Preview loader capabilities; available={}; targets={}; "
                  "missingTargets={}; classes={}; methods={}; properties={}; "
                  "nativeTypesScanned={}/{}; globalFunctionsScanned={}/{}; globalMatches={}; "
                  "truncated={}; missingDeclarations={}; invoked=0; attempted=0; thread={}",
                  inspection.available, inspection.targets.size(), missingTargets,
                  inspection.classes.size(), methods, properties, inspection.nativeTypesScanned,
                  inspection.nativeTypes, inspection.globalFunctionsScanned,
                  inspection.globalFunctions, inspection.globals.size(), inspection.truncated,
                  inspection.missingDeclarations, GetCurrentThreadId());
    } catch (const std::exception& error) {
        sink.warn("[Temporary] [PLI] inspection failed; error={}; invoked=0; attempted=0",
                  error.what());
    } catch (...) {
        sink.warn("[Temporary] [PLI] inspection failed; invoked=0; attempted=0");
    }
}

// [MainThread] Run once before draining queued notifications or submitting any work.
bool StartAppearanceProcessing(PluginState& state)
{
    try {
        bool compatible = true;

        for (const auto& finding : IronFixer::CheckComponentCalls()) {
            if (finding.status == IronFixer::ComponentCallStatus::OptionalTail) {
                state.resolutionLogger->debug("Optional trailing inputs for {}.{}; found {}",
                                              finding.component, finding.expected, finding.actual);
            } else {
                compatible = false;
                state.lifecycleLogger->error("Incompatible {}.{}; found {}", finding.component,
                                             finding.expected, finding.actual);
            }
        }

        if (compatible && state.flights->Activate()) {
            state.execution = std::make_unique<SkinShaker::ExecutionHost>();
            LogPreviewLoaderCapabilities(*state.resolutionLogger);
            return true;
        }

        if (compatible) {
            state.lifecycleLogger->error("Native flight context activation failed.");
        }
    } catch (const std::exception& error) {
        state.lifecycleLogger->error("Appearance startup failed: {}", error.what());
    }

    state.notifications.Close(state.lifecycle);
    state.flights->CloseAdmission();
    state.native.Close();
    state.lifecycleLogger->error("SkinShaker disabled for this session.");
    return false;
}

// E01 and Qc validate reads on Running entry/update with matching thread identity.
// Only this verified context is allowed to pump the native value-request queue.
bool OnRunning(RED4ext::CGameApplication*)
{
    if (!pluginState || !pluginState->native.Activate()) {
        return true;
    }

    auto& state = *pluginState;

    try {
        state.lifecycleLogger->info("Native execution context activated; thread={}",
                                    GetCurrentThreadId());
    } catch (const std::exception& error) {
        state.lifecycleLogger->error("Native context activation failed: {}", error.what());
    }

    return true;
}

bool OnRunningUpdate(RED4ext::CGameApplication*)
{
    if (!pluginState) {
        return true;
    }

    auto& state = *pluginState;

    try {
        // A count budget limits work per callback, not the latency of a native call itself.
        const auto result = state.native.Pump(0);

        if (result.status == IronFixer::NativePumpStatus::Active) {
            if (!state.execution) {
                if (!StartAppearanceProcessing(state)) {
                    return false;
                }

                state.lifecycleLogger->info(
                    "Component calls validated, appearance worker started.");
            }

            auto& execution = *state.execution;

            // Coalesce accepted changes until ingress is drained. No idle observation or
            // resubmission; target/demand stop callbacks invalidate accepted requests immediately.
            if (state.notifications.Drain(state.lifecycle, *state.notificationLogger,
                                          state.resolutionDirty)) {
                if (state.lifecycle.SessionReady()) {
                    SkinShaker::EngineNotificationBridge::SampleAssemblies(execution);
                }

                if (std::exchange(state.resolutionDirty, false)) {
                    state.resolution.Synchronize(state.lifecycle, execution);
                }

                // [Temporary] Optional explicit CET command, consumed only after lifecycle ingress.
                if (auto command = state.notifications.TakeSelectionCommand()) {
                    if (state.resolution.DuplicateMeshOutstanding() &&
                        command->kind != SkinShaker::AppearanceCommandKind::ProbeMeshResource) {
                        command->reply->Publish("[DMR] Use dmr_restore before other commands.");
                    } else if (command->kind == SkinShaker::AppearanceCommandKind::Query) {
                        state.resolution.QueryEquipped(command->slot, state.lifecycle, execution,
                                                       command->reply);
                    } else if (command->kind == SkinShaker::AppearanceCommandKind::Restore) {
                        state.resolution.RestoreMaterials(state.lifecycle, command->reply);
                    } else if (command->kind == SkinShaker::AppearanceCommandKind::ClearIntent) {
                        state.resolution.ClearIntent(execution, command->reply);
                    } else if (command->kind ==
                               SkinShaker::AppearanceCommandKind::ProbeMeshResource) {
                        RED4ext::CName action;
                        action.hash = command->definition;
                        RED4ext::CName component;
                        component.hash = command->component;
                        // [Temporary] AXL10b. Report after dequeue, outside the ingress lock.
                        using namespace std::chrono;
                        const auto begin = steady_clock::now();

                        if (command->ingressThread) {
                            state.resolutionLogger->info(
                                "[Temporary] [AXL10b] begin step={} ingressThread={} updateThread={} "
                                "ingressUs={} queueUs={}",
                                component.hash, command->ingressThread, GetCurrentThreadId(),
                                duration_cast<microseconds>(command->queued - command->entered).count(),
                                duration_cast<microseconds>(begin - command->queued).count());
                        }

                        state.resolution.ProbeMeshResource(
                            {.action = action, .component = component}, state.lifecycle, execution,
                            command->reply);

                        if (command->ingressThread) {
                            const auto elapsed = steady_clock::now() - begin;
                            state.resolutionLogger->info(
                                "[Temporary] [AXL10b] end step={} executionUs={}", component.hash,
                                duration_cast<microseconds>(elapsed).count());
                        }
                    } else {
                        RED4ext::CName definition;
                        definition.hash = command->definition;
                        RED4ext::CName component;
                        component.hash = command->component;
                        RED4ext::CName appearance;
                        appearance.hash = command->meshAppearance;
                        state.resolution.SelectEquipped(
                            command->slot, RED4ext::TweakDBID(command->partSlot), definition,
                            state.lifecycle, execution, command->reply,
                            command->kind == SkinShaker::AppearanceCommandKind::Apply,
                            command->kind == SkinShaker::AppearanceCommandKind::SetIntent ||
                                command->kind == SkinShaker::AppearanceCommandKind::ProbeVisibility,
                            command->kind == SkinShaker::AppearanceCommandKind::ProbeVisibility,
                            component, appearance,
                            command->kind == SkinShaker::AppearanceCommandKind::PlanResources ||
                                command->kind ==
                                    SkinShaker::AppearanceCommandKind::ApplyCorrespondence,
                            command->kind ==
                                SkinShaker::AppearanceCommandKind::ApplyCorrespondence);
                    }
                }

                state.resolution.ProgressMeshTrial(state.lifecycle);
                static_cast<void>(state.native.Pump(1));
            }

            static_cast<void>(state.flights->Poll(1));
        }

        if (result.status == IronFixer::NativePumpStatus::WrongThread && !state.contextWarning) {
            state.contextWarning = true;
            state.lifecycleLogger->warn("Native execution skipped: Running update thread differs "
                                        "from entry; waiting for the verified context.");
        }
    } catch (const std::exception& error) {
        state.lifecycleLogger->error("Native execution pump failed: {}", error.what());
    }

    // Preserve the Running update callback for later worker requests.
    return false;
}

bool OnRunningExit(RED4ext::CGameApplication*)
{
    if (pluginState) {
        pluginState->notifications.Close(pluginState->lifecycle);
        pluginState->resolution.Close(pluginState->native.Pump(0).status ==
                                      IronFixer::NativePumpStatus::Active);
        pluginState->flights->CloseAdmission();
        pluginState->native.Close();
        pluginState->lifecycleLogger->info(
            "Native execution context closed; resource flights drained={}.",
            pluginState->flights->IsDrained());
        pluginState->lifecycleLogger->flush();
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
 * [RED4ext lifecycle] Initializes diagnostics and registers the one-shot
 * native execution context. On unload, cancels the value-operation host, closes native admission
 * and joins the worker before draining diagnostics. Pending native backing has a temporary
 * process-exit fallback; this is not a general native-job shutdown protocol.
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
                state->notifications.Close(state->lifecycle);
                state->resolution.Close(state->native.Pump(0).status ==
                                        IronFixer::NativePumpStatus::Active);
                if (state->execution) {
                    state->execution->RequestShutdown();
                }

                state->flights->CloseAdmission();
                state->native.Close();

                if (state->execution) {
                    state->execution->Join();
                }

                if (!state->flights->IsDrained()) {
                    // [Temporary] No proven Running-exit drain yet. Preserve at most one
                    // registry until process exit, never block or destroy in-flight
                    // backing on an unverified thread.
                    state->lifecycleLogger->warn("Native context exited early; retaining "
                                                 "undrained backing until process exit.");
                    [[maybe_unused]] auto* retained = state->flights.release();
                }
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
            "SkinShaker initialized, awaiting component validation; "
            "MGB/MCV/MGB2/MFI/RFI/ACI/MRB/ABP/ABL/ABR/ALE/ARR/CCC/SCR/RCE/CCR/CRP/CBA/CDA/DFI/RSE/"
            "RCR/RCP/RCA/UCC/CSC/ACD/NCI "
            "mixed batch, compatibility comparison and shared-appearance round trip probes "
            "available.");
        state->lifecycleLogger->flush();

        RED4ext::v1::GameState runningState{
            .OnEnter = OnRunning, .OnUpdate = OnRunningUpdate, .OnExit = OnRunningExit};

        if (!sdk->gameStates->Add(pluginHandle, RED4ext::EGameStateType::Running, &runningState)) {
            throw std::runtime_error(
                "Could not register the native execution context's Running callbacks.");
        }

        if (!SkinShaker::EngineNotificationBridge::Register()) {
            throw std::runtime_error("Could not register the SkinShaker notification ingress.");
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
