#include "EngineNotificationBridge.hpp"
#include "ResolutionCoordinator.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>

namespace SkinShaker {
namespace {

using namespace IronFixer;

// [Temporary, VerifiedEngineContext] Keep unresolved hashes and repeated records visible.
std::string Name(RED4ext::CName name)
{
    const auto* text = name.ToString();
    return fmt::format("{}({})", text ? text : "?", name.hash);
}

void LogRecords(spdlog::logger& log, const ResolvedLiveAppearance& live)
{
    for (std::size_t i = 0; i < live.logical.size(); ++i) {
        const auto& logical = live.logical[i];
        const auto& evidence = live.records[logical.recordIndex];
        const auto* part = logical.partIndex && live.composition
                               ? &live.composition->parts[*logical.partIndex]
                               : nullptr;
        const auto* record =
            evidence.read ? std::get_if<ItemAppearanceRecord>(&*evidence.read) : nullptr;
        log.info("[Temporary] [RWC] logical={}; root={}; slot={}; record={}; entity={}; alias={}; "
                 "appearance={}; isPart={}; variants={}; lookup={}",
                 i, !logical.partIndex, part ? part->slot.value : 0, evidence.recordID.value,
                 record ? Name(record->entityName) : "n/a",
                 record ? Name(record->appearanceResourceName) : "n/a",
                 record ? Name(record->appearanceName) : "n/a", record && record->isPart,
                 record && record->usesVariants,
                 evidence.alias ? static_cast<int>(evidence.alias->status) : -1);

        if (evidence.alias) {
            for (const auto& match : evidence.alias->matches) {
                log.info("[Temporary] [RWC] logical={}; scope={}; provider={}; path={}", i,
                         static_cast<unsigned>(match.scope), match.row.resource.hash,
                         match.row.path);
            }
        }
    }
}

void LogSlots(spdlog::logger& log, const char* kind, const std::vector<ConfiguredSlot>& slots)
{
    for (const auto& slot : slots) {
        std::string candidates;
        for (const auto& candidate : slot.candidates) {
            candidates += fmt::format(" {}", candidate.itemID ? candidate.itemID->value : 0);
        }

        const auto attachment = slot.attachment.value_or(AttachmentSlotDescriptor{{}, "n/a"});
        const auto preset = slot.presetItemID.value_or(RED4ext::TweakDBID{});
        log.info("[Temporary] [RWC] configured={}; relationship={}; slot={}; entitySlot={}; "
                 "presetItem={}; candidates=[{}]",
                 kind, slot.relationshipID.value, attachment.slotID.value,
                 attachment.entitySlotName, preset.value, candidates);
    }
}

void LogDifference(spdlog::logger& log, const char* side, std::size_t index,
                   const ComponentDescriptor& descriptor)
{
    log.info("[Temporary] [RWC] {}Only={}; name={}; class={}; enabled={}; mesh={}; look={}", side,
             index, Name(descriptor.name), Name(descriptor.type), descriptor.enabled,
             descriptor.mesh ? descriptor.mesh->mesh.hash : 0,
             descriptor.mesh ? Name(descriptor.mesh->appearance) : "n/a");
}

std::string Report(spdlog::logger& log, const ResolvedLiveAppearance& live,
                   const CompositionInspection& inspection)
{
    const auto& identity = live.assembly.identity;
    const auto* context = identity.context == ItemOwnerContext::World ? "world" : "preview";
    log.info("[Temporary] [RWC] {} weapon={}; owner={}; record={}; seed={}; flags={}; template={}; "
             "components={}",
             context, identity.weapon.hash, identity.owner.hash, identity.item.tdbid.value,
             identity.item.rngSeed, identity.item.flags, live.assembly.entityTemplate.hash,
             live.assembly.components.size());
    LogRecords(log, live);
    const auto* slots =
        inspection.slots ? std::get_if<WeaponSlotConfiguration>(&*inspection.slots) : nullptr;
    if (slots) {
        LogSlots(log, "base", slots->baseSlots);
        LogSlots(log, "preset", slots->presetSlots);
    } else if (inspection.slots) {
        const auto& error = std::get<RecordReadFailure>(*inspection.slots);
        log.info("[Temporary] [RWC] slotReadError={}; record={}; getter={}",
                 static_cast<unsigned>(error.error), error.recordID.value, Name(error.getter));
    }

    std::size_t equal{}, failed{};
    for (const auto& row : inspection.groups) {
        const auto& group = live.groups[row.group];
        std::string logical;
        for (const auto index : group.logicalCandidates) {
            logical += fmt::format(" {}", index);
        }

        const auto label = fmt::format(
            "[Temporary] [RWC] group={}; provider={}; definition={}; logical=[{}]; live={}",
            row.group, group.provider.hash, Name(group.definition), logical,
            group.componentIndices.size());
        const auto* package = std::get_if<AppearancePackage>(&row.read);
        if (!package) {
            ++failed;
            if (const auto* error = std::get_if<AppearancePackageError>(&row.read)) {
                log.info("{}; packageError={}", label, static_cast<unsigned>(*error));
            } else {
                log.info("{}; resourceError={}", label,
                         static_cast<unsigned>(std::get<ResourceReadError>(row.read)));
            }
            continue;
        }

        if (row.packageOnly.empty() && row.liveOnly.empty()) {
            ++equal;
        }

        log.info("{}; partType={}; proxy={}; package={}; matched={}; packageOnly={}; liveOnly={}",
                 label, Name(package->partType), package->proxyMesh.hash,
                 package->components.size(), package->components.size() - row.packageOnly.size(),
                 row.packageOnly.size(), row.liveOnly.size());

        for (const auto index : row.packageOnly) {
            LogDifference(log, "package", index, package->components[index]);
        }

        for (const auto index : row.liveOnly) {
            LogDifference(log, "live", index, live.assembly.components[index].descriptor);
        }
    }

    const auto total = inspection.groups.size();
    auto summary = fmt::format("[RWC] {} weapon={} slots={} groups={} equal={} different={} "
                               "failed={} skippedGroups={} [EAC] watch={}. No write.",
                               context, identity.weapon.hash, slots ? "read" : "unavailable", total,
                               equal, total - equal - failed, failed, live.groups.size() - total,
                               live.assembly.entityTemplate.hash);
    log.info("[Temporary] {}", summary);
    return summary;
}

// [Temporary] Compare full identities in the log. The preview and player flags can differ.
std::string ItemFields(const RED4ext::ItemID& item)
{
    return fmt::format("record={} seed={} counter={} structure={} flags={}", item.tdbid.value,
                       item.rngSeed, item.uniqueCounter, item.structure, item.flags);
}

std::string LogParts(spdlog::logger& log, const std::string& tag, const OwnedItemIdentity& root,
                     const LifecycleToken& token)
{
    const auto read = ReadInstalledComposition(root, token);

    if (const auto* failure = std::get_if<InstalledCompositionFailure>(&read)) {
        log.info("{} owner={} {} partsError={} getter={}", tag, root.owner.hash,
                 ItemFields(root.item), static_cast<unsigned>(failure->error),
                 Name(failure->method));
        return "unavailable";
    }

    const auto& parts = std::get<InstalledComposition>(read).parts;
    log.info("{} owner={} {} parts={}", tag, root.owner.hash, ItemFields(root.item), parts.size());

    for (const auto& part : parts) {
        log.info("{} slot={} {}", tag, part.slot.value, ItemFields(part.item));
    }

    return std::to_string(parts.size());
}

} // namespace

std::string ResolutionCoordinator::InspectAttachments(RED4ext::CName stage,
                                                      const IronFixer::LifecycleToken& token)
{
    using namespace IronFixer;
    constexpr auto context = ItemOwnerContext::InventoryPreview;
    const auto tag = fmt::format("[ACO] stage={}", Name(stage));
    const auto report = [&](const std::string& text) {
        auto summary = fmt::format("{} {}. No write.", tag, text);
        logger->info("[Temporary] {}", summary);
        return summary;
    };

    // Never use the last resolution as the expected assembly. A stale preview is the subject.
    const auto read = ReadLiveAssembly(context, token);

    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
        return report(fmt::format("preview unavailable error={} getter={}",
                                  static_cast<unsigned>(failure->error), Name(failure->method)));
    }

