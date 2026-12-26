#include "ResolutionCoordinator.hpp"

#include <spdlog/logger.h>

#include <algorithm>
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

} // namespace

ResolutionCoordinator::ResolutionCoordinator(const NativeFlightRegistry::RequestFactory& factory,
                                             const PostNativeTask& native,
                                             std::shared_ptr<spdlog::logger> logger)
    : logger(std::move(logger)),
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

void ResolutionCoordinator::Inspect(TargetContext context) const
{
    const auto& slot = live[static_cast<std::size_t>(context)];
    const auto* request = slot ? &*slot : nullptr;
    const auto result = request ? request->Result() : nullptr;
    if (!request || !result) {
        logger->info("Selection inspect unavailable; context={}", ContextName(context));
        return;
    }

    logger->info("Selection inspect; context={}; observation={}; weapon={}; groups={}",
                 ContextName(context), request->stamp.id,
                 result->observed.assembly.identity.weapon.hash, result->observed.groups.size());
    for (std::size_t index = 0; index < result->observed.groups.size(); ++index) {
        const auto& group = result->observed.groups[index];
        if (group.ExactKey()) {
            const auto* name = group.definition.ToString();
            logger->info("Selection group; observation={}; index={}; provider={}; definition={}; "
                         "definitionHash={}; components={}; candidates={}",
                         request->stamp.id, index, group.provider.hash, name ? name : "",
                         group.definition.hash, group.componentIndices.size(),
                         group.logicalCandidates.size());
        }
    }
}

bool ResolutionCoordinator::Select(TargetContext context, std::uint64_t observationId,
                                   std::size_t groupIndex, RED4ext::CName definition,
                                   ExecutionHost& host)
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
        return false;
    }

    const auto key = snapshot->observed.groups[groupIndex].ExactKey();
    if (!key) {
        logger->info("Selection rejected; observation={}; group={}; reason=incomplete-stamp",
                     observationId, groupIndex);
        return false;
    }

    auto& selection = selections[index];
    selection.reset();
    selection.emplace(current->target, current->relevance.get_token(),
                      RequestStamp{++nextRequestId, current->stamp.epoch});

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
        [sink = logger, publication = selection->publication, relevance, targetToken, demand, id,
         observationId, path, record](AppearanceReconciliationPipeline::Outcome outcome) noexcept {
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
                    for (const auto& group : result->comparison.comparisons) {
                        const auto materials =
                            std::ranges::count_if(group.pairs, [](const auto& pair) {
                                return pair.difference == ComponentDifference::MeshAppearanceOnly;
                            });
                        const auto structural =
                            std::ranges::count_if(group.pairs, [](const auto& pair) {
                                return pair.difference == ComponentDifference::OtherFields;
                            });
                        sink->info("Selection comparison; request={}; status={}; pairs={}; "
                                   "materialOnly={}; otherFields={}; unmatchedCurrent={}; "
                                   "unmatchedDesired={}; ambiguousCurrent={}; ambiguousDesired={}",
                                   id, static_cast<unsigned>(group.status), group.pairs.size(),
                                   materials, structural, group.unmatchedCurrent.size(),
                                   group.unmatchedDesired.size(), group.ambiguousCurrent.size(),
                                   group.ambiguousDesired.size());
                    }

                    sink->info("Selection resolved; request={}; observation={}; context={}; "
                               "preserved={}; groups={}; neededDefinitions={}; workerThread={}",
                               id, observationId, path, result->comparison.preservedCurrent.size(),
                               result->comparison.comparisons.size(),
                               result->comparison.neededDefinitions.size(), GetCurrentThreadId());
                } else if (const auto* failure =
                               std::get_if<AppearanceReconciliationPipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Selection", id, record, *failure);
                } else {
                    sink->info("Selection cancelled; request={}; observation={}", id,
                               observationId);
                }
            } catch (...) {
                publication->result.store(nullptr);
                try {
                    sink->error("Selection delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    selection->Link();
    if (!selection->operation) {
        logger->info("Selection admission rejected; request={}", id);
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
