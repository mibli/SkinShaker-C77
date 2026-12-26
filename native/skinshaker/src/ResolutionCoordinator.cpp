#include "ResolutionCoordinator.hpp"

#include <spdlog/logger.h>

#include <algorithm>
#include <sstream>
#include <type_traits>
#include <utility>
#include <variant>

namespace SkinShaker {
namespace {

using namespace IronFixer;

ItemOwnerContext NativeContext(TargetContext context)
{
    return context == TargetContext::World ? ItemOwnerContext::World
                                           : ItemOwnerContext::InventoryPreview;
}

const char* ContextName(TargetContext context)
{
    return context == TargetContext::World ? "world" : "preview";
}

OwnedItemIdentity ExpectedItem(TargetContext context, const TargetSelection& target)
{
    RED4ext::ItemID item{};
    item.tdbid.value = target.item.record;
    item.rngSeed = target.item.seed;
    item.uniqueCounter = target.item.counter;
    item.structure = target.item.structure;
    item.flags = target.item.flags;
    RED4ext::ent::EntityID owner{};
    owner.hash = target.owner;
    return {NativeContext(context), owner, item};
}

bool MatchesIdentity(const LiveAssemblyIdentity& identity, const OwnedItemIdentity& expected)
{
    return OwnedItemIdentity{identity.context, identity.owner, identity.item} == expected;
}

void LogIdentityMismatch(spdlog::logger& logger, std::uint64_t id, const char* path,
                         const TargetSelection& target, const LiveAssemblyIdentity& observed)
{
    const auto& item = observed.item;
    logger.debug("Live discarded; request={}; context={}; record={}; "
                 "reason=identity-mismatch; "
                 "expected(owner={},seed={},counter={},structure={},flags={}); "
                 "observed(context={},owner={},record={},seed={},counter={},"
                 "structure={},flags={},weapon={})",
                 id, path, target.item.record, target.owner, target.item.seed, target.item.counter,
                 target.item.structure, target.item.flags, static_cast<unsigned>(observed.context),
                 observed.owner.hash, item.tdbid.value, item.rngSeed, item.uniqueCounter,
                 item.structure, item.flags, observed.weapon.hash);
}

template <class Error> int ErrorCode(const Error& error)
{
    if constexpr (std::is_enum_v<Error>) {
        return static_cast<int>(error);
    } else if constexpr (requires { error.error; }) {
        return static_cast<int>(error.error);
    } else {
        return -1;
    }
}

template <class Failure>
void LogFailure(spdlog::logger& logger, const char* path, std::uint64_t id, std::uint64_t record,
                const Failure& failure)
{
    std::visit(
        [&](const auto& error) {
            using Error = std::decay_t<decltype(error)>;

            if constexpr (std::is_same_v<Error, PipelineError>) {
                logger.debug("{} failed; request={}; record={}; stage={}; pipelineError={}", path,
                             id, record, failure.stageIndex, ErrorCode(error));
            } else {
                const auto code =
                    std::visit([](const auto& value) { return ErrorCode(value); }, error);
                logger.debug("{} failed; request={}; record={}; stage={}; domain={}; code={}", path,
                             id, record, failure.stageIndex, error.index(), code);
            }
        },
        failure.reason);
}

template <class Failure> std::string DescribeFailure(const char* label, const Failure& failure)
{
    std::ostringstream display;
    display << label << " failed; stage=" << failure.stageIndex;
    std::visit(
        [&display](const auto& error) {
            using Error = std::decay_t<decltype(error)>;
            if constexpr (std::is_same_v<Error, PipelineError>) {
                display << "; pipelineError=" << ErrorCode(error);
            } else {
                display << "; domain=" << error.index();
                std::visit(
                    [&display](const auto& value) {
                        display << "; code=" << ErrorCode(value);
                        if constexpr (requires { value.method; }) {
                            display << "; methodHash=" << value.method.hash;
                        }
                    },
                    error);
            }
        },
        failure.reason);
    return display.str();
}

std::string DisplayName(RED4ext::CName name)
{
    const auto* text = name.ToString();
    return text && *text ? std::string(text) : std::to_string(name.hash);
}

void DescribeRecord(std::ostringstream& display, const EquippedWeaponAppearance& query,
                    RED4ext::TweakDBID recordID)
{
    const auto found = std::ranges::find(query.records, recordID, &LogicalRecordEvidence::recordID);
    if (found == query.records.end()) {
        display << "record unavailable";
        return;
    }

    const auto& alias = found->alias;
    if (!alias) {
        display << "record unavailable";
        return;
    }

    if (alias->status != FactoryLookupStatus::Unique) {
        display << "provider lookup status=" << static_cast<unsigned>(alias->status);
        return;
    }

    const auto& row = alias->matches.front().row;
    display << row.aliasText << " | ";
    const auto provider =
        std::ranges::find(query.providers, row.resource, &EquippedProviderCatalogue::provider);
    const auto* catalogue = provider == query.providers.end()
                                ? nullptr
                                : std::get_if<AppearanceCatalogue>(&provider->read);
    if (!catalogue) {
        display << "catalogue unavailable";
        return;
    }

    display << "candidates: ";
    constexpr std::size_t displayLimit = 64;
    const auto count = std::min(displayLimit, catalogue->definitions.size());
    for (std::size_t index = 0; index < count; ++index) {
        if (index != 0) {
            display << ", ";
        }

        display << DisplayName(catalogue->definitions[index].name);
    }

    if (count < catalogue->definitions.size()) {
        display << " (+" << catalogue->definitions.size() - count << " more)";
    }
}

std::string DescribeEquipment(const EquippedWeaponAppearance& query,
                              const std::shared_ptr<const ResolvedTargetAppearance>& live)
{
    std::ostringstream display;
    display << "Weapon slot " << query.slot.index + 1 << ": ";
    const auto& identity = query.slot.item;
    if (!identity) {
        display << "empty";
        return display.str();
    }

    const auto& item = identity->item;
    display << "record=" << item.tdbid.value << ", seed=" << item.rngSeed
            << ", counter=" << item.uniqueCounter
            << ", structure=" << static_cast<unsigned>(item.structure)
            << ", flags=" << static_cast<unsigned>(item.flags) << "\nRoot: ";
    DescribeRecord(display, query, item.tdbid);

    if (query.composition) {
        for (const auto& part : query.composition->parts) {
            display << "\nPart slot=" << part.slot.value << ", record=" << part.item.tdbid.value
                    << ", seed=" << part.item.rngSeed << ", counter=" << part.item.uniqueCounter
                    << " | ";
            DescribeRecord(display, query, part.item.tdbid);
        }
    }

    const InstalledComposition* liveComposition = nullptr;
    if (live) {
        const auto& observedComposition = live->observed.composition;
        if (observedComposition) {
            liveComposition = &*observedComposition;
        }
    }
    const auto& composition = query.composition;
    if (live && liveComposition && MatchesIdentity(live->observed.assembly.identity, *identity) &&
        composition &&
        std::is_permutation(composition->parts.begin(), composition->parts.end(),
                            liveComposition->parts.begin(), liveComposition->parts.end())) {
        display << "\nObserved world groups (snapshot):";
        for (const auto& group : live->observed.groups) {
            if (group.ExactKey() && group.logicalCandidates.size() == 1) {
                const auto& logical = live->observed.logical[group.logicalCandidates.front()];
                display << "\n  partSlot=";
                const auto partIndex = logical.partIndex;
                if (partIndex) {
                    display << liveComposition->parts[*partIndex].slot.value;
                } else {
                    display << "root";
                }

                display << " | " << DisplayName(group.definition);
            }
        }
    } else {
        display << "\nNo matching world observation; authored candidates only.";
    }

    return display.str();
}

} // namespace

ResolutionCoordinator::ResolutionCoordinator(const NativeFlightRegistry::RequestFactory& factory,
                                             const PostNativeTask& native,
                                             std::shared_ptr<spdlog::logger> logger)
    : logger(std::move(logger)), native(native),
      equipmentPipeline(MakeEquippedWeaponAppearancePipeline(factory, native)),
      livePipeline(MakeLiveAppearanceResolutionPipeline(factory, native)),
      authoredPipeline(MakeAppearanceResolutionPipeline(factory, native)),
      reconciliationPipeline(MakeAppearanceReconciliationPipeline(factory, native))
{
}

void ResolutionCoordinator::Synchronize(const LifecycleCoordinator& lifecycle, ExecutionHost& host)
{
    const auto session = lifecycle.SessionToken();
    const auto previewDemand = lifecycle.PreviewDemandToken();

    for (const auto context : {TargetContext::World, TargetContext::Preview}) {
        auto& current = live[static_cast<std::size_t>(context)];
        auto& selection = selections[static_cast<std::size_t>(context)];
        const auto demand = context == TargetContext::World ? session : previewDemand;
        const auto target = lifecycle.Target(context);

        if (!lifecycle.SessionReady() || !demand || !target ||
            (!target->visual && !target->seeded)) {
            selection.reset();
            current.reset();
            continue;
        }

        // A seed can be read once when already mounted. A subsequent visual event
        // supersedes that provisional observation even if the selection token is unchanged.
        if (current && current->Matches(*target, *demand) &&
            current->target.visual == target->visual) {
            continue;
        }

        selection.reset();
        current.reset();
        current.emplace(*target, *demand, RequestStamp{++nextRequestId, lifecycle.Epoch()});
        SubmitLive(context, *current, host);
    }

    const auto preview = lifecycle.Target(TargetContext::Preview);

    if (!lifecycle.SessionReady() || !previewDemand || !preview) {
        catalogue.reset();
        return;
    }

    if (catalogue && catalogue->Matches(*preview, *previewDemand)) {
        return;
    }

    catalogue.reset();
    catalogue.emplace(*preview, *previewDemand, RequestStamp{++nextRequestId, lifecycle.Epoch()});
    SubmitCatalogue(*catalogue, host);
}

void ResolutionCoordinator::SubmitLive(TargetContext context, LiveRequest& request,
                                       ExecutionHost& host)
{
    const auto target = request.target;
    const auto relevance = request.relevance.get_token();
    const auto id = request.stamp.id;
    const auto path = ContextName(context);
    const auto expected = ExpectedItem(context, target);
    logger->debug("Live request; request={}; epoch={}; context={}; record={}; seed={}; "
                  "visualHint={}; seeded={}; detail=logical",
                  id, request.stamp.epoch, path, target.item.record, target.item.seed,
                  target.visual, target.seeded);
    request.operation = host.Submit(
        livePipeline,
        LiveAppearanceRecipe{NativeContext(context), LiveAppearanceDetail::LogicalAssociations,
                             OwnedItemQuery{expected}},
        {},
        [sink = logger, publication = request.publication, target, relevance, id, expected,
         path](LiveAppearanceResolutionPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || target.token.stop_requested()) {
                    sink->debug(
                        "Live discarded; request={}; context={}; record={}; reason=superseded", id,
                        path, target.item.record);
                    return;
                }

                if (auto* resolved = std::get_if<ResolvedLiveAppearance>(&outcome)) {
                    if (!MatchesIdentity(resolved->assembly.identity, expected)) {
                        if (!resolved->resolvedQuery || *resolved->resolvedQuery != expected) {
                            LogIdentityMismatch(*sink, id, path, target,
                                                resolved->assembly.identity);
                            return;
                        }

                        sink->debug("Live identity resolved through transaction; request={}; "
                                    "context={}; requestedStructure={}; mountedStructure={}; "
                                    "record={}; seed={}; counter={}; flags={}",
                                    id, path, expected.item.structure,
                                    resolved->assembly.identity.item.structure,
                                    resolved->assembly.identity.item.tdbid.value,
                                    resolved->assembly.identity.item.rngSeed,
                                    resolved->assembly.identity.item.uniqueCounter,
                                    resolved->assembly.identity.item.flags);
                    }

                    // No desired finish has been selected yet. An empty target list means
                    // preserve all occurrences, not that the assembly is mutation-ready.
                    auto baseline = ReconcileAppearance(*resolved, {});
                    const auto meshes = std::ranges::count_if(
                        resolved->assembly.components, [](const auto& component) {
                            return component.descriptor.mesh.has_value();
                        });
                    const auto uniqueGroups =
                        std::ranges::count_if(resolved->groups, [](const auto& group) {
                            return group.logicalCandidates.size() == 1;
                        });
                    const auto ambiguousGroups =
                        std::ranges::count_if(resolved->groups, [](const auto& group) {
                            return group.logicalCandidates.size() > 1;
                        });
                    const auto exactGroups =
                        std::ranges::count_if(resolved->groups, [](const auto& group) {
                            return group.ExactKey().has_value();
                        });
                    auto result = std::make_shared<const ResolvedTargetAppearance>(
                        ResolvedTargetAppearance{std::move(*resolved), std::move(baseline)});

                    if (relevance.stop_requested() || target.token.stop_requested()) {
                        sink->debug(
                            "Live discarded; request={}; context={}; record={}; reason=superseded",
                            id, path, target.item.record);
                        return;
                    }

                    publication->result.store(result);
                    const auto& observed = result->observed;
                    sink->debug(
                        "Live resolved; request={}; context={}; record={}; seed={}; weapon={}; "
                        "components={}; meshes={}; groups={}; parts={}; records={}; "
                        "exactGroups={}; uniqueCandidates={}; sharedCandidates={}; tables={}; "
                        "workerThread={}",
                        id, path, target.item.record, target.item.seed,
                        observed.assembly.identity.weapon.hash, observed.assembly.components.size(),
                        meshes, observed.groups.size(),
                        observed.composition ? observed.composition->parts.size() : 0,
                        observed.records.size(), exactGroups, uniqueGroups, ambiguousGroups,
                        observed.catalogueScopes.size(), GetCurrentThreadId());
                    sink->debug("Reconciliation baseline; request={}; context={}; preserved={}; "
                                "comparisons={}; neededDefinitions={}; workerThread={}",
                                id, path, result->baseline.preservedCurrent.size(),
                                result->baseline.comparisons.size(),
                                result->baseline.neededDefinitions.size(), GetCurrentThreadId());
                } else if (const auto* failure =
                               std::get_if<LiveAppearanceResolutionPipeline::Failed>(&outcome)) {
                    // The LR recipe rejects a foreign owner/item before any composition
                    // or catalogue work. The initial rejected snapshot is retained in partial.
                    if (failure->partial.assembly && !failure->partial.resolvedQuery &&
                        !MatchesIdentity(failure->partial.assembly->identity, expected)) {
                        LogIdentityMismatch(*sink, id, path, target,
                                            failure->partial.assembly->identity);
                        LogFailure(*sink, "Identity lookup", id, target.item.record, *failure);
                        return;
                    }

                    LogFailure(*sink, path, id, target.item.record, *failure);
                } else {
                    sink->debug("Live cancelled; request={}; context={}; record={}", id, path,
                                target.item.record);
                }
            } catch (...) {
                // A completion must not throw across the worker host, even if logging fails.
                publication->result.store(nullptr);
                try {
                    sink->error("Resolution delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    request.Link();

    if (!request.operation) {
        logger->debug("Live admission rejected; request={}; context={}; record={}", id, path,
                      target.item.record);
    }
}

void ResolutionCoordinator::SubmitCatalogue(CatalogueRequest& request, ExecutionHost& host)
{
    const auto target = request.target;
    const auto relevance = request.relevance.get_token();
    const auto id = request.stamp.id;
    RED4ext::TweakDBID record;
    record.value = target.item.record;
    logger->debug("Catalogue request; request={}; epoch={}; record={}; seed={}", id,
                  request.stamp.epoch, target.item.record, target.item.seed);
    request.operation = host.Submit(
        authoredPipeline,
        AppearanceResolutionRecipe{
            RecordAppearanceSource{record, {FactoryCatalogueScope::WeaponAppearances}}},
        {},
        [sink = logger, publication = request.publication, target, relevance,
         id](AppearanceResolutionPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || target.token.stop_requested()) {
                    sink->debug("Catalogue discarded; request={}; record={}; reason=superseded", id,
                                target.item.record);
                    return;
                }

                if (auto* resolved = std::get_if<AppearanceResolutionResult>(&outcome)) {
                    if (auto* candidates = std::get_if<ResolvedAppearanceCatalogue>(resolved)) {
                        sink->debug("Catalogue resolved; request={}; record={}; provider={}; "
                                    "definitions={}; workerThread={}",
                                    id, target.item.record, candidates->catalogue.provider.hash,
                                    candidates->catalogue.definitions.size(), GetCurrentThreadId());
                        publication->result.store(
                            std::make_shared<const ResolvedAppearanceCatalogue>(
                                std::move(*candidates)));
                    }
                } else if (const auto* failure =
                               std::get_if<AppearanceResolutionPipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Catalogue", id, target.item.record, *failure);
                } else {
                    sink->debug("Catalogue cancelled; request={}; record={}", id,
                                target.item.record);
                }
            } catch (...) {
                // A completion must not throw across the worker host, even if logging fails.
                publication->result.store(nullptr);
                try {
                    sink->error("Resolution delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    request.Link();

    if (!request.operation) {
        logger->debug("Catalogue admission rejected; request={}; record={}", id,
                      target.item.record);
    }
}

void ResolutionCoordinator::Close() noexcept
{
    equipment.reset();

    for (auto& selection : selections) {
        selection.reset();
    }

    for (auto& request : live) {
        request.reset();
    }

    catalogue.reset();
}

std::shared_ptr<const ResolvedTargetAppearance>
ResolutionCoordinator::Live(TargetContext context) const noexcept
{
    const auto& request = live[static_cast<std::size_t>(context)];
    return request ? request->Result() : nullptr;
}

std::shared_ptr<const ResolvedAppearanceCatalogue> ResolutionCoordinator::Catalogue() const noexcept
{
    return catalogue ? catalogue->Result() : nullptr;
}

void ResolutionCoordinator::QueryEquipped(std::int32_t slot, const LifecycleCoordinator& lifecycle,
                                          ExecutionHost& host,
                                          const std::shared_ptr<AppearanceQueryReply>& reply)
{
    const auto session = lifecycle.SessionToken();
    if (!session || !lifecycle.SessionReady() || slot < 1 || slot > 3) {
        reply->Publish("Query rejected: enter gameplay and choose weapon slot 1, 2 or 3.");
        return;
    }

    equipment.reset();
    equipment.emplace(reply);
    const auto& world = live[static_cast<std::size_t>(TargetContext::World)];
    const auto observation = world ? world->Result() : nullptr;
    const auto observationToken = world ? world->relevance.get_token() : std::stop_token{};
    const auto id = ++nextRequestId;
    logger->info("Equipment query; request={}; slot={}; epoch={}", id, slot, lifecycle.Epoch());
    equipment->operation = host.Submit(
        equipmentPipeline, slot - 1, {},
        [sink = logger, post = native, reply, session = *session, id, slot, observation,
         observationToken](EquippedWeaponAppearancePipeline::Outcome outcome) noexcept {
            try {
                if (session.stop_requested() || reply->Token().stop_requested()) {
                    return;
                }

                if (auto* resolved = std::get_if<EquippedWeaponAppearance>(&outcome)) {
                    const auto parts =
                        resolved->composition ? resolved->composition->parts.size() : 0;
                    const auto record =
                        resolved->slot.item ? resolved->slot.item->item.tdbid.value : 0;
                    const auto seed = resolved->slot.item ? resolved->slot.item->item.rngSeed : 0;
                    const auto item =
                        resolved->slot.item ? resolved->slot.item->item : RED4ext::ItemID{};
                    const auto available =
                        std::ranges::count_if(resolved->providers, [](const auto& provider) {
                            return std::holds_alternative<AppearanceCatalogue>(provider.read);
                        });
                    sink->info("Equipment resolved; request={}; slot={}; record={}; seed={}; "
                               "counter={}; structure={}; flags={}; parts={}; records={}; "
                               "providers={}; catalogues={}; workerThread={}",
                               id, slot, record, seed, item.uniqueCounter, item.structure,
                               item.flags, parts, resolved->records.size(),
                               resolved->providers.size(), available, GetCurrentThreadId());
                    // CName text belongs to the engine. Resolve it only on the verified context;
                    // publish an owned string to CET, not native objects or a delayed log dump.
                    auto owned = std::make_shared<EquippedWeaponAppearance>(std::move(*resolved));
                    if (!post([reply, session, owned, observation,
                               observationToken](NativeAccess access) noexcept {
                            try {
                                if (session.stop_requested() || reply->Token().stop_requested()) {
                                    return;
                                }

                                reply->Publish(access == NativeAccess::Available
                                                   ? DescribeEquipment(
                                                         *owned, observationToken.stop_requested()
                                                                     ? nullptr
                                                                     : observation)
                                                   : "Native display context unavailable.");
                            } catch (...) {
                                reply->Cancel();
                            }
                        })) {
                        reply->Publish("Native display admission rejected.");
                    }
                } else if (const auto* failure =
                               std::get_if<EquippedWeaponAppearancePipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Equipment", id, 0, *failure);
                    reply->Publish(DescribeFailure("Equipment query", *failure));
                } else {
                    reply->Publish("Equipment query cancelled.");
                }
            } catch (...) {
                reply->Cancel();
            }
        });
    if (!equipment->operation) {
        reply->Publish("Equipment query admission rejected.");
        return;
    }

    equipment->replyStop.emplace(reply->Token(), [request = &*equipment] {
        if (request->operation) {
            request->operation->Cancel();
        }
    });
    equipment->sessionStop.emplace(*session, [reply] { reply->Cancel(); });
}

void ResolutionCoordinator::SelectEquipped(std::int32_t slot, RED4ext::TweakDBID partSlot,
                                           RED4ext::CName definition,
                                           const LifecycleCoordinator& lifecycle,
                                           ExecutionHost& host,
                                           const std::shared_ptr<AppearanceQueryReply>& reply)
{
    const auto reject = [&](std::string reason) {
        logger->info("Equipment selection rejected; slot={}; partSlot={}; reason={}", slot,
                     partSlot.value, reason);
        reply->Publish(std::move(reason));
    };
    const auto session = lifecycle.SessionToken();
    if (!session || !lifecycle.SessionReady() || slot < 1 || slot > 3 || definition.IsNone()) {
        reject("Selection rejected: invalid slot/definition or gameplay not ready.");
        return;
    }

    const auto equipped = ReadEquippedWeapon(slot - 1, *session);
    const auto* weapon = std::get_if<EquippedWeaponSlot>(&equipped);
    if (!weapon) {
        const auto& failed = std::get<InstalledCompositionFailure>(equipped);
        reject(
            "Equipment lookup failed; code=" + std::to_string(static_cast<unsigned>(failed.error)) +
            "; methodHash=" + std::to_string(failed.method.hash));
        return;
    }

    const auto& currentSlot = live[static_cast<std::size_t>(TargetContext::World)];
    const auto* current = currentSlot ? &*currentSlot : nullptr;
    const auto snapshot = current ? current->Result() : nullptr;
    const auto& item = weapon->item;
    if (!current || !snapshot || !item ||
        !MatchesIdentity(snapshot->observed.assembly.identity, *item)) {
        reject("Draw the weapon in that slot and wait for its current world resolution.");
        return;
    }

    const auto& observed = snapshot->observed;
    const auto& composition = observed.composition;
    if (!composition) {
        reject("Selection rejected: installed composition not observed.");
        return;
    }

    const auto& parts = composition->parts;
    std::optional<std::size_t> partIndex;
    if (partSlot.IsValid()) {
        const auto found = std::ranges::find(parts, partSlot, &InstalledPart::slot);
        if (found == parts.end() ||
            std::ranges::count(parts, partSlot, &InstalledPart::slot) != 1) {
            reject("Selection rejected: no unique installed part for that slot.");
            return;
        }

        partIndex = static_cast<std::size_t>(found - parts.begin());
    }

    const auto logical =
        std::ranges::find(observed.logical, partIndex, &LogicalAppearanceOccurrence::partIndex);
    if (logical == observed.logical.end()) {
        reject("Selection rejected: logical occurrence not observed.");
        return;
    }

    const auto logicalIndex = static_cast<std::size_t>(logical - observed.logical.begin());
    std::optional<std::size_t> groupIndex;
    for (std::size_t index = 0; index < observed.groups.size(); ++index) {
        const auto& group = observed.groups[index];
        if (!group.ExactKey() || group.logicalCandidates.size() != 1 ||
            group.logicalCandidates.front() != logicalIndex) {
            continue;
        }

        if (groupIndex) {
            reject("Selection rejected: multiple observed groups for this part.");
            return;
        }

        groupIndex = index;
    }

    if (!groupIndex) {
        reject("Selection rejected: no uniquely associated observed provider group.");
        return;
    }

    static_cast<void>(
        Select(TargetContext::World, current->stamp.id, *groupIndex, definition, host, reply));
}

bool ResolutionCoordinator::Select(TargetContext context, std::uint64_t observationId,
                                   std::size_t groupIndex, RED4ext::CName definition,
                                   ExecutionHost& host,
                                   const std::shared_ptr<AppearanceQueryReply>& reply)
{
    const auto index = static_cast<std::size_t>(context);
    const auto& slot = live[index];
    const auto* current = slot ? &*slot : nullptr;
    const auto snapshot = current ? current->Result() : nullptr;
    if (!current || !snapshot || current->stamp.id != observationId ||
        groupIndex >= snapshot->observed.groups.size() || definition.IsNone()) {
        logger->info("Selection rejected; context={}; observation={}; group={}; "
                     "reason=stale-or-invalid",
                     ContextName(context), observationId, groupIndex);
        reply->Publish("Selection rejected: live observation changed or invalid request.");
        return false;
    }

    const auto key = snapshot->observed.groups[groupIndex].ExactKey();
    if (!key) {
        logger->info("Selection rejected; observation={}; group={}; reason=incomplete-stamp",
                     observationId, groupIndex);
        reply->Publish("Selection rejected: incomplete provider stamp.");
        return false;
    }

    auto& selection = selections[index];
    selection.reset();
    selection.emplace(current->target, current->relevance.get_token(),
                      RequestStamp{++nextRequestId, current->stamp.epoch});
    selection->reply = reply;

    const auto id = selection->stamp.id;
    const auto relevance = selection->relevance.get_token();
    const auto targetToken = selection->target.token;
    const auto demand = selection->demand;
    const auto path = ContextName(context);

    // Keep the exact immutable observation alive without copying it or holding the coordinator.
    auto observation = std::shared_ptr<const ResolvedLiveAppearance>(snapshot, &snapshot->observed);
    const AppearanceDefinitionKey desired{key->provider, definition};
    const auto record = snapshot->observed.assembly.identity.item.tdbid.value;
    logger->info("Selection request; request={}; observation={}; context={}; provider={}; "
                 "current={}; desired={}",
                 id, observationId, path, key->provider.hash, key->definition.hash,
                 definition.hash);
    selection->operation = host.Submit(
        reconciliationPipeline,
        AppearanceReconciliationRecipe{std::move(observation), {{*key, desired, {}}}}, {},
        [sink = logger, publication = selection->publication, reply, relevance, targetToken, demand,
         id, observationId, path,
         record](AppearanceReconciliationPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || targetToken.stop_requested() ||
                    demand.stop_requested()) {
                    sink->info("Selection discarded; request={}; observation={}; reason=superseded",
                               id, observationId);
                    return;
                }

                if (auto* resolved = std::get_if<ResolvedAppearanceReconciliation>(&outcome)) {
                    auto result = std::make_shared<const ResolvedAppearanceReconciliation>(
                        std::move(*resolved));
                    if (relevance.stop_requested() || targetToken.stop_requested() ||
                        demand.stop_requested()) {
                        sink->info(
                            "Selection discarded; request={}; observation={}; reason=superseded",
                            id, observationId);
                        return;
                    }

                    publication->result.store(result);
                    std::ostringstream display;
                    display << "Read-only comparison complete. Preserved occurrences: "
                            << result->comparison.preservedCurrent.size() << "\n";
                    for (const auto& group : result->comparison.comparisons) {
                        const auto materials =
                            std::ranges::count_if(group.pairs, [](const auto& pair) {
                                return pair.difference == ComponentDifference::MeshAppearanceOnly;
                            });
                        const auto structural =
                            std::ranges::count_if(group.pairs, [](const auto& pair) {
                                return pair.difference == ComponentDifference::OtherFields;
                            });
                        display << "Status=" << static_cast<unsigned>(group.status)
                                << "; pairs=" << group.pairs.size()
                                << "; material-only=" << materials
                                << "; other fields=" << structural
                                << "; unmatched current/desired=" << group.unmatchedCurrent.size()
                                << "/" << group.unmatchedDesired.size()
                                << "; ambiguous current/desired=" << group.ambiguousCurrent.size()
                                << "/" << group.ambiguousDesired.size() << "\n";
                        sink->info("Selection comparison; request={}; status={}; pairs={}; "
                                   "materialOnly={}; otherFields={}; unmatchedCurrent={}; "
                                   "unmatchedDesired={}; ambiguousCurrent={}; ambiguousDesired={}",
                                   id, static_cast<unsigned>(group.status), group.pairs.size(),
                                   materials, structural, group.unmatchedCurrent.size(),
                                   group.unmatchedDesired.size(), group.ambiguousCurrent.size(),
                                   group.ambiguousDesired.size());
                    }

                    reply->Publish(display.str());
                    sink->info("Selection resolved; request={}; observation={}; context={}; "
                               "preserved={}; groups={}; neededDefinitions={}; workerThread={}",
                               id, observationId, path, result->comparison.preservedCurrent.size(),
                               result->comparison.comparisons.size(),
                               result->comparison.neededDefinitions.size(), GetCurrentThreadId());
                } else if (const auto* failure =
                               std::get_if<AppearanceReconciliationPipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Selection", id, record, *failure);
                    reply->Publish(DescribeFailure("Selection", *failure));
                } else {
                    reply->Publish("Selection cancelled.");
                    sink->info("Selection cancelled; request={}; observation={}", id,
                               observationId);
                }
            } catch (...) {
                publication->result.store(nullptr);
                try {
                    reply->Publish("Selection delivery failed.");
                    sink->error("Selection delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    selection->Link();
    if (!selection->operation) {
        logger->info("Selection admission rejected; request={}", id);
        reply->Publish("Selection admission rejected.");
        return false;
    }

    return true;
}

std::shared_ptr<const ResolvedAppearanceReconciliation>
ResolutionCoordinator::Reconciliation(TargetContext context) const noexcept
{
    const auto& selection = selections[static_cast<std::size_t>(context)];
    return selection ? selection->Result() : nullptr;
}

} // namespace SkinShaker