    const auto& assembly = std::get<LiveAssemblySnapshot>(read);
    const auto& id = assembly.identity;
    const auto label = fmt::format("[Temporary] {} weapon={}", tag, id.weapon.hash);
    const auto cached = Live(TargetContext::Preview);
    logger->info("{} begin template={} appearance={} components={} cachedWeapon={}", label,
                 assembly.entityTemplate.hash, Name(assembly.entityAppearance),
                 assembly.components.size(),
                 cached ? cached->observed.assembly.identity.weapon.hash : 0);

    const auto previewParts =
        LogParts(*logger, label + " preview", {context, id.owner, id.item}, token);
    std::string playerParts = "unmatched";
    unsigned candidates = 0;

    // Equipment remains queryable even when the player has no drawn world weapon.
    for (int slot = 0; slot < 3 && !token.stop_requested(); ++slot) {
        const auto equipment = ReadEquippedWeapon(slot, token);

        if (const auto* failure = std::get_if<InstalledCompositionFailure>(&equipment)) {
            logger->info("{} equipment={} error={} getter={}", label, slot,
                         static_cast<unsigned>(failure->error), Name(failure->method));
            continue;
        }

        const auto& item = std::get<EquippedWeaponSlot>(equipment).item;
        logger->info("{} equipment={} {}", label, slot, item ? ItemFields(item->item) : "empty");

        if (item && item->item.tdbid == id.item.tdbid && item->item.rngSeed == id.item.rngSeed) {
            ++candidates;
            playerParts =
                LogParts(*logger, fmt::format("{} player equipment={}", label, slot), *item, token);
        }
    }

