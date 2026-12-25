#include "AppearanceCatalogueProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/AppearanceCatalogue.hpp>
#include <ironfixer/FactoryDiscovery.hpp>
#include <ironfixer/RecordDiscovery.hpp>

#include <algorithm>
#include <array>
#include <type_traits>

namespace SkinShaker {
namespace {

using namespace IronFixer;
constexpr std::array recordNames{"Items.Preset_Grad_Default", "Items.w_att_scope_sniper_01"};
constexpr std::array scopes{FactoryCatalogueScope::WeaponAppearances,
                            FactoryCatalogueScope::PartAppearances};

enum class ProbeFailure : std::uint8_t { UnexpectedLookup, UnexpectedControl };
using Failure = std::variant<RecordReadFailure, FactoryCatalogueFailure, ResourceReadError,
                             AppearanceCatalogueError, NativeRequestError, ProbeFailure>;

using Recipe = std::array<RED4ext::TweakDBID, recordNames.size()>;

struct Payload {
    std::array<RED4ext::CName, recordNames.size()> aliases{};
    std::vector<FactoryCatalogue> factories;
    std::array<RED4ext::ResourcePath, recordNames.size()> providers{};
    std::vector<AppearanceCatalogue> catalogues;
    bool emptyProvider = false;
    bool wrongType = false;
    bool rootMatch = false;
    bool scopeMatch = false;
    bool lookupMatch = false;
};

using Pipeline = IronFixer::Pipeline<Recipe, Payload, Payload, Failure>;
using Step = StageResult<Failure>;

template <class Error> Step Fail(Error error)
{
    return StageFailure<Failure>{error};
}

template <class Value, class... Errors, class Accept>
Step Consume(NativeResult<std::variant<Value, Errors...>> result, Accept accept)
{
    if (const auto* error = std::get_if<NativeRequestError>(&result)) {
        return Fail(*error);
    }

    auto& read = std::get<std::variant<Value, Errors...>>(result);
    return std::visit(
        [&accept](auto& value) -> Step {
            if constexpr (std::is_same_v<std::decay_t<decltype(value)>, Value>) {
                return accept(std::move(value));
            } else {
                return Fail(value);
            }
        },
        read);
}

Step ResolveProviders(Pipeline::Context& context, spdlog::logger& logger)
{
    auto& payload = context.GetPayload();

    for (std::size_t index = 0; index < payload.aliases.size(); ++index) {
        const auto result = ResolveFactoryAlias(payload.factories, FactoryAliasDomain::Appearance,
                                                payload.aliases[index]);
        if (result.status != FactoryLookupStatus::Unique) {
            logger.warn("[Temporary] [AD] provider lookup failed; record={}; status={}; matches={}",
                        recordNames[index], static_cast<unsigned>(result.status),
                        result.matches.size());
            return Fail(ProbeFailure::UnexpectedLookup);
        }

        const auto& row = result.matches.front().row;
        payload.providers[index] = row.resource;
        logger.info("[Temporary] [AD] provider; record={}; alias={}; path={}; resource={}",
                    recordNames[index], row.aliasText, row.path, row.resource.hash);
    }

    return Advance{};
}

bool HasKey(const AppearanceCatalogue& catalogue, RED4ext::CName name)
{
    const auto lookup = FindAppearanceDefinition(catalogue, name);
    const auto* key = std::get_if<AppearanceDefinitionKey>(&lookup);
    return key && key->provider == catalogue.provider && key->definition == name;
}

bool HasError(const AppearanceCatalogue& catalogue, RED4ext::CName name,
              AppearanceDefinitionLookupError expected)
{
    const auto lookup = FindAppearanceDefinition(catalogue, name);
    const auto* error = std::get_if<AppearanceDefinitionLookupError>(&lookup);
    return error && *error == expected;
}

struct ExpectedTag {
    RED4ext::CName definition;
    RED4ext::CName tag;
};

bool HasTag(const AppearanceCatalogue& catalogue, ExpectedTag expected)
{
    if (!HasKey(catalogue, expected.definition)) {
        return false;
    }

    const auto definition = std::ranges::find(catalogue.definitions, expected.definition,
                                              &AppearanceDefinitionHeader::name);
    return std::ranges::find(definition->visualTags, expected.tag) != definition->visualTags.end();
}

void ReportCatalogue(const AppearanceCatalogue& catalogue, spdlog::logger& logger)
{
    std::size_t authoredTags = 0;
    std::size_t inheritedTags = 0;
    std::size_t parents = 0;

    for (const auto& definition : catalogue.definitions) {
        authoredTags += definition.visualTags.size();
        inheritedTags += definition.inheritedVisualTags.size();
        parents += definition.parentAppearance.IsNone() ? 0U : 1U;
    }

    logger.info(
        "[Temporary] [AD] catalogue; provider={}; definitions={}; tags={}; inheritedTags={}; "
        "parentLinks={}; baseType={}; baseEntityType={}; partType={}; preset={}; workerThread={}",
        catalogue.provider.hash, catalogue.definitions.size(), authoredTags, inheritedTags, parents,
        catalogue.baseType.hash, catalogue.baseEntityType.hash, catalogue.partType.hash,
        catalogue.preset.hash, GetCurrentThreadId());
}

Step CheckCatalogues(Pipeline::Context& context, spdlog::logger& logger)
{
    auto& payload = context.GetPayload();
    if (payload.catalogues.size() != payload.providers.size()) {
        return Fail(ProbeFailure::UnexpectedControl);
    }

    const auto& root = payload.catalogues[0];
    const auto& scope = payload.catalogues[1];

    // E03/E19/F/G specimen controls only, not definition-selection rules.
    constexpr std::array rootNames{"default", "panam", "buck",  "military1", "military2", "neon1",
                                   "neon2",   "pimp1", "pimp2", "scav",      "soviet"};
    constexpr std::array scopeNames{"default",   "panam",     "buck",  "breakthrough",
                                    "military1", "military2", "neon1", "neon2",
                                    "pimp1",     "pimp2",     "reed"};
    const auto noParents = [](const auto& entry) { return entry.parentAppearance.IsNone(); };
    payload.rootMatch =
        root.provider == payload.providers[0] && root.definitions.size() == rootNames.size() &&
        std::ranges::all_of(rootNames, [&](const char* name) { return HasKey(root, name); }) &&
        HasTag(root, {.definition = "default", .tag = "Default"}) &&
        HasTag(root, {.definition = "panam", .tag = "Panam_Grad"}) &&
        std::ranges::all_of(root.definitions, noParents);

    payload.scopeMatch =
        scope.provider == payload.providers[1] && scope.provider != root.provider &&
        scope.definitions.size() == scopeNames.size() &&
        std::ranges::all_of(scopeNames, [&](const char* name) { return HasKey(scope, name); }) &&
        std::ranges::all_of(scope.definitions, noParents) &&
        std::ranges::all_of(scope.definitions,
                            [](const auto& entry) { return entry.visualTags.empty(); });

    using enum AppearanceDefinitionLookupError;
    const auto missingControl =
        HasError(root, RED4ext::CName("skinshaker_temporary_missing_definition"), Missing);
    const auto rootOnly = HasError(scope, RED4ext::CName("scav"), Missing) &&
                          HasError(scope, RED4ext::CName("soviet"), Missing);
    const auto scopeOnly = HasError(root, RED4ext::CName("breakthrough"), Missing) &&
                           HasError(root, RED4ext::CName("reed"), Missing);
    const auto noneControl = HasError(root, {}, InvalidKey);

    // Copy and duplicate a real row locally; never mutate the loaded resource.
    auto duplicate = root;
    const auto selected = std::ranges::find(root.definitions, RED4ext::CName("default"),
                                            &AppearanceDefinitionHeader::name);
    bool duplicateControl = false;

    if (selected != root.definitions.end()) {
        duplicate.definitions.push_back(*selected);
        duplicateControl = HasError(duplicate, selected->name, Ambiguous);
    }

    const auto rootDefault = FindAppearanceDefinition(root, RED4ext::CName("default"));
    const auto scopeDefault = FindAppearanceDefinition(scope, RED4ext::CName("default"));
    const auto* rootKey = std::get_if<AppearanceDefinitionKey>(&rootDefault);
    const auto* scopeKey = std::get_if<AppearanceDefinitionKey>(&scopeDefault);
    const auto distinctKeys = rootKey && scopeKey && *rootKey != *scopeKey;

    payload.lookupMatch =
        missingControl && rootOnly && scopeOnly && noneControl && duplicateControl && distinctKeys;
    logger.info("[Temporary] [AD] exact lookup controls; missing={}; rootOnly={}; scopeOnly={}; "
                "none={}; duplicate={}; distinctKeys={}",
                missingControl, rootOnly, scopeOnly, noneControl, duplicateControl, distinctKeys);
    return Advance{};
}

} // namespace

void AppearanceCatalogueProbe::Start(ExecutionHost& host, const PostNativeTask& native,
                                     const NativeFlightRegistry::RequestFactory& factory,
                                     const std::shared_ptr<spdlog::logger>& logger)
{
    logger->flush_on(spdlog::level::info);
    logger->info("[Temporary] [AD] probe started; nativeThread={}; metadataOnly=true",
                 GetCurrentThreadId());
    std::vector<Pipeline::StageType> stages;
    stages.reserve(recordNames.size() * 2 + scopes.size() + 4);

    for (std::size_t index = 0; index < recordNames.size(); ++index) {
        stages.emplace_back([native, logger, index](Pipeline::Context& context) -> Step {
            logger->info("[Temporary] [AD] record request; name={}", recordNames[index]);
            return context.Await<ItemAppearanceResult>(
                MakeItemAppearanceRequest(native, context.GetRecipe()[index]),
                [index](Pipeline::Context& resumed, ItemAppearanceResult result) {
                    return Consume(
                        std::move(result), [&](const ItemAppearanceRecord& value) -> Step {
                            resumed.GetPayload().aliases[index] = value.appearanceResourceName;
                            return Advance{};
                        });
                });
        });
    }

    for (const auto scope : scopes) {
        stages.emplace_back([factory, native, logger, scope](Pipeline::Context& context) -> Step {
            logger->info("[Temporary] [AD] factory request; scope={}",
                         static_cast<unsigned>(scope));
            return context.Await<FactoryCatalogueResult>(
                MakeFactoryCatalogueRequest(factory, native, scope),
                [](Pipeline::Context& resumed, FactoryCatalogueResult result) {
                    return Consume(std::move(result), [&](FactoryCatalogue value) -> Step {
                        resumed.GetPayload().factories.push_back(std::move(value));
                        return Advance{};
                    });
                });
        });
    }

    stages.emplace_back(
        [logger](Pipeline::Context& context) { return ResolveProviders(context, *logger); });

    for (std::size_t index = 0; index < recordNames.size(); ++index) {
        stages.emplace_back([native, factory, logger, index](Pipeline::Context& context) -> Step {
            const auto provider = context.GetPayload().providers[index];
            logger->info("[Temporary] [AD] catalogue request; provider={}", provider.hash);
            return context.Await<AppearanceCatalogueResult>(
                MakeAppearanceCatalogueRequest(factory, native, provider),
                [logger](Pipeline::Context& resumed, AppearanceCatalogueResult result) {
                    return Consume(std::move(result), [&](AppearanceCatalogue value) -> Step {
                        ReportCatalogue(value, *logger);
                        resumed.GetPayload().catalogues.push_back(std::move(value));
                        return Advance{};
                    });
                });
        });
    }

    stages.emplace_back(
        [logger](Pipeline::Context& context) { return CheckCatalogues(context, *logger); });

    stages.emplace_back([native, factory, logger](Pipeline::Context& context) -> Step {
        logger->info("[Temporary] [AD] empty provider control request");
        return context.Await<AppearanceCatalogueResult>(
            MakeAppearanceCatalogueRequest(factory, native, {}),
            [logger](Pipeline::Context& resumed, const AppearanceCatalogueResult& result) -> Step {
                const auto* read = std::get_if<AppearanceCatalogueRead>(&result);
                const auto* error = read ? std::get_if<AppearanceCatalogueError>(read) : nullptr;
                if (!error || *error != AppearanceCatalogueError::InvalidProvider) {
                    return Fail(ProbeFailure::UnexpectedControl);
                }

                resumed.GetPayload().emptyProvider = true;
                logger->info("[Temporary] [AD] empty provider control matched");
                return Advance{};
            });
    });

    stages.emplace_back([native, factory, logger](Pipeline::Context& context) -> Step {
        logger->info("[Temporary] [AD] wrong provider type control request");
        // The known factory table is a valid resource but deliberately not an .app.
        const RED4ext::ResourcePath wrongType(
            "base\\gameplay\\factories\\items\\weapons\\weapons_appearances.csv");
        return context.Await<AppearanceCatalogueResult>(
            MakeAppearanceCatalogueRequest(factory, native, wrongType),
            [logger](Pipeline::Context& resumed, const AppearanceCatalogueResult& result) -> Step {
                const auto* read = std::get_if<AppearanceCatalogueRead>(&result);
                const auto* error = read ? std::get_if<ResourceReadError>(read) : nullptr;
                if (!error || *error != ResourceReadError::WrongType) {
                    return Fail(ProbeFailure::UnexpectedControl);
                }

                resumed.GetPayload().wrongType = true;
                logger->info("[Temporary] [AD] wrong provider type control matched");
                return Advance{};
            });
    });

    Pipeline pipeline(std::move(stages), [](Payload&& payload) { return std::move(payload); });
    Recipe recipe{};
    for (std::size_t index = 0; index < recordNames.size(); ++index) {
        recipe[index] = RED4ext::TweakDBID(recordNames[index]);
    }

    operation = host.Submit(pipeline, recipe, {}, [logger](Pipeline::Outcome outcome) {
        try {
            if (const auto* value = std::get_if<Payload>(&outcome)) {
                logger->info("[Temporary] [AD] probe complete; rootMatch={}; scopeMatch={}; "
                             "lookupMatch={}; emptyProvider={}; wrongType={}",
                             value->rootMatch, value->scopeMatch, value->lookupMatch,
                             value->emptyProvider, value->wrongType);
            } else if (const auto* failed = std::get_if<Pipeline::Failed>(&outcome)) {
                logger->warn("[Temporary] [AD] stage failed; stage={}; catalogues={}",
                             failed->stageIndex, failed->partial.catalogues.size());
                if (const auto* reason = std::get_if<Failure>(&failed->reason)) {
                    std::visit(
                        [&logger](const auto& error) {
                            using Error = std::decay_t<decltype(error)>;
                            if constexpr (std::is_same_v<Error, RecordReadFailure>) {
                                logger->warn("[Temporary] [AD] record failure; code={}; record={}",
                                             static_cast<unsigned>(error.error),
                                             error.recordID.value);
                            } else if constexpr (std::is_same_v<Error, FactoryCatalogueFailure>) {
                                logger->warn("[Temporary] [AD] factory failure; scope={}; code={}",
                                             static_cast<unsigned>(error.scope),
                                             static_cast<unsigned>(error.error));
                            } else {
                                logger->warn("[Temporary] [AD] domain failure; code={}",
                                             static_cast<unsigned>(error));
                            }
                        },
                        *reason);
                }
            } else {
                logger->info("[Temporary] [AD] cancelled");
            }
            logger->flush();
        } catch (...) {
            return;
        }
    });

    if (!operation) {
        logger->warn("[Temporary] [AD] operation rejected");
    }
}

void AppearanceCatalogueProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }
}

} // namespace SkinShaker
