#include "DiscoveryProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/AppearancePackage.hpp>
#include <ironfixer/FactoryDiscovery.hpp>
#include <ironfixer/RecordDiscovery.hpp>

#include <algorithm>
#include <array>
#include <type_traits>

namespace SkinShaker {
namespace {

using namespace IronFixer;
constexpr std::array recordNames{"Items.Preset_Grad_Default", "Items.Preset_Grad_Panam",
                                 "Items.w_att_scope_sniper_01", "Items.Panam_scope"};
constexpr std::array scopes{
    FactoryCatalogueScope::WeaponEntities, FactoryCatalogueScope::PartEntities,
    FactoryCatalogueScope::WeaponAppearances, FactoryCatalogueScope::PartAppearances};

enum class ProbeFailure : std::uint8_t { UnexpectedRecord, UnexpectedLookup, UnexpectedPayload };
using Failure = std::variant<RecordReadFailure, FactoryCatalogueFailure, ResourceReadError,
                             AppearancePackageError, NativeRequestError, ProbeFailure>;

using Recipe = std::array<RED4ext::TweakDBID, recordNames.size()>;

struct Payload {
    std::vector<ItemAppearanceRecord> records;
    std::vector<FactoryCatalogue> catalogues;
    std::optional<WeaponSlotConfiguration> slots;
    RED4ext::ResourcePath provider;
    bool missingRecord = false;
    bool wrongType = false;
    bool joinsMatch = false;
    bool slotsMatch = false;
    bool packageMatch = false;
};

using Pipeline = IronFixer::Pipeline<Recipe, Payload, Payload, Failure>;
using Step = StageResult<Failure>;

template <class Error> Step Fail(Error error)
{
    return StageFailure<Failure>{error};
}

// Transfer exactly one owned native result into this temporary consumer's payload.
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

const char* ScopeName(FactoryCatalogueScope scope)
{
    using enum FactoryCatalogueScope;
    switch (scope) {
    case WeaponEntities:
        return "weapons";
    case PartEntities:
        return "weapon_parts";
    case WeaponAppearances:
        return "weapons_appearances";
    case PartAppearances:
        return "parts_appearances";
    }
    return "unknown";
}

const char* StatusName(FactoryLookupStatus status)
{
    using enum FactoryLookupStatus;
    switch (status) {
    case AliasNone:
        return "alias-none";
    case ScopeUnavailable:
        return "scope-unavailable";
    case MissingInScope:
        return "missing-in-scope";
    case Unique:
        return "unique";
    case Ambiguous:
        return "ambiguous";
    case UnexpectedPath:
        return "unexpected-path";
    }
    return "unknown";
}

void ReportLookup(spdlog::logger& logger, const char* label, const FactoryAliasResolution& result)
{
    logger.info("[Temporary] [DF] lookup; label={}; status={}; matches={}", label,
                StatusName(result.status), result.matches.size());
    if (result.matches.size() == 1) {
        const auto& match = result.matches.front();
        logger.info("[Temporary] [DF] match; label={}; catalogue={}; row={}; alias={}; "
                    "path={}; resource={}",
                    label, ScopeName(match.scope), match.row.sourceRow, match.row.aliasText,
                    match.row.path, match.row.resource.hash);
    }
}

Step ResolveControls(Pipeline::Context& context, spdlog::logger& logger)
{
    auto& payload = context.GetPayload();
    if (payload.records.size() != recordNames.size() ||
        payload.catalogues.size() != scopes.size()) {
        return Fail(ProbeFailure::UnexpectedPayload);
    }

    using enum FactoryAliasDomain;
    using enum FactoryLookupStatus;
    const auto& tables = payload.catalogues;
    const auto& root = payload.records[0];
    const auto& iconic = payload.records[1];
    const auto& scope = payload.records[2];
    const auto& dummy = payload.records[3];

    const auto entity = ResolveFactoryAlias(tables, Entity, root.entityName);
    const auto overall = ResolveFactoryAlias(tables, Appearance, root.appearanceResourceName);
    const auto panam = ResolveFactoryAlias(tables, Appearance, iconic.appearanceResourceName);
    const auto optic = ResolveFactoryAlias(tables, Appearance, scope.appearanceResourceName);
    const auto noAlias = ResolveFactoryAlias(tables, Appearance, dummy.appearanceResourceName);
    const auto missing = ResolveFactoryAlias(tables, Appearance,
                                             RED4ext::CName("skinshaker_temporary_missing_alias"));
    const auto unavailable = ResolveFactoryAlias({}, Appearance, root.appearanceResourceName);
    ReportLookup(logger, "root-entity", entity);
    ReportLookup(logger, "root-appearance", overall);
    ReportLookup(logger, "iconic-appearance", panam);
    ReportLookup(logger, "scope-appearance", optic);
    ReportLookup(logger, "dummy-appearance", noAlias);
    ReportLookup(logger, "absent-alias", missing);
    ReportLookup(logger, "absent-catalogues", unavailable);

    if (entity.status != Unique || overall.status != Unique || panam.status != Unique ||
        optic.status != Unique) {
        return Fail(ProbeFailure::UnexpectedLookup);
    }

    // Worker-only duplicate-row control; never modifies the engine catalogue.
    const auto& match = overall.matches.front();
    const FactoryCatalogue duplicate{match.scope, {match.row, match.row}};
    const auto ambiguous =
        ResolveFactoryAlias(std::span(&duplicate, 1), Appearance, root.appearanceResourceName);
    ReportLookup(logger, "duplicate-control", ambiguous);

    payload.provider = match.row.resource;
    payload.joinsMatch = entity.matches.front().row.path.ends_with("weapon_root.ent") &&
                         payload.provider == panam.matches.front().row.resource &&
                         payload.provider != optic.matches.front().row.resource &&
                         noAlias.status == AliasNone && missing.status == MissingInScope &&
                         unavailable.status == ScopeUnavailable && ambiguous.status == Ambiguous &&
                         ambiguous.matches.size() == 2;
    return Advance{};
}

bool ReportSlots(const WeaponSlotConfiguration& slots, RED4ext::TweakDBID expectedScope,
                 spdlog::logger& logger)
{
    std::size_t candidates = 0;
    std::size_t nullItems = 0;
    std::size_t nullPresets = 0;
    bool scopeLinked = false;

    for (const auto* list : {&slots.baseSlots, &slots.presetSlots}) {
        for (const auto& entry : *list) {
            candidates += entry.candidates.size();
            nullItems += static_cast<std::size_t>(std::ranges::count_if(
                entry.candidates, [](const auto& candidate) { return !candidate.itemID; }));
        }
    }

    for (const auto& entry : slots.presetSlots) {
        nullPresets += entry.presetItemID ? 0U : 1U;
        if (entry.attachment &&
            entry.attachment->slotID == RED4ext::TweakDBID("AttachmentSlots.Scope") &&
            entry.presetItemID && *entry.presetItemID == expectedScope) {
            scopeLinked = true;
        }
    }

    logger.info("[Temporary] [DF] configured slots; base={}; presets={}; candidateEdges={}; "
                "nullCandidates={}; nullPresets={}; scopeLinked={}",
                slots.baseSlots.size(), slots.presetSlots.size(), candidates, nullItems,
                nullPresets, scopeLinked);

    // Prior E01 controls, not limits or selection policy for the reusable adapter.
    return slots.baseSlots.size() == 5 && slots.presetSlots.size() == 7 && candidates == 268 &&
           nullPresets == 2 && scopeLinked;
}

bool PinProbeModule()
{
    static wchar_t moduleAnchor = L'\0';
    HMODULE module = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_PIN,
                              &moduleAnchor, &module) != FALSE;
}

} // namespace

