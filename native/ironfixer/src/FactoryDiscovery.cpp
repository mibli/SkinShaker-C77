#include <ironfixer/FactoryDiscovery.hpp>

#include <RED4ext/Scripting/Natives/Generated/C2dArray.hpp>

#include <string_view>

namespace IronFixer {
namespace {

constexpr std::uint32_t maximumRows = 4096;
constexpr std::uint32_t maximumColumns = 64;
constexpr std::size_t maximumAliasLength = 1024;
constexpr std::size_t maximumPathLength = 216; // Public ResourcePath SDK sanitizer limit.

RED4ext::ResourcePath CataloguePath(FactoryCatalogueScope scope) noexcept
{
    using enum FactoryCatalogueScope;
    switch (scope) {
    case WeaponEntities:
        return RED4ext::ResourcePath("base\\gameplay\\factories\\items\\weapons\\weapons.csv");
    case PartEntities:
        return RED4ext::ResourcePath("base\\gameplay\\factories\\items\\weapons\\weapon_parts.csv");
    case WeaponAppearances:
        return RED4ext::ResourcePath(
            "base\\gameplay\\factories\\items\\weapons\\weapons_appearances.csv");
    case PartAppearances:
        return RED4ext::ResourcePath(
            "base\\gameplay\\factories\\items\\weapons\\parts_appearances.csv");
    }
    return {};
}

bool InDomain(FactoryCatalogueScope scope, FactoryAliasDomain domain) noexcept
{
    using enum FactoryCatalogueScope;
    switch (scope) {
    case WeaponEntities:
    case PartEntities:
        return domain == FactoryAliasDomain::Entity;
    case WeaponAppearances:
    case PartAppearances:
        return domain == FactoryAliasDomain::Appearance;
    }
    return false;
}

std::string_view Text(const RED4ext::CString& value)
{
    return {value.c_str(), value.Length()};
}

std::optional<std::uint32_t> FindUniqueColumn(const RED4ext::C2dArray& catalogue,
                                              std::string_view name)
{
    std::optional<std::uint32_t> result;
    for (std::uint32_t i = 0; i < catalogue.headers.Size(); ++i) {
        if (Text(catalogue.headers[i]) == name) {
            if (result) {
                return std::nullopt;
            }
            result = i;
        }
    }
    return result;
}

bool ContainsNull(std::string_view value)
{
    return value.find('\0') != std::string_view::npos;
}

FactoryCatalogueRead CaptureCatalogue(ResourceFlight& flight, FactoryCatalogueScope scope)
{
    if (CataloguePath(scope).IsEmpty()) {
        return FactoryCatalogueFailure{scope, FactoryCatalogueError::InvalidScope, {}};
    }

    auto read = flight.Read(RED4ext::C2dArray::NAME);
    if (const auto* error = std::get_if<ResourceReadError>(&read)) {
        return *error;
    }

    // ResourceFlight checked class/size/path. Ensure SDK base layout agrees too.
    auto* rtti = RED4ext::CRTTISystem::Get();
    const auto* expected = rtti ? rtti->GetClass(RED4ext::C2dArray::NAME) : nullptr;
    if (!expected || expected->GetSize() != sizeof(RED4ext::C2dArray)) {
        return FactoryCatalogueFailure{scope, FactoryCatalogueError::InvalidLayout, {}};
    }

    const auto& catalogue =
        static_cast<const RED4ext::C2dArray&>(*std::get<const RED4ext::CResource*>(read));
    if (catalogue.headers.Size() > maximumColumns) {
        return FactoryCatalogueFailure{scope, FactoryCatalogueError::InvalidLayout, {}};
    }

    if (catalogue.data.Size() > maximumRows) {
        return FactoryCatalogueFailure{scope, FactoryCatalogueError::RowLimitExceeded, {}};
    }

    const auto nameColumn = FindUniqueColumn(catalogue, "name");
    const auto pathColumn = FindUniqueColumn(catalogue, "path");
    if (!nameColumn || !pathColumn) {
        return FactoryCatalogueFailure{scope, FactoryCatalogueError::InvalidLayout, {}};
    }

    FactoryCatalogue result{scope, {}};
    result.rows.reserve(catalogue.data.Size());

    for (std::uint32_t index = 0; index < catalogue.data.Size(); ++index) {
        const auto& row = catalogue.data[index];
        const FactoryCatalogueFailure invalid{scope, FactoryCatalogueError::InvalidRow, index};

        if (*nameColumn >= row.Size() || *pathColumn >= row.Size()) {
            return invalid;
        }

        const auto alias = Text(row[*nameColumn]);
        const auto path = Text(row[*pathColumn]);

        // F observed six genuinely empty weapon_parts entries. Skip only fully empty rows.
        if (alias.empty() && path.empty()) {
            continue;
        }

        if (alias.empty() || alias.size() > maximumAliasLength || path.empty() ||
            path.size() > maximumPathLength || ContainsNull(alias) || ContainsNull(path)) {
            return invalid;
        }

        const RED4ext::CName aliasName(alias.data(), alias.size());
        const RED4ext::ResourcePath resource(path.data(), path.size());
        if (aliasName.IsNone() || resource.IsEmpty()) {
            return invalid;
        }

        result.rows.push_back({index, aliasName, std::string(alias), resource, std::string(path)});
    }

    return result;
}

} // namespace

FactoryCatalogueRequest
MakeFactoryCatalogueRequest(const NativeFlightRegistry::RequestFactory& factory,
                            PostNativeTask native, FactoryCatalogueScope scope)
{
    return factory.MakeFlightRequest<ResourceFlight>(
        std::move(native),
        [scope](ResourceFlight& flight, const LifecycleToken& token) noexcept {
            const auto path = CataloguePath(scope);
            if (!path.IsEmpty() && !token.stop_requested()) {
                flight.Submit(path);
            }
        },
        [](ResourceFlight& flight, const LifecycleToken&, bool) noexcept {
            return flight.IsFinished();
        },
        [scope](ResourceFlight& flight) { return CaptureCatalogue(flight, scope); });
}

FactoryAliasResolution ResolveFactoryAlias(std::span<const FactoryCatalogue> catalogues,
                                           FactoryAliasDomain domain, RED4ext::CName alias)
{
    if (alias.IsNone()) {
        return {FactoryLookupStatus::AliasNone, {}};
    }

    FactoryAliasResolution result{FactoryLookupStatus::ScopeUnavailable, {}};
    for (const auto& catalogue : catalogues) {
        if (!InDomain(catalogue.scope, domain)) {
            continue;
        }

        result.status = FactoryLookupStatus::MissingInScope;
        for (const auto& row : catalogue.rows) {
            if (row.alias == alias) {
                result.matches.push_back({catalogue.scope, row});
            }
        }
    }

    if (result.matches.empty()) {
        return result;
    }

    if (result.matches.size() != 1) {
        result.status = FactoryLookupStatus::Ambiguous;
        return result;
    }

    const std::string_view path(result.matches.front().row.path);
    const auto expected = domain == FactoryAliasDomain::Appearance ? ".app" : ".ent";
    result.status = path.ends_with(expected) ? FactoryLookupStatus::Unique
                                             : FactoryLookupStatus::UnexpectedPath;
    return result;
}

} // namespace IronFixer