    if (candidates > 1) {
        playerParts = "ambiguous";
    }

    const auto summary = fmt::format("weapon={} previewParts={} playerParts={}", id.weapon.hash,
                                     previewParts, playerParts);
    const auto meshes =
        InspectLiveMeshResources(context, MeshInspection::PlainMeshes, token, &assembly);
    const auto visual =
        InspectLiveMeshResources(context, MeshInspection::AppearanceProxies, token, &assembly);

    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&meshes)) {
        return report(fmt::format("{} mesh read failed={} retry in place", summary,
                                  static_cast<unsigned>(failure->error)));
    }

    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&visual)) {
        return report(fmt::format("{} controller read failed={} retry in place", summary,
                                  static_cast<unsigned>(failure->error)));
    }

    const auto& plain = std::get<LiveMeshResourceInspection>(meshes);
    const auto& proxies = std::get<LiveMeshResourceInspection>(visual);

    for (const auto& mesh : plain.meshes) {
        const auto& component = assembly.components[mesh.occurrence];
        const auto& desc = component.descriptor;
        const auto* parent =
            desc.placement && desc.placement->parent ? &*desc.placement->parent : nullptr;
        logger->info(
            "{} occurrence={} id={} name={} type={} enabled={} provider={} source={} parent={} "
            "bindingEnabled={} slot={} mask={} mesh={} loaded={} read={} declared={} effective={} "
            "inCatalogue={}",
            label, mesh.occurrence, component.id.unk00, Name(mesh.name), Name(mesh.type),
            mesh.enabled, desc.appearancePath.hash, Name(desc.appearanceName),
            parent ? Name(parent->name) : "n/a", parent && parent->enabled,
            parent && parent->slot ? Name(*parent->slot) : "n/a",
            desc.mesh ? desc.mesh->chunkMask : 0, mesh.declaredResource.hash,
            mesh.observedResource.hash, static_cast<unsigned>(mesh.status),
            Name(mesh.declaredAppearance),
            mesh.typedAppearance ? Name(*mesh.typedAppearance) : "n/a",
            mesh.typedAppearanceInCatalogue ? static_cast<int>(*mesh.typedAppearanceInCatalogue)
                                            : -1);
    }

    for (const auto& proxy : proxies.meshes) {
        logger->info("{} proxy={} loaded={} read={}", label, proxy.occurrence,
                     proxy.observedResource.hash, static_cast<unsigned>(proxy.status));
    }

    for (const auto& controller : proxies.controllers) {
        const auto& component = controller.component;
        logger->info(
            "{} controller={} enabled={} provider={} source={} meshProxy={} loaded={} rows={}",
            label, component.ordinal, component.descriptor.enabled,
            component.descriptor.appearancePath.hash, Name(component.descriptor.appearanceName),
            controller.meshProxy.hash, controller.proxyLoaded, controller.dependencies.size());

        for (const auto& row : controller.dependencies) {
            const auto matches = controller.Compare(row, assembly, proxies.meshes);
            std::string indices;

            for (const auto index : matches.exact) {
                indices += fmt::format(" {}", index);
            }

            logger->info("{} controller={} dependency={} mesh={} appearance={} exact=[{}]", label,
                         component.ordinal, Name(row.component), row.mesh.hash,
                         Name(row.appearance), indices);
        }
    }

    return report(fmt::format("{} meshes={} controllers={}", summary, plain.meshes.size(),
                              proxies.controllers.size()));
}

