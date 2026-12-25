#include "DependentFlightProbe.hpp"

#include <RED4ext/Buffer.hpp>
#include <RED4ext/JobQueue.hpp>
#include <RED4ext/Package.hpp>
#include <RED4ext/Scripting/Natives/Generated/appearance/AppearanceDefinition.hpp>
#include <RED4ext/Scripting/Natives/Generated/appearance/AppearanceResource.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/IComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/MeshComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/SkinnedMeshComponent.hpp>

#include <chrono>
#include <shared_mutex>

namespace SkinShaker {
namespace {

using Clock = std::chrono::steady_clock;
constexpr std::uint32_t maximumProbeBytes = 1024 * 1024;
constexpr std::ptrdiff_t maximumChunks = 256;
constexpr std::ptrdiff_t maximumRoots = 128;

// [Temporary] The SDK's dependent closure owns only a plain completion signal, not backing.
// A release store is the last operation that accesses this signal; it is not a DLL unload fence.
void ScheduleFence(const RED4ext::JobHandle& job, const std::shared_ptr<std::atomic_bool>& signal)
{
    RED4ext::JobQueue queue;
    queue.Wait(job);
    queue.Dispatch([signal]() noexcept { signal->store(true, std::memory_order_release); });
}

template <class... Args>
void Trace(spdlog::logger& logger, spdlog::format_string_t<Args...> format, Args&&... args) noexcept
{
    try {
        logger.info(format, std::forward<Args>(args)...);
        logger.flush();
    } catch (...) {
        return;
    }
}

template <class T> std::ptrdiff_t SpanCount(const RED4ext::Span<T>& span)
{
    if (!span.Data() && !span.endPtr) {
        return 0;
    }

    return span.Data() && span.endPtr ? span.Size() : -1;
}

template <class T> const RED4ext::CClass* CheckedClass(RED4ext::CRTTISystem& rtti)
{
    const auto* type = rtti.GetClass(T::NAME);
    return type && type->GetSize() == sizeof(T) ? type : nullptr;
}

RED4ext::appearance::AppearanceDefinition*
FindDefinition(const RED4ext::appearance::AppearanceResource& app)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    const auto* expected =
        rtti ? CheckedClass<RED4ext::appearance::AppearanceDefinition>(*rtti) : nullptr;
    if (!expected || app.appearances.Size() > 128) {
        return nullptr;
    }

    // Same exact named control as H/I; no inference from a seed or visual tag.
    const RED4ext::CName selected("default");
    RED4ext::appearance::AppearanceDefinition* match = nullptr;
    for (const auto& definition : app.appearances) {
        const auto* actual = definition ? definition->GetType() : nullptr;
        if (!actual || !actual->IsA(expected) ||
            actual->GetSize() < sizeof(RED4ext::appearance::AppearanceDefinition)) {
            return nullptr;
        }

        if (definition->name == selected) {
            if (match || !definition->parentAppearance.IsNone()) {
                return nullptr;
            }
            match = definition.GetPtr();
        }
    }

    return match;
}

/** [Temporary] All SDK owners reside exclusively in the registry's non-movable model.
 * Member order is significant: loader/results destruct before layout views, copy, provider.
 * Jobs only signal; Running alone reads results and releases SDK ownership.
 */
struct DependentBacking {
    IronFixer::ResourceFlight provider;
    RED4ext::SharedPtr<RED4ext::DeferredDataBufferCopyToken> copy;
    RED4ext::EntityLayout layout;
    RED4ext::SharedPtr<RED4ext::PackageObjectLoader> loader;
    std::shared_ptr<std::atomic_bool> copyFence = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> packageFence = std::make_shared<std::atomic_bool>(false);
    DependentSnapshot snapshot;
    std::optional<DependentFailure> error;
    std::optional<IronFixer::ResourceReadError> resourceError;
    bool pendingLogged = false;
    bool fenceLogged = false;
    bool timeoutLogged = false;
    Clock::time_point submittedAt{};

