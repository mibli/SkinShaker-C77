#include <ironfixer/AppearanceCatalogue.hpp>

#include <RED4ext/Scripting/Natives/Generated/appearance/AppearanceDefinition.hpp>
#include <RED4ext/Scripting/Natives/Generated/appearance/AppearanceResource.hpp>

#include <algorithm>

namespace IronFixer {
namespace {

using Provider = RED4ext::appearance::AppearanceResource;
using Definition = RED4ext::appearance::AppearanceDefinition;

// Match the initial extraction adapter's conservative definition bound. Never truncate a set.
constexpr std::uint32_t maximumDefinitions = 128;
constexpr std::uint32_t maximumTags = 128;

bool CopyTags(const RED4ext::red::TagList& source, std::vector<RED4ext::CName>& target)
{
    if (source.tags.Size() > maximumTags) {
        return false;
    }

    target.reserve(source.tags.Size());
    for (const auto name : source.tags) {
        target.push_back(name);
    }

    return true;
}

AppearanceCatalogueRead CaptureCatalogue(ResourceFlight& flight, RED4ext::ResourcePath provider,
                                         bool inspectVisuals)
{
    if (provider.IsEmpty()) {
        return AppearanceCatalogueError::InvalidProvider;
    }

    auto read = flight.Read(Provider::NAME);
    if (const auto* error = std::get_if<ResourceReadError>(&read)) {
        return *error;
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    const auto* providerClass = rtti ? rtti->GetClass(Provider::NAME) : nullptr;
    const auto* definitionClass = rtti ? rtti->GetClass(Definition::NAME) : nullptr;

    if (!providerClass || providerClass->GetSize() != sizeof(Provider) || !definitionClass ||
        definitionClass->GetSize() != sizeof(Definition)) {
        return AppearanceCatalogueError::InvalidLayout;
    }

    const auto& app = static_cast<const Provider&>(*std::get<const RED4ext::CResource*>(read));
    if (app.appearances.Size() > maximumDefinitions) {
        return AppearanceCatalogueError::LimitExceeded;
    }

    AppearanceCatalogue result{provider,     app.baseType, app.baseEntityType,
                               app.partType, app.preset,   {}};
    result.definitions.reserve(app.appearances.Size());

    for (const auto& definition : app.appearances) {
        const auto* actual = definition ? definition->GetType() : nullptr;

        if (!actual || !actual->IsA(definitionClass) || actual->GetSize() < sizeof(Definition) ||
            definition->name.IsNone()) {
            return AppearanceCatalogueError::InvalidDefinition;
        }

        AppearanceDefinitionHeader header{definition->name, definition->parentAppearance, {}, {}};

        if (!CopyTags(definition->visualTags, header.visualTags) ||
            !CopyTags(definition->inheritedVisualTags, header.inheritedVisualTags)) {
            return AppearanceCatalogueError::LimitExceeded;
        }

        if (inspectVisuals) {
            constexpr std::uint32_t maximumPaths = 256;
            if (definition->resolvedDependencies.Size() > maximumPaths ||
                definition->looseDependencies.Size() > maximumPaths) {
                return AppearanceCatalogueError::LimitExceeded;
            }

            auto& visuals = header.visuals.emplace();
            visuals.proxy = definition->proxyMesh.path;
            visuals.appearance = definition->proxyMeshAppearance;
            visuals.cooked = definition->cookedDataPathOverride.path;
            visuals.masks = definition->partsMasks.Size();
            visuals.parts = definition->partsValues.Size();
            visuals.overrides = definition->partsOverrides.Size();
            visuals.forcedLod = definition->forcedLodDistance;

            for (const auto& entry : definition->resolvedDependencies) {
                visuals.resolved.push_back(entry.path);
            }

            for (const auto& entry : definition->looseDependencies) {
                visuals.loose.push_back(entry.path);
            }
        }

        result.definitions.push_back(std::move(header));
    }

    return result;
}

} // namespace

AppearanceCatalogueRequest
MakeAppearanceCatalogueRequest(const NativeFlightRegistry::RequestFactory& factory,
                               PostNativeTask native, RED4ext::ResourcePath provider,
                               bool inspectVisuals)
{
    return factory.MakeFlightRequest<ResourceFlight>(
        std::move(native),
        [provider](ResourceFlight& flight, const LifecycleToken& token) noexcept {
            if (!provider.IsEmpty() && !token.stop_requested()) {
                flight.Submit(provider);
            }
        },
        [](ResourceFlight& flight, const LifecycleToken&, bool) noexcept {
            return flight.IsFinished();
        },
        [provider, inspectVisuals](ResourceFlight& flight) {
            return CaptureCatalogue(flight, provider, inspectVisuals);
        });
}

AppearanceDefinitionLookup FindAppearanceDefinition(const AppearanceCatalogue& catalogue,
                                                    RED4ext::CName name)
{
    if (catalogue.provider.IsEmpty() || name.IsNone()) {
        return AppearanceDefinitionLookupError::InvalidKey;
    }

    const auto matches =
        std::ranges::count(catalogue.definitions, name, &AppearanceDefinitionHeader::name);

    if (matches == 0) {
        return AppearanceDefinitionLookupError::Missing;
    }

    if (matches != 1) {
        return AppearanceDefinitionLookupError::Ambiguous;
    }

    return AppearanceDefinitionKey{catalogue.provider, name};
}

} // namespace IronFixer