namespace {

// [Temporary, VerifiedEngineContext] Names are formatted only after native delivery.
std::string
ReportGeometry(spdlog::logger& log, std::uint64_t id,
               const ResolvedAppearanceReconciliation& resolved,
               const CorrespondencePlanInspection& plan,
               const std::vector<std::pair<DuplicateMeshPair, PreviewPeerOutcome>>& peers)
{
    if (!resolved.observation || !resolved.inspection || plan.groups.size() != 2 ||
        plan.projectionStatus != ProjectionStatus::EvidenceOnly) {
        return "[PGP] Projection unavailable. No write.";
    }

    const auto& inspection = *resolved.inspection;
    const auto& assembly = resolved.observation->assembly;
    std::size_t agreed{}, unchanged{}, different{}, unsupported{}, missing{};
    const auto outcome = [&](PreviewPeerOutcome value) {
        switch (value) {
        case PreviewPeerOutcome::Agreed:
            ++agreed;
            return "agreed";
        case PreviewPeerOutcome::Unchanged:
            ++unchanged;
            return "unchanged";
        case PreviewPeerOutcome::Different:
            ++different;
            return "different";
        case PreviewPeerOutcome::Unsupported:
            ++unsupported;
            return "unsupported";
        case PreviewPeerOutcome::Missing:
            ++missing;
            return "missing";
        }

        return "unknown";
    };

    for (const auto& [peer, comparison] : peers) {
        const auto& part = assembly.components[peer.part].descriptor;
        const auto& weapon = assembly.components[peer.weapon].descriptor;
        log.info(
            "[Temporary] [PGP] request={} part={} weapon={} name={} outcome={} samePlacement={} "
            "sameSkinning={} sameMask={}",
            id, peer.part, peer.weapon, Name(part.name), outcome(comparison),
            part.placement == weapon.placement, part.skinning == weapon.skinning,
            part.mesh && weapon.mesh && part.mesh->chunkMask == weapon.mesh->chunkMask);
    }

    std::array<std::size_t, 2> resources{};
    std::array<std::size_t, 2> steps{};

    for (std::size_t side = 0; side < plan.groups.size(); ++side) {
        const auto& group = plan.groups[side];
        const auto& target = resolved.targets[side];
        const auto& combined = inspection.combined[side];
        const char* role = side ? "weapon" : "barrel";
        log.info("[Temporary] [PGP] request={} side={} provider={} from={} to={} pairs={} "
                 "unmatched={}/{} ambiguous={}/{} conflicts={}/{} refinement={}",
                 id, role, target.current.provider.hash, Name(target.current.definition),
                 Name(target.desired.definition), group.pairs.size(), group.unmatchedCurrent.size(),
                 group.unmatchedDesired.size(), group.ambiguousCurrent.size(),
                 group.ambiguousDesired.size(), combined.competingProposals.size(),
                 combined.inconsistentLinks.size(), static_cast<unsigned>(combined.status));

        if (!target.components) {
            continue;
        }

        for (const auto& pair : group.pairs) {
            const auto& before = assembly.components.at(pair.current).descriptor;
            const auto& after = target.components->at(pair.desired);
            const auto changes =
                std::ranges::count(plan.changes, pair.current, &ComponentChange::occurrence);
            const bool resource = std::ranges::any_of(plan.changes, [&](const auto& change) {
                return change.occurrence == pair.current &&
                       std::holds_alternative<RED4ext::ResourcePath>(change.desired);
            });
            steps[side] += changes;
            resources[side] += resource ? 1 : 0;

            if (pair.status == CorrespondencePlanStatus::Unchanged) {
                continue;
            }

            log.info("[Temporary] [PGP] request={} side={} current={} desired={} name={} to={} "
                     "mesh={}/{} look={}/{} cross={} residual={} retainBinding={} rigid={} "
                     "status={} steps={} resource={}",
                     id, role, pair.current, pair.desired, Name(before.name), Name(after.name),
                     before.mesh ? before.mesh->mesh.hash : 0,
                     after.mesh ? after.mesh->mesh.hash : 0,
                     before.mesh ? Name(before.mesh->appearance) : "n/a",
                     after.mesh ? Name(after.mesh->appearance) : "n/a", pair.crossName,
                     pair.residual, pair.retainedDifferentBindings, pair.rigidResource,
                     static_cast<unsigned>(pair.status), changes, resource);
        }

        for (auto index : group.unmatchedCurrent) {
            log.info("[Temporary] [PGP] request={} side={} unmatchedCurrent={} name={}", id, role,
                     index, Name(assembly.components.at(index).descriptor.name));
        }

        for (auto index : group.unmatchedDesired) {
            log.info("[Temporary] [PGP] request={} side={} unmatchedDesired={} name={}", id, role,
                     index, Name(target.components->at(index).name));
        }
    }

    auto summary =
        fmt::format("[PGP] request={} preview={} pairs={} agreed={} unchanged={} "
                    "different={} unsupported={} missing={} barrel/weapon steps={}/{} "
                    "resources={}/{} paths={}/{} limited={} readError={}. No write.",
                    id, assembly.identity.weapon.hash, peers.size(), agreed, unchanged, different,
                    unsupported, missing, steps[0], steps[1], resources[0], resources[1],
                    inspection.resources.size(), inspection.distinctPaths,
                    inspection.resourceLimitExceeded, inspection.requestError.has_value());
    log.info("[Temporary] {}", summary);
    return summary;
}

} // namespace

