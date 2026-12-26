#include "ResolutionCoordinator.hpp"

#include <spdlog/logger.h>

#include <algorithm>
#include <utility>

namespace SkinShaker {
namespace {
using namespace IronFixer;

// A preview clone has contextual flags, not player-owned identity. Limit this experiment
// to the observed 0/1 representation and require the exact installed child as a second check.
bool MatchesPreview(const RED4ext::ItemID& owned, const RED4ext::ItemID& preview)
{
    return owned.flags == 0 && preview.flags == 1 && owned.tdbid == preview.tdbid &&
           owned.rngSeed == preview.rngSeed && owned.uniqueCounter == preview.uniqueCounter &&
           owned.structure == preview.structure;
}

std::optional<AppearanceDefinitionKey> UniqueGroup(const ResolvedLiveAppearance& observed,
                                                   std::optional<std::size_t> part,
                                                   bool requireUniqueAssociation)
{
    const auto logical =
        std::ranges::find(observed.logical, part, &LogicalAppearanceOccurrence::partIndex);
    if (logical == observed.logical.end()) {
        return {};
    }

    const auto index = static_cast<std::size_t>(logical - observed.logical.begin());
    std::optional<AppearanceDefinitionKey> result;
    for (const auto& group : observed.groups) {
        const auto key = group.ExactKey();
        if (!key || (requireUniqueAssociation && group.logicalCandidates.size() != 1) ||
            std::ranges::find(group.logicalCandidates, index) == group.logicalCandidates.end()) {
            continue;
        }

        if (result) {
            return {};
        }

        result = key;
    }

    return result;
}

bool HasRepeatedMesh(const ResolvedLiveAppearance& observed, const AppearanceDefinitionKey& key)
{
    const auto& components = observed.assembly.components;
    for (const auto& source : components) {
        const auto& descriptor = source.descriptor;
        if (descriptor.appearancePath != key.provider ||
            descriptor.appearanceName != key.definition || !descriptor.mesh) {
            continue;
        }

        if (std::ranges::any_of(components, [&](const auto& peer) {
                const auto& other = peer.descriptor;
                return peer.ordinal != source.ordinal && other.mesh &&
                       other.type == descriptor.type && other.name == descriptor.name &&
                       other.mesh->mesh == descriptor.mesh->mesh;
            })) {
            return true;
        }
    }

    return false;
}

const char* ContextLabel(ItemOwnerContext context)
{
    return context == ItemOwnerContext::World ? "world" : "preview";
}

void LogWrite(spdlog::logger& logger, const char* action, std::uint64_t id,
              const LiveAssemblyIdentity& identity, const ComponentWriteResult& result)
{
    logger.info("Intent {}; intent={}; context={}; weapon={}; status={}; attempted={}; "
                "refreshed={}; assemblyError={}; nativeThread={}",
                action, id, ContextLabel(identity.context), identity.weapon.hash,
                static_cast<unsigned>(result.status), result.attempted, result.refreshed,
                result.assemblyFailure ? static_cast<int>(result.assemblyFailure->error) : -1,
                GetCurrentThreadId());
    for (const auto& step : result.verifiedSteps) {
        const auto* property = step.property == ComponentProperty::MeshAppearance ? "appearance"
                               : step.property == ComponentProperty::ChunkMask    ? "mask"
                                                                                  : "enabled";
        logger.debug("Intent step verified; action={}; intent={}; context={}; weapon={}; "
                     "occurrence={}; property={}",
                     action, id, ContextLabel(identity.context), identity.weapon.hash,
                     step.occurrence, property);
    }
}
} // namespace

void ResolutionCoordinator::RetireExpiredIntentBatches()
{
    const auto before = intentBatches.size();
    std::erase_if(intentBatches, [&](const IntentBatch& held) {
        if (held.lifetime.Status() != AssemblyLifetimeStatus::Expired) {
            return false;
        }

        const auto& identity = held.batch.baseline.identity;
        logger->info("Intent lifetime retired; intent={}; context={}; weapon={}; "
                     "reason=weak-expired; restoration not performed",
                     held.intent, ContextLabel(identity.context), identity.weapon.hash);
        return true;
    });

    if (before != intentBatches.size()) {
        logger->debug("Intent lifetime sweep; retired={}; retained={}",
                      before - intentBatches.size(), intentBatches.size());
    }
}

void ResolutionCoordinator::ExpireIntent(bool closing)
{
    if (intent && (closing || intent->session.stop_requested())) {
        logger->info("Intent expired; intent={}; contextClosing={}", intent->id, closing);
        intent.reset();
        for (auto& request : intentRequests) {
            request.reset();
        }
    }

    std::erase_if(intentBatches, [&](const IntentBatch& held) {
        if (!closing && !held.session.stop_requested()) {
            return false;
        }

        logger->warn("Intent restoration unverified; intent={}; context={}; weapon={}; "
                     "reason={}; batch discarded",
                     held.intent, ContextLabel(held.batch.baseline.identity.context),
                     held.batch.baseline.identity.weapon.hash,
                     closing ? "context-closed" : "session-expired");
        return true;
    });
}

void ResolutionCoordinator::ClearIntent(ExecutionHost& host,
                                        const std::shared_ptr<AppearanceQueryReply>& reply)
{
    if (intent) {
        logger->info("Intent cleared; intent={}; retained={}", intent->id, intentBatches.size());
        intent.reset();
    }

    for (auto& request : intentRequests) {
        request.reset();
    }

    ReconcileIntent(TargetContext::World, host);
    ReconcileIntent(TargetContext::Preview, host);
    reply->Publish("Appearance intent cleared; outstanding exact-assembly restoration batches: " +
                   std::to_string(intentBatches.size()));
}

void ResolutionCoordinator::ReconcileIntent(TargetContext context, ExecutionHost& host)
{
    RetireExpiredIntentBatches();
    ExpireIntent(false);
    if (!intent && intentBatches.empty()) {
        return;
    }

    const auto index = static_cast<std::size_t>(context);
    const auto& current = live[index];
    const auto snapshot = current ? current->Result() : nullptr;
    if (!current || !snapshot) {
        return;
    }

    const auto& observed = snapshot->observed;
    const auto& identity = observed.assembly.identity;
    const auto relevance = current->relevance.get_token();
    const auto found = std::ranges::find_if(intentBatches, [&](const IntentBatch& entry) {
        return entry.batch.baseline.identity == identity;
    });
    // Clearing or changing the choice never authorizes writing to another assembly.
    if (found != intentBatches.end() && (!intent || found->intent != intent->id)) {
        const auto restored = RestoreComponentBatch(found->batch, found->session, &found->lifetime);
        LogWrite(*logger, "restore", found->intent, identity, restored);
        if (restored.status == ComponentWriteStatus::Verified) {
            intentBatches.erase(found);
            logger->debug("Intent batch released; total={}", intentBatches.size());
        }

        // The observation may describe pre-restoration values; wait for another event.
        return;
    }

    if (!intent || intent->session.stop_requested() || !observed.composition) {
        return;
    }

    const auto choice = *intent;
    const bool preview = context == TargetContext::Preview;
    if (preview) {
        if (!MatchesPreview(choice.item.item, identity.item)) {
            return;
        }

        // Keep the player-side identity authoritative. This narrow preview experiment
        // requires the same exact player item still in the explicitly selected equipment slot.
        const auto equipped = ReadEquippedWeapon(choice.slot - 1, relevance);
        const auto* weapon = std::get_if<EquippedWeaponSlot>(&equipped);
        if (!weapon || !weapon->item || *weapon->item != choice.item) {
            logger->debug("Intent preview skipped; intent={}; reason=owner-item-not-confirmed",
                          choice.id);
            return;
        }
    } else if (OwnedItemIdentity{identity.context, identity.owner, identity.item} != choice.item) {
        return;
    }

    const auto& parts = observed.composition->parts;
    const auto part = std::ranges::find(parts, choice.part);
    if (part == parts.end() ||
        std::ranges::count(parts, choice.part.slot, &InstalledPart::slot) != 1) {
        logger->debug("Intent skipped; intent={}; context={}; reason=installed-part-changed",
                      choice.id, ContextLabel(identity.context));
        return;
    }

    const auto partIndex = static_cast<std::size_t>(part - parts.begin());
    const auto key = UniqueGroup(observed, partIndex, true);
    if (!key || key->provider != choice.desired.provider) {
        logger->debug("Intent skipped; intent={}; context={}; reason=provider-not-unique",
                      choice.id, ContextLabel(identity.context));
        return;
    }

    if (found != intentBatches.end()) {
        const auto held = VerifyComponentBatch(found->batch, false, relevance, &found->lifetime);
        LogWrite(*logger, "held-verification", choice.id, identity, held);
        if (held.status != ComponentWriteStatus::Verified) {
            const auto original =
                VerifyComponentBatch(found->batch, true, relevance, &found->lifetime);
            if (original.status == ComponentWriteStatus::Verified) {
                // The exact same assembly reverted to the verified original. Reapply the same
                // batch.
                const auto reapplied =
                    ApplyComponentBatch(found->batch, relevance, &found->lifetime);
                LogWrite(*logger, "reapply", choice.id, identity, reapplied);
                if (reapplied.status != ComponentWriteStatus::Verified ||
                    relevance.stop_requested()) {
                    const auto rollback =
                        RestoreComponentBatch(found->batch, found->session, &found->lifetime);
                    LogWrite(*logger, "rollback", choice.id, identity, rollback);
                    if (rollback.status == ComponentWriteStatus::Verified) {
                        intentBatches.erase(found);
                    }
                }
            } else {
                LogWrite(*logger, "original-verification", choice.id, identity, original);
            }
        }

        return;
    }

    auto& operation = intentRequests[index];
    if (operation && operation->Matches(current->target, relevance)) {
        return;
    }

    operation.reset();
    operation.emplace(current->target, relevance,
                      RequestStamp{++nextRequestId, current->stamp.epoch});
    const auto operationToken = operation->relevance.get_token();
    std::vector<AppearanceGroupTarget> targets{{*key, choice.desired, {}}};
    if (preview && HasRepeatedMesh(observed, *key)) {
        // Root is only a witness for repeated occurrences. Same-named authored root
        // definition is a candidate; every actual peer must match independently and agree.
        const auto root = UniqueGroup(observed, {}, false);
        if (root && root->provider != key->provider) {
            targets.push_back({*root, {root->provider, choice.desired.definition}, {}});
        }
    }

    if (choice.visibility != VisibilityProbe::None) {
        // [Temporary] Derive a synthetic desired group from owned observation values, not from
        // hashes or live writes. Only already-enabled mesh occurrences are considered. The
        // root copy is peer evidence only and cannot authorize unrelated writes.
        for (auto& target : targets) {
            const auto group = std::ranges::find_if(observed.groups, [&](const auto& candidate) {
                return candidate.ExactKey() == target.current;
            });
            if (group == observed.groups.end()) {
                return;
            }

            target.desired = target.current;
            auto& components = target.components.emplace();
            for (const auto ordinal : group->componentIndices) {
                auto descriptor = observed.assembly.components[ordinal].descriptor;
                if (descriptor.name == choice.probeComponent && descriptor.mesh &&
                    descriptor.enabled && descriptor.mesh->chunkMask != 0) {
                    if (choice.visibility == VisibilityProbe::Combined) {
                        descriptor.mesh->appearance = choice.probeAppearance;
                    }
                    if (choice.visibility != VisibilityProbe::Disable) {
                        descriptor.mesh->chunkMask = 0;
                    }
                    if (choice.visibility != VisibilityProbe::ChunkMask) {
                        descriptor.enabled = false;
                    }
                }

                components.push_back(std::move(descriptor));
            }
        }
    }

    const bool peers = targets.size() == 2;
    const auto id = operation->stamp.id;
    auto observation = std::shared_ptr<const ResolvedLiveAppearance>(snapshot, &observed);
    logger->info("Intent reconcile; intent={}; request={}; observation={}; context={}; weapon={}; "
                 "peerEvidence={}",
                 choice.id, id, current->stamp.id, ContextLabel(identity.context),
                 identity.weapon.hash, peers);
    operation->operation = host.Submit(
        reconciliationPipeline,
        AppearanceReconciliationRecipe{std::move(observation), std::move(targets)}, {},
        [coordinator = this, post = native, sink = logger, operationToken, intentId = choice.id, id,
         peers](AppearanceReconciliationPipeline::Outcome outcome) noexcept {
            try {
                if (operationToken.stop_requested()) {
                    return;
                }

                const auto* resolved = std::get_if<ResolvedAppearanceReconciliation>(&outcome);
                if (!resolved) {
                    sink->info("Intent reconciliation unavailable; intent={}; request={}", intentId,
                               id);
                    return;
                }

                for (std::size_t group = 0; group < resolved->comparison.comparisons.size();
                     ++group) {
                    const auto& compared = resolved->comparison.comparisons[group];
                    const auto material =
                        std::ranges::count(compared.pairs, ComponentDifference::MeshAppearanceOnly,
                                           &ComponentCorrespondence::difference);
                    const auto other =
                        std::ranges::count(compared.pairs, ComponentDifference::OtherFields,
                                           &ComponentCorrespondence::difference);
                    const auto masks =
                        std::ranges::count(compared.pairs, ComponentDifference::ChunkMaskOnly,
                                           &ComponentCorrespondence::difference);
                    const auto enabled =
                        std::ranges::count(compared.pairs, ComponentDifference::EnabledOnly,
                                           &ComponentCorrespondence::difference);
                    const auto combined = std::ranges::count(
                        compared.pairs, ComponentDifference::CombinedVisualFields,
                        &ComponentCorrespondence::difference);
                    sink->debug(
                        "Intent comparison; intent={}; request={}; group={}; status={}; pairs={}; "
                        "materialOnly={}; maskOnly={}; enabledOnly={}; combinedVisual={}; "
                        "otherFields={}; "
                        "unmatched={}/{}; ambiguous={}/{}",
                        intentId, id, group, static_cast<unsigned>(compared.status),
                        compared.pairs.size(), material, masks, enabled, combined, other,
                        compared.unmatchedCurrent.size(), compared.unmatchedDesired.size(),
                        compared.ambiguousCurrent.size(), compared.ambiguousDesired.size());
                }

                auto plan = PlanComponentBatch(*resolved, peers);
                auto* batch = std::get_if<ComponentBatch>(&plan);
                if (!batch) {
                    sink->info("Intent plan not admitted; intent={}; request={}; status={}",
                               intentId, id,
                               static_cast<unsigned>(std::get<ComponentPlanStatus>(plan)));
                    return;
                }

                static_cast<void>(post([coordinator, batch = std::move(*batch), operationToken,
                                        intentId, sink](NativeAccess access) mutable noexcept {
                    if (access != NativeAccess::Available || operationToken.stop_requested()) {
                        return;
                    }

                    try {
                        coordinator->ApplyIntentBatch(std::move(batch), intentId, operationToken);
                    } catch (...) {
                        try {
                            sink->error("Intent apply delivery failed; intent={}", intentId);
                        } catch (...) {
                            return;
                        }
                    }
                }));
            } catch (...) {
                try {
                    sink->error("Intent planning failed; intent={}; request={}", intentId, id);
                } catch (...) {
                    return;
                }
            }
        });
    operation->Link();
    if (!operation->operation) {
        logger->info("Intent admission rejected; intent={}; request={}", choice.id, id);
    }
}

void ResolutionCoordinator::ApplyIntentBatch(ComponentBatch batch, std::uint64_t intentId,
                                             const std::stop_token& relevance)
{
    if (!intent || intent->id != intentId || relevance.stop_requested() ||
        intent->session.stop_requested()) {
        return;
    }

    // Keep only actual attempted restoration baselines. Do not silently evict detached
    // assemblies or block unrelated assemblies merely because an older one is retained.
    RetireExpiredIntentBatches();
    constexpr std::size_t maxRetained = 12;
    if (intentBatches.size() >= maxRetained) {
        logger->warn("Intent apply rejected; intent={}; reason=restoration-capacity; retained={}",
                     intentId, intentBatches.size());
        return;
    }

    if (std::ranges::any_of(intentBatches, [&](const IntentBatch& held) {
            return held.batch.baseline.identity == batch.baseline.identity;
        })) {
        logger->warn("Intent apply rejected; intent={}; reason=duplicate-assembly; weapon={}",
                     intentId, batch.baseline.identity.weapon.hash);
        return;
    }

    const auto identity = batch.baseline.identity;
    for (const auto& change : batch.changes) {
        const auto& original = batch.baseline.components[change.occurrence].descriptor;
        if (const auto* appearance = std::get_if<RED4ext::CName>(&change.desired)) {
            if (!original.mesh) {
                logger->warn(
                    "Intent component appearance rejected; reason=missing-mesh-descriptor");
                return;
            }
            logger->debug(
                "Intent component appearance; intent={}; weapon={}; occurrence={}; provider={}; "
                "name={}; original={}; desired={}",
                intentId, identity.weapon.hash, change.occurrence, original.appearancePath.hash,
                original.name.hash, original.mesh->appearance.hash, appearance->hash);
        } else if (const auto* mask = std::get_if<std::uint64_t>(&change.desired)) {
            if (!original.mesh) {
                logger->warn("Intent component mask rejected; reason=missing-mesh-descriptor");
                return;
            }

            logger->debug(
                "Intent component mask; intent={}; weapon={}; occurrence={}; provider={}; "
                "name={}; original={}; desired={}",
                intentId, identity.weapon.hash, change.occurrence, original.appearancePath.hash,
                original.name.hash, original.mesh->chunkMask, *mask);
        } else if (const auto* enabled = std::get_if<bool>(&change.desired)) {
            logger->debug(
                "Intent component toggle; intent={}; weapon={}; occurrence={}; provider={}; "
                "name={}; original={}; desired={}",
                intentId, identity.weapon.hash, change.occurrence, original.appearancePath.hash,
                original.name.hash, original.enabled, *enabled);
        }
    }

    auto& retained =
        intentBatches.emplace_back(IntentBatch{std::move(batch), intentId, intent->session, {}});
    const auto result = ApplyComponentBatch(retained.batch, relevance, &retained.lifetime);
    LogWrite(*logger, "apply", intentId, identity, result);
    if (result.status == ComponentWriteStatus::Verified && !relevance.stop_requested()) {
        logger->debug("Intent batch retained; intent={}; weapon={}; total={}; lifetime={}",
                      intentId, identity.weapon.hash, intentBatches.size(),
                      static_cast<unsigned>(retained.lifetime.Status()));
        return;
    }

    if (result.attempted != 0) {
        const auto restored =
            RestoreComponentBatch(retained.batch, retained.session, &retained.lifetime);
        LogWrite(*logger, "rollback", intentId, identity, restored);
        if (restored.status != ComponentWriteStatus::Verified) {
            return;
        }
    }

    intentBatches.pop_back();
}
} // namespace SkinShaker
