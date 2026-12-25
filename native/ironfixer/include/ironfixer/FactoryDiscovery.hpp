#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/ResourceFlight.hpp>

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace IronFixer {

/** Four observed catalogue resources; scopes are explicit, not inferred from item subtype. */
enum class FactoryCatalogueScope : std::uint8_t {
    WeaponEntities,
    PartEntities,
    WeaponAppearances,
    PartAppearances
};

enum class FactoryAliasDomain : std::uint8_t { Entity, Appearance };

/** Value copy of one authoritative row, with source index and exact authored strings. */
struct FactoryRow {
    std::uint32_t sourceRow = 0;
    RED4ext::CName alias;
    std::string aliasText;
    RED4ext::ResourcePath resource;
    std::string path;
};

/** Complete bounded snapshot of one catalogue. Fully empty rows are not entries. */
struct FactoryCatalogue {
    FactoryCatalogueScope scope;
    std::vector<FactoryRow> rows;
};

enum class FactoryCatalogueError : std::uint8_t {
    InvalidScope,
    InvalidLayout,
    RowLimitExceeded,
    InvalidRow
};

struct FactoryCatalogueFailure {
    FactoryCatalogueScope scope;
    FactoryCatalogueError error;
    std::optional<std::uint32_t> row;
};

using FactoryCatalogueRead =
    std::variant<FactoryCatalogue, FactoryCatalogueFailure, ResourceReadError>;
using FactoryCatalogueResult = NativeResult<FactoryCatalogueRead>;
using FactoryCatalogueRequest =
    std::function<bool(const LifecycleToken&, std::function<void(FactoryCatalogueResult)>)>;

/** [WorkerThread] Request one observed factory table; copy its complete name/path row set
 * on the verified context and release its native backing before delivering the snapshot.
 * A malformed/oversized table fails rather than reporting a partial scan as a complete one.
 */
[[nodiscard]] FactoryCatalogueRequest
MakeFactoryCatalogueRequest(const NativeFlightRegistry::RequestFactory& factory,
                            PostNativeTask native, FactoryCatalogueScope scope);

struct FactoryMatch {
    FactoryCatalogueScope scope;
    FactoryRow row;
};

enum class FactoryLookupStatus : std::uint8_t {
    AliasNone,
    ScopeUnavailable,
    MissingInScope,
    Unique,
    Ambiguous,
    UnexpectedPath
};

/** Retains every matching occurrence including duplicate rows; Unique requires one matching
 * row of the expected path kind. A miss refers only to the supplied complete tables.
 */
struct FactoryAliasResolution {
    FactoryLookupStatus status;
    std::vector<FactoryMatch> matches;
};

/** [WorkerThread] Pure value lookup within the supplied tables of the requested domain.
 * Exact engine CName identity comparison; no engine calls, global scan or persistent cache.
 */
[[nodiscard]] FactoryAliasResolution
ResolveFactoryAlias(std::span<const FactoryCatalogue> catalogues, FactoryAliasDomain domain,
                    RED4ext::CName alias);

} // namespace IronFixer