    void Submit(const std::string& path, const std::string& label, spdlog::logger& logger)
    {
        Trace(logger, "[Temporary] [RF+] {} provider submit; path={}; thread={}", label, path,
              GetCurrentThreadId());
        submittedAt = Clock::now();
        provider.Submit(path);
        Trace(logger, "[Temporary] [RF+] {} provider submitted; status={}", label,
              static_cast<unsigned>(provider.GetStatus()));
    }

    bool StartCopy(const IronFixer::LifecycleToken& token, const bool maySubmit,
                   DependentObservation& observation, const std::string& label,
                   spdlog::logger& logger)
    {
        if (!provider.IsFinished()) {
            return false;
        }
        if (!maySubmit || token.stop_requested()) {
            return true;
        }

        auto checked = provider.Read(RED4ext::appearance::AppearanceResource::NAME);
        if (const auto* failure = std::get_if<IronFixer::ResourceReadError>(&checked)) {
            resourceError = *failure;
            return true;
        }

        const auto* resource = std::get<const RED4ext::CResource*>(checked);
        auto* rtti = RED4ext::CRTTISystem::Get();
        // ResourceFlight::Read checked actual IsA; additionally verify our SDK base layout.
        if (!rtti || !CheckedClass<RED4ext::appearance::AppearanceResource>(*rtti)) {
            error = DependentFailure::DefinitionUnavailable;
            return true;
        }

        const auto& app = static_cast<const RED4ext::appearance::AppearanceResource&>(*resource);
        auto* definition = FindDefinition(app);
        if (!definition) {
            error = DependentFailure::DefinitionUnavailable;
            return true;
        }

        // Match H's nonblocking preflight; do not hold the source lock across LoadCopyAsync.
        RED4ext::DeferredDataBufferState sourceState;
        {
            const std::shared_lock lock(definition->compiledData.lock, std::try_to_lock);
            if (!lock.owns_lock() ||
                definition->compiledData.state == RED4ext::DeferredDataBufferState::Loading) {
                error = DependentFailure::SourceBusy;
                return true;
            }
            const auto& source = definition->compiledData;
            if (source.state == RED4ext::DeferredDataBufferState::Loaded &&
                (!source.raw || !source.raw->data || !source.raw->size)) {
                error = DependentFailure::LayoutInvalid;
                return true;
            }
            sourceState = source.state;
        }

        Trace(
            logger,
            "[Temporary] [RF+] {} source checked; definition=default; state={}; providerOwned=true",
            label, static_cast<unsigned>(sourceState));
        Trace(logger, "[Temporary] [RF+] {} copy submit begin; thread={}", label,
              GetCurrentThreadId());
        if (!maySubmit || token.stop_requested()) {
            return true;
        }

        // From this point an exception/null token is ambiguous, not a completion fence.
        observation.phase = DependentPhase::Unfenced;
        submittedAt = Clock::now();
        copy = definition->compiledData.LoadCopyAsync();
        if (!copy) {
            Trace(logger, "[Temporary] [RF+] {} copy returned no token; backing quarantined",
                  label);
            return false;
        }

        // SDK OnLoaded uses precisely this public job dependency; avoid the wrapper's
        // extra copy-token reference in the closure so registry controls SDK retirement.
        ScheduleFence(copy->job, copyFence);
        observation.signal = copyFence;
        observation.phase = DependentPhase::Copy;
        pendingLogged = false;
        fenceLogged = false;
        Trace(logger, "[Temporary] [RF+] {} copy submitted; submitUs={}; fenceObserved={}", label,
              std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - submittedAt)
                  .count(),
              observation.FenceObserved());
        return false;
    }