void ResolutionCoordinator::InspectPreviewGeometry(
    RED4ext::CName definition, const LifecycleCoordinator& lifecycle, ExecutionHost& host,
    const std::shared_ptr<AppearanceQueryReply>& reply)
{
    using namespace IronFixer;
    constexpr auto slot = TargetContext::Preview;
    const auto demand = lifecycle.PreviewDemandToken();
    const auto target = lifecycle.Target(slot);
    const auto current = Live(slot);

    if (definition.IsNone() || !lifecycle.SessionReady() || !lifecycle.PreviewOpen() || !demand ||
        !target || !current || automaticMeshTrial || meshTrial.Outstanding() || intent ||
        !intentBatches.empty() || material->active || reply->Token().stop_requested()) {
        reply->Publish("[PGP] Requires a settled inventory preview, target definition and no "
                       "active trial or intent. No write.");
        return;
    }

    const auto& observed = current->observed;
    const auto read = InspectDuplicateMeshes(observed, *demand);
    const auto* pairs = std::get_if<std::vector<DuplicateMeshPair>>(&read);

    if (!pairs || !observed.composition) {
        reply->Publish("[PGP] Live preview check failed. Retry once settled. No write.");
        return;
    }

    // Only the independently identified installed barrel and its controller-backed peers.
    const auto& parts = observed.composition->parts;
    const auto barrel = RED4ext::TweakDBID("AttachmentSlots.Barrel");
    std::vector<DuplicateMeshPair> peers;
    std::vector<AppearanceGroupTarget> targets;

    for (const auto& pair : *pairs) {
        const auto group = std::ranges::find_if(observed.groups, [&](const auto& value) {
            return std::ranges::find(value.componentIndices, pair.part) !=
                   value.componentIndices.end();
        });

        if (group == observed.groups.end() || group->logicalCandidates.size() != 1) {
            continue;
        }

        const auto partIndex = observed.logical.at(group->logicalCandidates.front()).partIndex;

        if (!partIndex || parts.at(*partIndex).slot != barrel) {
            continue;
        }

        const auto& part = observed.assembly.components[pair.part].descriptor;
        const auto& root = observed.assembly.components[pair.weapon].descriptor;
        const AppearanceDefinitionKey installed{part.appearancePath, part.appearanceName};
        const AppearanceDefinitionKey weapon{root.appearancePath, root.appearanceName};

        if (targets.empty()) {
            targets.push_back({installed, {installed.provider, definition}, {}, true});
            targets.push_back({weapon, {weapon.provider, definition}, {}, true});
        } else if (targets[0].current != installed || targets[1].current != weapon) {
            reply->Publish("[PGP] Multiple barrel or weapon groups. No write.");
            return;
        }

        peers.push_back(pair);
    }

    if (peers.empty()) {
        reply->Publish("[PGP] No matched barrel and weapon pairs. No write.");
        return;
    }

    auto& request = selections[static_cast<std::size_t>(slot)].emplace(
        *target, *demand, RequestStamp{++nextRequestId, lifecycle.Epoch()});
    request.reply = reply;
    const auto id = request.stamp.id;
    logger->info("[Temporary] [PGP] request={} preview={} definition={} peers={}", id,
                 observed.assembly.identity.weapon.hash, Name(definition), peers.size());
    const std::shared_ptr<const ResolvedLiveAppearance> snapshot(current, &observed);
    request.operation = host.Submit(
        reconciliationPipeline, AppearanceReconciliationRecipe{snapshot, std::move(targets), true},
        {},
        [post = native, sink = logger, reply, id, peers = std::move(peers),
         relevance = request.relevance.get_token()](
            AppearanceReconciliationPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || reply->Token().stop_requested()) {
                    return;
                }

                auto* result = std::get_if<ResolvedAppearanceReconciliation>(&outcome);

                if (const auto* failure =
                        std::get_if<AppearanceReconciliationPipeline::Failed>(&outcome)) {
                    reply->Publish(
                        fmt::format("[PGP] request={} resolution failed at stage={}. No write.", id,
                                    failure->stageIndex));
                    return;
                }

                if (!result || !result->inspection) {
                    reply->Publish("[PGP] Could not resolve both definitions and resource "
                                   "evidence. No write.");
                    return;
                }

                const auto& evidence = *result->inspection;
                auto plan = InspectCorrespondencePlan(*result, evidence,
                                                      CorrespondencePlanningMode::PreviewEvidence,
                                                      InspectResidualCorrespondence(evidence));

                std::vector<std::pair<DuplicateMeshPair, PreviewPeerOutcome>> comparisons;

                for (const auto& peer : peers) {
                    comparisons.emplace_back(peer, ComparePreviewPeer(*result, plan, peer));
                }

                if (!post([sink, reply, id, relevance, peers = std::move(comparisons),
                           result = std::move(*result),
                           plan = std::move(plan)](NativeAccess access) noexcept {
                        try {
                            if (access != NativeAccess::Available || relevance.stop_requested() ||
                                reply->Token().stop_requested()) {
                                reply->Cancel();
                                return;
                            }

                            reply->Publish(ReportGeometry(*sink, id, result, plan, peers));
                        } catch (...) {
                            reply->Cancel();
                        }
                    })) {
                    reply->Publish("[PGP] Report delivery rejected. No write.");
                }
            } catch (...) {
                reply->Cancel();
            }
        });
    request.Link();

    if (!request.operation) {
        reply->Publish("[PGP] Request rejected. No write.");
    }
}

