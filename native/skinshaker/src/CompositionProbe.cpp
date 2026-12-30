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