    bool ParseCopy()
    {
        const auto& raw = copy->raw;
        if (!raw || !raw->data || raw->size < 16 || raw->size > maximumProbeBytes) {
            error = DependentFailure::LayoutInvalid;
            return false;
        }

        RED4ext::EntityLayoutLoader reader(*raw);
        layout.package = {};
        reader.Load(layout);
        const auto& package = layout.package;
        if (!package.buffer || !package.size || package.size > raw->size || package.version != 4 ||
            layout.rootIndex != -1) {
            error = DependentFailure::LayoutInvalid;
            return false;
        }

        const auto roots = SpanCount(package.root);
        const auto chunks = SpanCount(package.chunks);
        const auto imports = SpanCount(package.imports);
        const auto names = SpanCount(package.names);
        const auto cruids = SpanCount(layout.cruids);

        // Restrict extraction to the proven passive v4, root-entity-free layout family.
        if (roots <= 0 || roots > maximumRoots || chunks < roots || chunks > maximumChunks ||
            imports < 0 || imports > maximumChunks || names < 0 || names > 4 * maximumChunks ||
            cruids < 0 || cruids > maximumChunks) {
            error = DependentFailure::LayoutInvalid;
            return false;
        }

        snapshot.rawBytes = raw->size;
        snapshot.packageBytes = package.size;
        snapshot.version = package.version;
        snapshot.rootIndex = layout.rootIndex;
        snapshot.roots = static_cast<std::uint32_t>(roots);
        snapshot.chunks = static_cast<std::uint32_t>(chunks);
        snapshot.imports = static_cast<std::uint32_t>(imports);
        return true;
    }