void DiscoveryProbe::Start(ExecutionHost& host, const PostNativeTask& native,
                           const NativeFlightRegistry::RequestFactory& factory,
                           const std::shared_ptr<spdlog::logger>& logger)
{
    if (!PinProbeModule()) {
        logger->warn("[Temporary] [DF] callback code not pinned; no jobs admitted");
        return;
    }

    // This bounded smoke test preserves the last request checkpoint even on an early hang.
    // The existing asynchronous sink still owns the actual file flush.
    logger->flush_on(spdlog::level::info);
    logger->info("[Temporary] [DF] probe started; nativeThread={}", GetCurrentThreadId());
    std::vector<Pipeline::StageType> stages;
    stages.reserve(recordNames.size() + scopes.size() + 5);

    for (std::size_t index = 0; index < recordNames.size(); ++index) {
        stages.emplace_back([native, logger, index](Pipeline::Context& context) -> Step {
            logger->info("[Temporary] [DF] record request; name={}", recordNames[index]);
            return context.Await<ItemAppearanceResult>(
                MakeItemAppearanceRequest(native, context.GetRecipe()[index]),
                [logger, index](Pipeline::Context& resumed, ItemAppearanceResult result) {
                    return Consume(std::move(result), [&](ItemAppearanceRecord value) -> Step {
                        logger->info("[Temporary] [DF] record; name={}; entity={}; alias={}; "
                                     "configuredName={}; tags={}; isPart={}; usesVariants={}",
                                     recordNames[index], value.entityName.hash,
                                     value.appearanceResourceName.hash, value.appearanceName.hash,
                                     value.visualTags.size(), value.isPart, value.usesVariants);
                        resumed.GetPayload().records.push_back(std::move(value));
                        return Advance{};
                    });
                });
        });
    }

    const auto negativeRecord = [native, logger](const char* name, RecordReadError expected) {
        return [native, logger, name, expected](Pipeline::Context& context) -> Step {
            return context.Await<ItemAppearanceResult>(
                MakeItemAppearanceRequest(native, RED4ext::TweakDBID(name)),
                [logger, expected](Pipeline::Context& resumed,
                                   ItemAppearanceResult result) -> Step {
                    if (const auto* error = std::get_if<NativeRequestError>(&result)) {
                        return Fail(*error);
                    }

                    const auto& read = std::get<RecordReadResult<ItemAppearanceRecord>>(result);
                    const auto* failure = std::get_if<RecordReadFailure>(&read);
                    if (!failure) {
                        return Fail(ProbeFailure::UnexpectedRecord);
                    }
                    if (failure->error != expected) {
                        return Fail(*failure);
                    }

                    if (expected == RecordReadError::RecordNotFound) {
                        resumed.GetPayload().missingRecord = true;
                    } else {
                        resumed.GetPayload().wrongType = true;
                    }

                    logger->info("[Temporary] [DF] negative record control matched; error={}",
                                 static_cast<unsigned>(expected));
                    return Advance{};
                });
        };
    };
    stages.push_back(negativeRecord("Items.SkinShaker_Temporary_Missing_Record",
                                    RecordReadError::RecordNotFound));
    stages.push_back(negativeRecord("AttachmentSlots.Scope", RecordReadError::WrongRecordType));

    stages.emplace_back([native, logger](Pipeline::Context& context) -> Step {
        logger->info("[Temporary] [DF] configured slot request");
        return context.Await<WeaponSlotConfigurationResult>(
            MakeWeaponSlotConfigurationRequest(native, context.GetRecipe()[0]),
            [logger](Pipeline::Context& resumed, WeaponSlotConfigurationResult result) {
                return Consume(std::move(result), [&](WeaponSlotConfiguration value) -> Step {
                    resumed.GetPayload().slotsMatch =
                        ReportSlots(value, resumed.GetRecipe()[2], *logger);
                    resumed.GetPayload().slots = std::move(value);
                    return Advance{};
                });
            });
    });

    for (const auto scope : scopes) {
        stages.emplace_back([factory, native, logger, scope](Pipeline::Context& context) -> Step {
            logger->info("[Temporary] [DF] catalogue request; scope={}", ScopeName(scope));
            return context.Await<FactoryCatalogueResult>(
                MakeFactoryCatalogueRequest(factory, native, scope),
                [logger](Pipeline::Context& resumed, FactoryCatalogueResult result) {
                    return Consume(std::move(result), [&](FactoryCatalogue value) -> Step {
                        logger->info("[Temporary] [DF] catalogue; scope={}; rows={}",
                                     ScopeName(value.scope), value.rows.size());
                        resumed.GetPayload().catalogues.push_back(std::move(value));
                        return Advance{};
                    });
                });
        });
    }

    stages.emplace_back(
        [logger](Pipeline::Context& context) { return ResolveControls(context, *logger); });

    stages.emplace_back([native, factory, logger](Pipeline::Context& context) -> Step {
        logger->info("[Temporary] [DF] package request; provider={}; definition=default",
                     context.GetPayload().provider.hash);
        return context.Await<AppearancePackageResult>(
            MakeAppearancePackageRequest(
                factory, native, {context.GetPayload().provider, RED4ext::CName("default")}),
            [logger](Pipeline::Context& resumed, AppearancePackageResult result) {
                return Consume(std::move(result), [&](AppearancePackage value) -> Step {
                    const auto meshes = std::ranges::count_if(
                        value.components, [](const auto& c) { return c.mesh.has_value(); });
                    resumed.GetPayload().packageMatch =
                        value.key.provider == resumed.GetPayload().provider &&
                        value.key.definition == RED4ext::CName("default") &&
                        value.components.size() == 20 && meshes == 10;
                    logger->info(
                        "[Temporary] [DF] package; components={}; meshes={}; workerThread={}",
                        value.components.size(), meshes, GetCurrentThreadId());
                    return Advance{};
                });
            });
    });

    Pipeline pipeline(std::move(stages), [](Payload&& payload) { return std::move(payload); });
    Recipe recipe{};
    for (std::size_t i = 0; i < recordNames.size(); ++i) {
        recipe[i] = RED4ext::TweakDBID(recordNames[i]);
    }

    operation = host.Submit(pipeline, recipe, {}, [logger](Pipeline::Outcome outcome) {
        try {
            if (const auto* value = std::get_if<Payload>(&outcome)) {
                logger->info("[Temporary] [DF] probe complete; joinsMatch={}; slotsMatch={}; "
                             "missingRecord={}; wrongType={}; packageMatch={}",
                             value->joinsMatch, value->slotsMatch, value->missingRecord,
                             value->wrongType, value->packageMatch);
            } else if (const auto* failed = std::get_if<Pipeline::Failed>(&outcome)) {
                logger->warn("[Temporary] [DF] stage failed; stage={}; records={}; catalogues={}",
                             failed->stageIndex, failed->partial.records.size(),
                             failed->partial.catalogues.size());
                if (const auto* reason = std::get_if<Failure>(&failed->reason)) {
                    std::visit(
                        [&logger](const auto& error) {
                            using Error = std::decay_t<decltype(error)>;
                            if constexpr (std::is_same_v<Error, RecordReadFailure>) {
                                logger->warn("[Temporary] [DF] record failure; code={}; record={}; "
                                             "getter={}",
                                             static_cast<unsigned>(error.error),
                                             error.recordID.value, error.getter.hash);
                            } else if constexpr (std::is_same_v<Error, FactoryCatalogueFailure>) {
                                logger->warn(
                                    "[Temporary] [DF] catalogue failure; scope={}; code={}; row={}",
                                    ScopeName(error.scope), static_cast<unsigned>(error.error),
                                    error.row ? std::to_string(*error.row) : "n/a");
                            } else {
                                logger->warn("[Temporary] [DF] domain failure; code={}",
                                             static_cast<unsigned>(error));
                            }
                        },
                        *reason);
                }
            } else {
                logger->info("[Temporary] [DF] cancelled");
            }
            logger->flush();
        } catch (...) {
            return;
        }
    });

    if (!operation) {
        logger->warn("[Temporary] [DF] operation rejected");
    }
}

void DiscoveryProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }
}

} // namespace SkinShaker
