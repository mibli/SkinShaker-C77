#include <ironfixer/AppearancePackage.hpp>

#include <RED4ext/Buffer.hpp>
#include <RED4ext/JobQueue.hpp>
#include <RED4ext/Package.hpp>
#include <RED4ext/Scripting/Natives/Generated/appearance/AppearanceDefinition.hpp>
#include <RED4ext/Scripting/Natives/Generated/appearance/AppearanceResource.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/HardTransformBinding.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/IComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/IPlacedComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/MeshComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/SkinnedMeshComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/SkinningBinding.hpp>

#include <atomic>
#include <chrono>
#include <shared_mutex>

namespace IronFixer {
namespace {

using Clock = std::chrono::steady_clock;
constexpr std::uint32_t maximumCopyBytes = 1024 * 1024;
constexpr std::ptrdiff_t maximumChunks = 256;
constexpr std::ptrdiff_t maximumRoots = 128;
constexpr std::uint32_t maximumDefinitions = 128;
constexpr std::uint32_t maximumBindingTags = 128;
constexpr auto observationLimit = std::chrono::seconds(10);

enum class Phase : std::uint8_t { Provider, Copy, Package, Unfenced };
using Failure = std::variant<AppearancePackageError, ResourceReadError>;
using Definition = RED4ext::appearance::AppearanceDefinition;

// RF4–6 verified this public SDK dependency. The job closure owns only a completion signal.
// A release store does NOT establish that the callback's DLL code has finished executing.
void ScheduleFence(const RED4ext::JobHandle& job, const std::shared_ptr<std::atomic_bool>& signal)
{
    RED4ext::JobQueue queue;
    queue.Wait(job);
    queue.Dispatch([signal]() noexcept { signal->store(true, std::memory_order_release); });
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

std::variant<Definition*, AppearancePackageError>
FindDefinition(const RED4ext::appearance::AppearanceResource& app, RED4ext::CName selected,
               RED4ext::CRTTISystem& rtti)
{
    const auto* expected = CheckedClass<Definition>(rtti);

    if (!expected || app.appearances.Size() > maximumDefinitions) {
        return AppearancePackageError::DefinitionInvalid;
    }

    Definition* match = nullptr;
    for (const auto& definition : app.appearances) {
        const auto* actual = definition ? definition->GetType() : nullptr;

        if (!actual || !actual->IsA(expected) || actual->GetSize() < sizeof(Definition)) {
            return AppearancePackageError::DefinitionInvalid;
        }

        if (definition->name == selected) {
            if (match) {
                return AppearancePackageError::DefinitionAmbiguous;
            }
            match = definition.GetPtr();
        }
    }

    if (!match) {
        return AppearancePackageError::DefinitionMissing;
    }

    if (!match->parentAppearance.IsNone()) {
        return AppearancePackageError::InheritedDefinition;
    }

    return match;
}

// Copy names, never the engine-owned DynArray.
bool CopyTags(const RED4ext::red::TagList& source, std::vector<RED4ext::CName>& target)
{
    if (source.tags.Size() > maximumBindingTags) {
        return false;
    }

    target.reserve(source.tags.Size());
    for (const auto name : source.tags) {
        target.push_back(name);
    }

    return true;
}

/** All RTTI access and SDK field reads are confined to capture on the verified context. */
struct DescriptorReader {
    const RED4ext::CClass* component;
    const RED4ext::CClass* placed;
    const RED4ext::CClass* mesh;
    const RED4ext::CClass* skinned;
    const RED4ext::CClass* skinTarget;
    const RED4ext::CClass* binding;
    const RED4ext::CClass* hardBinding;

    explicit DescriptorReader(RED4ext::CRTTISystem& rtti)
        : component(CheckedClass<RED4ext::ent::IComponent>(rtti)),
          placed(CheckedClass<RED4ext::ent::IPlacedComponent>(rtti)),
          mesh(CheckedClass<RED4ext::ent::MeshComponent>(rtti)),
          skinned(CheckedClass<RED4ext::ent::SkinnedMeshComponent>(rtti)),
          skinTarget(CheckedClass<RED4ext::ent::ISkinTargetComponent>(rtti)),
          binding(CheckedClass<RED4ext::ent::IBinding>(rtti)),
          hardBinding(CheckedClass<RED4ext::ent::HardTransformBinding>(rtti))
    {
    }

    [[nodiscard]] bool IsValid() const
    {
        return component && placed && mesh && skinned && skinTarget && binding && hardBinding;
    }

    // SDK GetType is non-const; field access below remains read-only.
    bool ReadBinding(RED4ext::ISerializable* source, std::optional<BindingDescriptor>& target) const
    {
        if (!source) {
            return true;
        }

        const auto* type = source->GetType();
        if (!type || !type->IsA(binding) || type->GetSize() < sizeof(RED4ext::ent::IBinding)) {
            return false;
        }

        const auto& base = static_cast<const RED4ext::ent::IBinding&>(*source);
        auto& descriptor = target.emplace();
        descriptor.type = type->GetName();
        descriptor.name = base.bindName;
        descriptor.enabled = base.enabled;

        if (type->IsA(hardBinding)) {
            if (type->GetSize() < sizeof(RED4ext::ent::HardTransformBinding)) {
                return false;
            }
            descriptor.slot = static_cast<const RED4ext::ent::HardTransformBinding&>(base).slotName;
        }

        return CopyTags(base.enableMask.hardTags, descriptor.hardTags) &&
               CopyTags(base.enableMask.softTags, descriptor.softTags) &&
               CopyTags(base.enableMask.excludedTags, descriptor.excludedTags);
    }

    bool Read(RED4ext::ISerializable& source, ComponentDescriptor& target) const
    {
        const auto* type = source.GetType();
        if (!type || !type->IsA(component) || type->GetSize() < sizeof(RED4ext::ent::IComponent)) {
            return false;
        }

        const auto& base = static_cast<const RED4ext::ent::IComponent&>(source);
        if (base.owner != nullptr) {
            return false;
        }

        target.type = type->GetName();
        target.name = base.name;
        target.appearanceName = base.appearanceName;
        target.appearancePath = base.appearancePath;
        target.enabled = base.isEnabled;

        if (type->IsA(mesh)) {
            if (type->GetSize() < sizeof(RED4ext::ent::MeshComponent)) {
                return false;
            }
            const auto& value = static_cast<const RED4ext::ent::MeshComponent&>(base);
            target.mesh = MeshDescriptor{value.mesh.path, value.meshAppearance, value.chunkMask};
        } else if (type->IsA(skinned)) {
            if (type->GetSize() < sizeof(RED4ext::ent::SkinnedMeshComponent)) {
                return false;
            }
            const auto& value = static_cast<const RED4ext::ent::SkinnedMeshComponent&>(base);
            target.mesh = MeshDescriptor{value.mesh.path, value.meshAppearance, value.chunkMask};
        }

        if (type->IsA(placed)) {
            if (type->GetSize() < sizeof(RED4ext::ent::IPlacedComponent)) {
                return false;
            }

            const auto& value = static_cast<const RED4ext::ent::IPlacedComponent&>(base);
            const auto& local = value.localTransform;
            auto& placement = target.placement.emplace();
            placement.positionBits = {local.Position.x.Bits, local.Position.y.Bits,
                                      local.Position.z.Bits};
            placement.rotation = {local.Orientation.i, local.Orientation.j, local.Orientation.k,
                                  local.Orientation.r};

            if (!ReadBinding(value.parentTransform.GetPtr(), placement.parent)) {
                return false;
            }
        }

        if (type->IsA(skinTarget)) {
            if (type->GetSize() < sizeof(RED4ext::ent::ISkinTargetComponent)) {
                return false;
            }

            const auto& value = static_cast<const RED4ext::ent::ISkinTargetComponent&>(base);
            if (!ReadBinding(value.skinning.GetPtr(), target.skinning)) {
                return false;
            }
        }

        return true;
    }
};

/** Non-movable registry backing. Reverse destruction keeps every source alive long enough:
 * loader/results -> layout -> copy -> provider. Never hand this object to the worker or a job.
 */
struct PackageBacking {
    ResourceFlight provider;
    RED4ext::SharedPtr<RED4ext::DeferredDataBufferCopyToken> copy;
    RED4ext::EntityLayout layout;
    RED4ext::SharedPtr<RED4ext::PackageObjectLoader> loader;
    std::shared_ptr<std::atomic_bool> copyFence = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> packageFence = std::make_shared<std::atomic_bool>(false);
    Phase phase = Phase::Provider;
    std::optional<Failure> failure;
    Clock::time_point submittedAt{};

    void Submit(AppearanceDefinitionKey key) noexcept
    {
        if (key.provider.IsEmpty() || key.definition.IsNone()) {
            failure = AppearancePackageError::InvalidKey;
            return;
        }

        submittedAt = Clock::now();
        provider.Submit(key.provider);
    }

    bool StartCopy(AppearanceDefinitionKey key, const LifecycleToken& token, bool maySubmit)
    {
        if (!provider.IsFinished()) {
            return false;
        }

        if (failure || !maySubmit || token.stop_requested()) {
            return true;
        }

        auto checked = provider.Read(RED4ext::appearance::AppearanceResource::NAME);
        if (const auto* error = std::get_if<ResourceReadError>(&checked)) {
            failure = *error;
            return true;
        }

        auto* rtti = RED4ext::CRTTISystem::Get();
        if (!rtti || !CheckedClass<RED4ext::appearance::AppearanceResource>(*rtti)) {
            failure = AppearancePackageError::DefinitionInvalid;
            return true;
        }

        const auto& app = static_cast<const RED4ext::appearance::AppearanceResource&>(
            *std::get<const RED4ext::CResource*>(checked));
        auto selected = FindDefinition(app, key.definition, *rtti);
        if (const auto* error = std::get_if<AppearancePackageError>(&selected)) {
            failure = *error;
            return true;
        }

        auto& source = std::get<Definition*>(selected)->compiledData;
        {
            // RF preflight: do not wait for or hold this lock across the SDK submission.
            const std::shared_lock lock(source.lock, std::try_to_lock);

            if (!lock.owns_lock() || source.state == RED4ext::DeferredDataBufferState::Loading) {
                failure = AppearancePackageError::SourceBusy;
                return true;
            }

            if (source.state == RED4ext::DeferredDataBufferState::Loaded &&
                (!source.raw || !source.raw->data || !source.raw->size)) {
                failure = AppearancePackageError::LayoutInvalid;
                return true;
            }
        }

        if (token.stop_requested()) {
            return true;
        }

        // If either admission or fence creation fails ambiguously, retain backing. A timeout,
        // cancellation or null token is not proof that the engine stopped using the source.
        phase = Phase::Unfenced;
        submittedAt = Clock::now();
        copy = source.LoadCopyAsync();

        if (!copy) {
            return false;
        }

        ScheduleFence(copy->job, copyFence);
        phase = Phase::Copy;
        return false;
    }

    bool ParseCopy()
    {
        const auto& raw = copy->raw;
        if (!raw || !raw->data || raw->size < 16 || raw->size > maximumCopyBytes) {
            return false;
        }

        RED4ext::EntityLayoutLoader reader(*raw);
        layout.package = {};
        reader.Load(layout);
        const auto& package = layout.package;

        if (!package.buffer || !package.size || package.size > raw->size || package.version != 4 ||
            layout.rootIndex != -1) {
            return false;
        }

        const auto roots = SpanCount(package.root);
        const auto chunks = SpanCount(package.chunks);
        const auto imports = SpanCount(package.imports);
        const auto names = SpanCount(package.names);
        const auto cruids = SpanCount(layout.cruids);

        // Conservative bounds of the proven v4, root-entity-free family, not a general parser.
        return roots > 0 && roots <= maximumRoots && chunks >= roots && chunks <= maximumChunks &&
               imports >= 0 && imports <= maximumChunks && names >= 0 &&
               names <= 4 * maximumChunks && cruids >= 0 && cruids <= maximumChunks;
    }

    bool StartPackage(const LifecycleToken& token)
    {
        if (token.stop_requested()) {
            return true;
        }

        RED4ext::PackageObjectLoaderParameter params(layout);
        params.disableImports = true;
        params.disablePreInitialization = true;
        params.disablePostLoad = true;
        loader = RED4ext::MakeShared<RED4ext::PackageObjectLoader>(params);

        if (!loader || !loader->disableImports || !loader->disablePreInitialization ||
            !loader->disablePostLoad) {
            failure = AppearancePackageError::LoaderUnavailable;
            return true;
        }

        if (token.stop_requested()) {
            return true;
        }

        phase = Phase::Unfenced;
        submittedAt = Clock::now();
        const auto job = loader->LoadAsync();
        ScheduleFence(job, packageFence);
        phase = Phase::Package;
        return false;
    }

    [[nodiscard]] bool CopyFinished() const noexcept
    {
        return copyFence->load(std::memory_order_acquire) && copy.GetUseCount() == 1;
    }

    [[nodiscard]] bool PackageFinished() const noexcept
    {
        return packageFence->load(std::memory_order_acquire) && loader.GetUseCount() == 1;
    }

    bool Advance(AppearanceDefinitionKey key, const LifecycleToken& token, bool maySubmit)
    {
        if (phase == Phase::Unfenced) {
            return false;
        }

        if (!failure && Clock::now() - submittedAt > observationLimit) {
            failure = AppearancePackageError::ObservationTimeout;
        }

        if (phase == Phase::Provider) {
            return StartCopy(key, token, maySubmit);
        }

        if (phase == Phase::Package) {
            return PackageFinished();
        }

        if (!CopyFinished()) {
            return false;
        }

        if (failure || !maySubmit || token.stop_requested()) {
            return true;
        }

        if (!ParseCopy()) {
            failure = AppearancePackageError::LayoutInvalid;
            return true;
        }

        return StartPackage(token);
    }

    bool Poll(AppearanceDefinitionKey key, const LifecycleToken& token, bool maySubmit) noexcept
    {
        try {
            return Advance(key, token, maySubmit);
        } catch (...) {
            // Before admission or after a proved fence, failure is safe to return. Otherwise
            // there is no verified retirement boundary: keep the chain registered.
            if ((phase == Phase::Provider && provider.IsFinished()) ||
                (phase == Phase::Copy && CopyFinished()) ||
                (phase == Phase::Package && PackageFinished())) {
                failure = AppearancePackageError::NativeException;
                return true;
            }

            phase = Phase::Unfenced;
            return false;
        }
    }

    AppearancePackageRead Capture(AppearanceDefinitionKey key) const
    {
        if (failure) {
            return std::visit([](auto error) -> AppearancePackageRead { return error; }, *failure);
        }

        if (phase != Phase::Package || !loader ||
            loader->results.Size() != static_cast<std::uint32_t>(SpanCount(layout.package.root)) ||
            loader->tableReader.objects.Size() > maximumChunks ||
            loader->tableReader.resources.Size() > maximumChunks ||
            (loader->errorReporter && loader->errorReporter->hasErrors)) {
            return AppearancePackageError::ResultsInvalid;
        }

        for (const auto& resource : loader->tableReader.resources) {
            if (resource) {
                return AppearancePackageError::ResultsInvalid;
            }
        }

        auto* rtti = RED4ext::CRTTISystem::Get();
        if (!rtti) {
            return AppearancePackageError::ResultsInvalid;
        }

        const DescriptorReader reader(*rtti);
        if (!reader.IsValid()) {
            return AppearancePackageError::ResultsInvalid;
        }

        AppearancePackage result{key, {}};
        result.components.reserve(loader->results.Size());

        for (const auto& handle : loader->results) {
            if (!handle || !reader.Read(*handle, result.components.emplace_back())) {
                return AppearancePackageError::ResultsInvalid;
            }
        }

        return result;
    }
};

} // namespace

AppearancePackageRequest
MakeAppearancePackageRequest(const NativeFlightRegistry::RequestFactory& factory,
                             PostNativeTask native, AppearanceDefinitionKey key)
{
    return factory.MakeFlightRequest<PackageBacking>(
        std::move(native),
        [key](PackageBacking& backing, const LifecycleToken&) noexcept { backing.Submit(key); },
        [key](PackageBacking& backing, const LifecycleToken& token, bool maySubmit) noexcept {
            return backing.Poll(key, token, maySubmit);
        },
        [key](const PackageBacking& backing) { return backing.Capture(key); });
}

} // namespace IronFixer