    bool StartPackage(const IronFixer::LifecycleToken& token, bool maySubmit,
                      DependentObservation& observation, const std::string& label,
                      spdlog::logger& logger)
    {
        if (!maySubmit || token.stop_requested()) {
            return true;
        }

        RED4ext::PackageObjectLoaderParameter params(layout);
        params.disableImports = true;
        params.disablePreInitialization = true;
        params.disablePostLoad = true;
        loader = RED4ext::MakeShared<RED4ext::PackageObjectLoader>(params);
        if (!loader || !loader->disableImports || !loader->disablePreInitialization ||
            !loader->disablePostLoad) {
            error = DependentFailure::LoaderUnavailable;
            return true;
        }

        Trace(logger,
              "[Temporary] [RF+] {} package submit begin; roots={}; chunks={}; passive=true; "
              "thread={}",
              label, snapshot.roots, snapshot.chunks, GetCurrentThreadId());
        if (!maySubmit || token.stop_requested()) {
            return true;
        }

        observation.phase = DependentPhase::Unfenced;
        submittedAt = Clock::now();
        const auto job = loader->LoadAsync();
        ScheduleFence(job, packageFence);
        observation.signal = packageFence;
        observation.phase = DependentPhase::Package;
        pendingLogged = false;
        fenceLogged = false;
        Trace(logger, "[Temporary] [RF+] {} package submitted; submitUs={}; fenceObserved={}",
              label,
              std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - submittedAt)
                  .count(),
              observation.FenceObserved());
        return false;
    }

    bool Poll(const IronFixer::LifecycleToken& token, bool maySubmit, bool extract,
              DependentObservation& observation, const std::string& label, spdlog::logger& logger)
    {
        if (observation.phase == DependentPhase::Provider) {
            return StartCopy(token, maySubmit, observation, label, logger);
        }

        if (observation.phase == DependentPhase::Unfenced) {
            return false;
        }

        const bool package = observation.phase == DependentPhase::Package;
        const char* stage = package ? "package" : "copy";
        if (!observation.FenceObserved()) {
            if (!pendingLogged) {
                pendingLogged = true;
                Trace(logger, "[Temporary] [RF+] {} {} pending; cancelled={}; backing retained",
                      label, stage, token.stop_requested());
            }
            return false;
        }

        // Extra ownership must not outlive the source/copy dependencies (same guard as I).
        const auto uses = package ? loader.GetUseCount() : copy.GetUseCount();
        if (!fenceLogged) {
            fenceLogged = true;
            Trace(logger,
                  "[Temporary] [RF+] {} {} fence; uses={}; cancelled={}; providerOwned=true; "
                  "copyOwned={}; loaderOwned={}; thread={}",
                  label, stage, uses, token.stop_requested(), bool(copy), bool(loader),
                  GetCurrentThreadId());
        }
        if (uses != 1) {
            return false;
        }

        Trace(logger,
              "[Temporary] [RF+] {} {} fence ready for native retirement/progression; uses={}; "
              "cancelled={}",
              label, stage, uses, token.stop_requested());
        if (package) {
            return true;
        }

        if (!maySubmit || token.stop_requested()) {
            Trace(logger,
                  "[Temporary] [RF+] {} copy retired without package submission; cancelled={}",
                  label, token.stop_requested());
            return true;
        }

        if (!ParseCopy()) {
            return true;
        }

        Trace(logger,
              "[Temporary] [RF+] {} copied layout; rawBytes={}; packageBytes={}; version={}; "
              "roots={}; chunks={}; imports={}",
              label, snapshot.rawBytes, snapshot.packageBytes, snapshot.version, snapshot.roots,
              snapshot.chunks, snapshot.imports);
        return !extract || StartPackage(token, maySubmit, observation, label, logger);
    }

    DependentRead Capture()
    {
        if (resourceError) {
            return *resourceError;
        }
        if (error) {
            return *error;
        }

        snapshot.nativeThread = GetCurrentThreadId();
        if (!loader) {
            return snapshot;
        }

        snapshot.results = loader->results.Size();
        snapshot.tableObjects = loader->tableReader.objects.Size();
        const auto importCount = loader->tableReader.resources.Size();
        if (snapshot.results != snapshot.roots || snapshot.tableObjects > maximumChunks ||
            importCount > maximumChunks ||
            (loader->errorReporter && loader->errorReporter->hasErrors)) {
            return DependentFailure::ResultsInvalid;
        }

        for (const auto& resource : loader->tableReader.resources) {
            snapshot.heldImports += resource ? 1U : 0U;
        }
        if (snapshot.heldImports) {
            return DependentFailure::ResultsInvalid;
        }

        auto* rtti = RED4ext::CRTTISystem::Get();
        if (!rtti) {
            return DependentFailure::ResultsInvalid;
        }

        const auto* componentType = CheckedClass<RED4ext::ent::IComponent>(*rtti);
        const auto* meshType = CheckedClass<RED4ext::ent::MeshComponent>(*rtti);
        const auto* skinnedType = CheckedClass<RED4ext::ent::SkinnedMeshComponent>(*rtti);
        if (!componentType || !meshType || !skinnedType) {
            return DependentFailure::ResultsInvalid;
        }

        const auto captureMesh = [this](const auto& mesh) {
            if (!snapshot.meshes) {
                snapshot.firstMeshHash = mesh.mesh.path.hash;
                snapshot.firstMeshAppearanceHash = mesh.meshAppearance.hash;
                snapshot.firstMeshMask = mesh.chunkMask;
            }
            ++snapshot.meshes;
        };

        for (const auto& handle : loader->results) {
            const auto* type = handle ? handle->GetType() : nullptr;
            if (!type || !type->IsA(componentType) ||
                type->GetSize() < sizeof(RED4ext::ent::IComponent)) {
                return DependentFailure::ResultsInvalid;
            }
            const auto& component = static_cast<const RED4ext::ent::IComponent&>(*handle);
            if (component.owner != nullptr) {
                return DependentFailure::ResultsInvalid;
            }
            ++snapshot.components;

            if (type->IsA(meshType) && type->GetSize() >= sizeof(RED4ext::ent::MeshComponent)) {
                captureMesh(static_cast<const RED4ext::ent::MeshComponent&>(component));
            } else if (type->IsA(skinnedType) &&
                       type->GetSize() >= sizeof(RED4ext::ent::SkinnedMeshComponent)) {
                captureMesh(static_cast<const RED4ext::ent::SkinnedMeshComponent&>(component));
            }
        }

        return snapshot;
    }
};

} // namespace