void ResolutionCoordinator::InspectComposition(const LifecycleCoordinator& lifecycle,
                                               ExecutionHost& host,
                                               const std::shared_ptr<AppearanceQueryReply>& reply)
{
    using namespace IronFixer;
    const auto slot = lifecycle.PreviewOpen() ? TargetContext::Preview : TargetContext::World;
    const auto session = lifecycle.SessionToken();
    const auto demand = lifecycle.PreviewOpen() ? lifecycle.PreviewDemandToken() : session;
    const auto target = lifecycle.Target(slot);
    const auto current = Live(slot);
    if (!lifecycle.SessionReady() || !session || !demand || !target || !current ||
        automaticMeshTrial || meshTrial.Outstanding() || intent || !intentBatches.empty() ||
        material->active || reply->Token().stop_requested()) {
        reply->Publish("[RWC] Wait for live resolution without a trial or intent. No write.");
        return;
    }

    const std::shared_ptr<const ResolvedLiveAppearance> live(current, &current->observed);
    const auto& assembly = live->assembly;
    const auto check = InspectLiveMeshResources(
        assembly.identity.context, MeshInspection::AppearanceProxies, *demand, &assembly);
    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&check)) {
        reply->Publish(
            fmt::format("[RWC] Assembly check failed ({}). Re-equip and retry. No write.",
                        static_cast<unsigned>(failure->error)));
        return;
    }

    auto& request = compositionRequest.emplace(*target, *demand,
                                               RequestStamp{++nextRequestId, lifecycle.Epoch()});
    request.reply = reply;
    request.operation =
        host.Submit(compositionPipeline, live, {},
                    [post = native, sink = logger, live,
                     reply](CompositionInspectionPipeline::Outcome outcome) noexcept {
                        try {
                            if (reply->Token().stop_requested()) {
                                return;
                            }

                            auto* result = std::get_if<CompositionInspection>(&outcome);
                            if (!result) {
                                reply->Publish("[RWC] Inspection interrupted. No write.");
                                return;
                            }

                            if (!post([sink, live, reply, inspection = std::move(*result)](
                                          NativeAccess access) noexcept {
                                    try {
                                        if (access != NativeAccess::Available ||
                                            reply->Token().stop_requested()) {
                                            reply->Cancel();
                                            return;
                                        }

                                        reply->Publish(Report(*sink, *live, inspection));
                                    } catch (...) {
                                        reply->Cancel();
                                    }
                                })) {
                                reply->Publish("[RWC] Report delivery rejected. No write.");
                            }
                        } catch (...) {
                            reply->Cancel();
                        }
                    });
    request.Link();

    if (!request.operation) {
        reply->Publish("[RWC] Request rejected. No write.");
    } else if (!reply->Token().stop_requested()) {
        EngineNotificationBridge::WatchTemplate(assembly.entityTemplate.hash, *session, logger);
    }
}

} // namespace SkinShaker
