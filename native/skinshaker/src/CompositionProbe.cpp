#include "EngineNotificationBridge.hpp"
#include "ResolutionCoordinator.hpp"

#include <spdlog/spdlog.h>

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

} // namespace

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