bool PinDependentProbeModule()
{
    static wchar_t moduleAnchor = L'\0';
    HMODULE module = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_PIN,
                              &moduleAnchor, &module) != FALSE;
}

DependentRequest
MakeDependentProbeRequest(const IronFixer::NativeFlightRegistry::RequestFactory& factory,
                          IronFixer::PostNativeTask native,
                          const std::shared_ptr<spdlog::logger>& logger, const std::string& path,
                          const std::string& label, bool extract,
                          const std::shared_ptr<DependentObservation>& observation)
{
    return factory.MakeFlightRequest<DependentBacking>(
        std::move(native),
        // All submit exceptions are handled; backing remains registered until terminal.
        // NOLINTNEXTLINE(bugprone-exception-escape)
        [logger, path, label](DependentBacking& backing,
                              const IronFixer::LifecycleToken&) noexcept {
            try {
                backing.Submit(path, label, *logger);
            } catch (...) {
                // Submit called the standalone noexcept ResourceFlight adapter, or logging failed
                // first. With no admitted provider job the normal terminal check is safe.
                backing.error = DependentFailure::NativeException;
            }
        },
        // All poll exceptions become fenced failure or quarantine, not early retirement.
        // NOLINTNEXTLINE(bugprone-exception-escape)
        [logger, label, extract, observation](DependentBacking& backing,
                                              const IronFixer::LifecycleToken& token,
                                              bool maySubmit) noexcept {
            try {
                if (backing.error && observation->phase == DependentPhase::Provider) {
                    return backing.provider.IsFinished();
                }
                if (!backing.timeoutLogged &&
                    Clock::now() - backing.submittedAt > std::chrono::seconds(10)) {
                    backing.timeoutLogged = true;
                    backing.error = DependentFailure::ObservationTimeout;
                    Trace(*logger,
                          "[Temporary] [RF+] {} observation deadline exceeded; retaining backing "
                          "until real fence; no further jobs",
                          label);
                }
                return backing.Poll(token, maySubmit && !backing.timeoutLogged, extract,
                                    *observation, label, *logger);
            } catch (...) {
                // An exception before a dependent job, or after a predecessor's fence,
                // may be a typed failure. Unfenced submission is never a terminal outcome.
                if ((observation->phase == DependentPhase::Provider &&
                     backing.provider.IsFinished()) ||
                    (observation->phase == DependentPhase::Copy && observation->FenceObserved() &&
                     backing.copy.GetUseCount() == 1) ||
                    (observation->phase == DependentPhase::Package &&
                     observation->FenceObserved() && backing.loader.GetUseCount() == 1)) {
                    backing.error = DependentFailure::NativeException;
                    return true;
                }

                observation->phase = DependentPhase::Unfenced;
                Trace(*logger, "[Temporary] [RF+] {} native exception; backing quarantined", label);
                return false;
            }
        },
        [](DependentBacking& backing) { return backing.Capture(); });
}

const char* DescribeDependentFailure(DependentFailure failure) noexcept
{
    switch (failure) {
    case DependentFailure::DefinitionUnavailable:
        return "definition unavailable or ambiguous";
    case DependentFailure::SourceBusy:
        return "source busy";
    case DependentFailure::LayoutInvalid:
        return "copy/layout invalid";
    case DependentFailure::LoaderUnavailable:
        return "passive loader unavailable";
    case DependentFailure::ResultsInvalid:
        return "package results invalid";
    case DependentFailure::NativeException:
        return "native exception";
    case DependentFailure::ObservationTimeout:
        return "observation deadline exceeded";
    }
    return "unknown";
}

} // namespace SkinShaker
