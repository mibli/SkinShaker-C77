#include "EngineNotificationBridge.hpp"
#include "ResolutionCoordinator.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>

namespace SkinShaker {
namespace {

using namespace IronFixer;

std::string ItemText(const RED4ext::ItemID& item)
{
    return fmt::format("{}/{}/{}/{}/{}", item.tdbid.value, item.rngSeed, item.uniqueCounter,
                       item.structure, item.flags);
}

std::string NameText(RED4ext::CName name)
{
    const auto* text = name.ToString();
    return fmt::format("{}({})", text ? text : "?", name.hash);
}

const char* StatusText(CosmeticStatus status)
{
    switch (status) {
    case CosmeticStatus::MissingWeapon:
        return "no populated weapon";
    case CosmeticStatus::MissingSlot:
        return "missing or ambiguous right slot";
    case CosmeticStatus::MissingData:
        return "item or transaction appearance unavailable";
    case CosmeticStatus::MissingParts:
        return "installed parts unavailable";
    case CosmeticStatus::ChangedTarget:
        return "target changed";
    case CosmeticStatus::ChangedSource:
        return "source changed";
    case CosmeticStatus::SignatureMismatch:
        return "transaction signature unavailable";
    case CosmeticStatus::Cancelled:
        return "cancelled";
    case CosmeticStatus::InvocationFailed:
        return "invocation failed";
    case CosmeticStatus::Dispatched:
        return "dispatched";
    }

    return "unknown";
}

void LogSnapshot(spdlog::logger& log, const WorldCosmetic& snapshot)
{
    const auto& assembly = snapshot.assembly;
    const auto& id = assembly.identity;
    log.info("[Temporary] [W2d] owner={} weapon={} target={} cosmetic={} template={} "
             "entityAppearance={} transaction={} parts={} components={}",
             id.owner.hash, id.weapon.hash, ItemText(id.item), ItemText(snapshot.cosmetic),
             assembly.entityTemplate.hash, NameText(assembly.entityAppearance),
             NameText(snapshot.transaction), snapshot.composition.parts.size(),
             assembly.components.size());

    for (const auto& part : snapshot.composition.parts) {
        log.info("[Temporary] [W2d] slot={} installed={}", part.slot.value, ItemText(part.item));
    }

    for (const auto& entry : assembly.components) {
        const auto& d = entry.descriptor;
        log.info("[Temporary] [W2d] ordinal={} id={} name={} class={} enabled={} provider={} "
                 "definition={} mesh={} finish={} mask={}",
                 entry.ordinal, entry.id.unk00, NameText(d.name), NameText(d.type), d.enabled,
                 d.appearancePath.hash, NameText(d.appearanceName), d.mesh ? d.mesh->mesh.hash : 0,
                 d.mesh ? NameText(d.mesh->appearance) : "n/a", d.mesh ? d.mesh->chunkMask : 0);
    }
}

} // namespace

// [Temporary] AXL11c. Capture both right-hand slots on the same update, even after inventory close.
std::string ResolutionCoordinator::ProbePreviewComposition(RED4ext::CName step,
                                                          const LifecycleCoordinator& lifecycle,
                                                          const std::stop_token& command)
{
    using namespace IronFixer;
    using Sample = EngineNotificationBridge::Sample;
    using RED4ext::CName;
    const auto session = lifecycle.SessionToken();

    if (step == CName("stop")) {
        if (session && compositionSession == *session) {
            const auto code = EngineNotificationBridge::ReadSample(Sample::ArchiveRequest, 0);
            logger->info("[Temporary] [AXL11c] release code={}", code);
        }

        fittedPreview = {};
        EngineNotificationBridge::WatchTemplate(0, {}, logger);
        compositionSession = {};
        return "Trace stopped. Exit without saving to discard any substitution.";
    }

    if (!session || !lifecycle.SessionReady() || command.stop_requested()) {
        return "Wait for a ready session.";
    }

    if (step == CName("start")) {
        if (dispatchedSession == *session || compositionSession == *session) {
            return "Already started. Read or stop.";
        }

        if (lifecycle.PreviewOpen()) {
            return "Start in the world with the fitted Default Nue drawn.";
        }

        auto result = ReadMountedCosmetic(ItemOwnerContext::World, *session);
        const auto* current = std::get_if<WorldCosmetic>(&result);

        if (!current || current->assembly.identity.item.tdbid != RED4ext::TweakDBID("Items.Preset_Nue_Default") ||
            current->assembly.entityTemplate.IsEmpty() || current->cosmetic.tdbid.IsValid()) {
            return "Need the stock Default Nue drawn on a clean save.";
        }

        EngineNotificationBridge::WatchTemplate(current->assembly.entityTemplate.hash, *session,
                                                logger, &authoredPipeline, {},
                                                EngineNotificationBridge::TraceMode::Lifecycle);
        compositionSession = *session;
        compositionSample = 0;
        previewTemplate = current->assembly.entityTemplate.hash;
        finishPass = 0;
        restoration = PreviewRestoration::Ready;
        packagePending = false;
    } else if (compositionSession != *session) {
        return "Use start in the world, read in either context, or stop.";
    }

    const auto mark = EngineNotificationBridge::MarkWeaponSelection(*session);

    if (!mark) {
        return "Trace inactive. Start again in the world.";
    }

    if (step != CName("start") && step != CName("read")) {
        const bool load = step == CName("load");
        const bool check = step == CName("check");
        const bool apply = step == CName("apply");
        const bool rail = step == CName("rail");
        const bool reset = step == CName("reset");
        const bool equip = step == CName("equip");
        const auto inventory = lifecycle.PreviewDemandToken();

        if (!load && !check && !apply && !rail && !reset && !equip) {
            return "Use start, read, load, check, apply, rail, reset, equip or stop.";
        }

        if (!inventory || inventory->stop_requested() ||
            ((finishPass || !load) && fittedPreview != *inventory) || duplicateMesh ||
            automaticMeshTrial || command.stop_requested() || session->stop_requested()) {
            return "Need the same open inventory and no other trial. No dispatch.";
        }

        if (equip && restoration != PreviewRestoration::SelfObserved) {
            return "Need a post-reset read with the physical preview ID in the appearance slot. No equip.";
        }

        if (!equip && restoration != PreviewRestoration::Ready) {
            return "Reset already attempted. Read, equip once if still fitted, or stop.";
        }

        if (reset || equip) {
            if (finishPass != 1 || packagePending) {
                return "Use after the first Neon2 apply, before loading another finish. No write.";
            }

            // Consume each attempt before invoking the engine. A void return only confirms dispatch.
            restoration = PreviewRestoration::Finished;
            const auto code = EngineNotificationBridge::ReadSample(Sample::ArchiveRequest, reset ? 7 : 9);
            const auto after = EngineNotificationBridge::MarkWeaponSelection(*session);
            logger->info("[Temporary] [AXL11c] operation={} before={} after={} code={}",
                         NameText(step), mark, after, code);

            if (code != 1 && !(equip && code == 0)) {
                return fmt::format("Restoration probe failed, code={}. Read and stop.", code);
            }

            if (reset) {
                restoration = PreviewRestoration::AwaitingRead;
                return "ResetItemAppearance returned. Read before equip.";
            }

            return fmt::format("EquipActiveItemInSlot returned {}. Let the model settle and read.", code == 1);
        }

        if (rail) {
            if (!finishPass || railAttempted || packagePending) {
                return "One rail replay after each apply, before loading again. No replay.";
            }

            railAttempted = true;
            const auto code = EngineNotificationBridge::ReadSample(Sample::ArchiveRequest, 4);

            if (code != 1) {
                return fmt::format("Scope replay failed, code={}. Stop here.", code);
            }

            return "ScopeData call returned. Check the rail, then read.";
        }

        if (finishPass >= 3) {
            return "Three requests dispatched. Read or stop.";
        }

        if (load == packagePending) {
            return packagePending ? "Package already requested. Check before applying."
                                  : "Load the next package first.";
        }

        if (load && finishPass) {
            // Each extraction gets a fresh generation and a single detached attachment batch.
            EngineNotificationBridge::WatchTemplate(previewTemplate, *session, logger, &authoredPipeline,
                                                    {}, EngineNotificationBridge::TraceMode::Lifecycle);
        }

        const auto* finish = finishPass == 1 ? "Default" : "Neon2";
        const auto loadMode = finishPass == 0 ? 1 : finishPass == 1 ? 5 : 6;
        const auto code = EngineNotificationBridge::ReadSample(Sample::ArchiveRequest,
                                                               load ? loadMode : check ? 2 : 3);

        if (code == 0 && check) {
            return "Waiting for packages. Repeat check.";
        }

        if (code != 1) {
            return fmt::format("Preflight failed, code={}. Stop here.", code);
        }

        if (load) {
            fittedPreview = *inventory;
            packagePending = true;
            return fmt::format("Pass {} requested {}. Run check.", finishPass + 1, finish);
        }

        if (apply) {
            dispatchedSession = *session;
            railAttempted = false;
            packagePending = false;
            ++finishPass;
            return fmt::format("Pass {} dispatched {}. Wait for the model, then read.", finishPass, finish);
        }

        return fmt::format("Both attachments verified for {}. Ready to apply once.", finish);
    }

    const auto sample = ++compositionSample;
    const auto world = EngineNotificationBridge::ReadSample(Sample::WorldComponents, sample);
    const auto preview = EngineNotificationBridge::ReadSample(Sample::PreviewComponents, sample);

    if (restoration == PreviewRestoration::SelfObserved) {
        restoration = PreviewRestoration::AwaitingRead;
    }

    if (preview > 0) {
        const auto slots = ReadAttachedSlots(ItemOwnerContext::InventoryPreview, *session);

        if (const auto* attached = std::get_if<AttachedSlots>(&slots)) {
            for (const auto& row : attached->rows) {
                if (row.slot == RED4ext::TweakDBID("AttachmentSlots.WeaponRight")) {
                    if (restoration == PreviewRestoration::AwaitingRead && lifecycle.PreviewOpen() &&
                        world > 0 && row.objectItem && ExactItemIDEqual(row.appearance, *row.objectItem)) {
                        restoration = PreviewRestoration::SelfObserved;
                    }

                    logger->info("[Temporary] [AXL11c] sample={} previewEntity={} physical={} "
                                 "active={} spawning={} appearance={}",
                                 sample, row.entity.hash, row.objectItem ? ItemText(*row.objectItem) : "none",
                                 ItemText(row.active), ItemText(row.spawning), ItemText(row.appearance));
                }
            }
        } else {
            logger->info("[Temporary] [AXL11c] sample={} preview slot unavailable", sample);
        }
    }

    return fmt::format("#{} mark={} open={} world={} preview={}. {}", sample, mark,
                       lifecycle.PreviewOpen(), world, preview,
                       world < 0 || preview < 0 ? "Read failed. Collect logs."
                       : lifecycle.PreviewOpen() && !preview ? "No preview Nue yet. Repeat read."
                       : restoration == PreviewRestoration::SelfObserved ? "Self observed. Use equip only if still fitted."
                                                                         : "No write.");
}

// [Temporary] W2k. Compare visible composition across fresh entities without relying on
// runtime component IDs or ordering. Recheck the retained world object separately.
std::string ResolutionCoordinator::ProbePreviewSlot(RED4ext::CName step,
                                                    const LifecycleCoordinator& lifecycle,
                                                    const std::stop_token& command)
{
    using Phase = CosmeticTrial::PreviewStep;
    using RED4ext::CName;
    auto& trial = *cosmeticTrial;
    const bool read = step == CName("read");
    const auto world = lifecycle.Target(TargetContext::World);
    const auto inventory = lifecycle.PreviewDemandToken();
    const auto preview = lifecycle.Target(TargetContext::Preview);

    if (trial.previewStep == Phase::Halted) {
        return "STOP. Previous operation failed. Reload without saving.";
    }

    if (!trial.baseline || !trial.previewDonor || !world || !inventory ||
        world->token != trial.target || trial.target.stop_requested() ||
        inventory->stop_requested() || duplicateMesh || automaticMeshTrial ||
        meshTrial.Outstanding() || intent || !intentBatches.empty() || material->active ||
        command.stop_requested()) {
        return "Need the original drawn target and open inventory. No write.";
    }

    if (trial.previewBaseline && trial.inventory != *inventory) {
        return "STOP. Inventory reopened. Reload without saving.";
    }

    // Removal invalidates the slot selection, but not the inventory demand.
    const bool detached = trial.previewStep == Phase::Removed || trial.previewStep == Phase::Vacant;
    const auto& original = *trial.baseline;
    const auto& donor = *trial.previewDonor;
    auto worldRead = ReadMountedCosmetic(ItemOwnerContext::World, trial.target);
    const auto* physical = std::get_if<WorldCosmetic>(&worldRead);
    const auto targetID = ReadPreviewID(original.composition.identity, trial.session);
    const auto donorID = ReadPreviewID(trial.donor.composition.identity, trial.session);
    const bool worldStable =
        physical && physical->assembly.identity == original.assembly.identity &&
        physical->composition.parts == original.composition.parts &&
        physical->transaction == original.transaction &&
        ExactItemIDEqual(physical->cosmetic, original.cosmetic) && physical->SameGeometry(original);
    const bool exact = targetID && donorID && ExactItemIDEqual(*donorID, donor.item) &&
                       !ExactItemIDEqual(*targetID, donor.item) &&
                       donor.owner != original.assembly.identity.owner &&
                       (!trial.previewBaseline ||
                        ExactItemIDEqual(*targetID, trial.previewBaseline->assembly.identity.item));

    std::optional<CName> appearance;
    const auto lookup = ReadTransactionAppearance(donor, trial.session, appearance);
    const auto* resolved = std::get_if<OwnedItemIdentity>(&lookup);
    const auto* failure = std::get_if<InstalledCompositionFailure>(&lookup);
    const bool absent = failure && failure->error == InstalledCompositionError::ItemUnavailable;
    const bool available = resolved && *resolved == donor;
    logger->info("[Temporary] [W2k] step={} phase={} worldStable={} exact={} owner={} target={} "
                 "donor={} donorLookup={}",
                 NameText(step), static_cast<unsigned>(trial.previewStep), worldStable, exact,
                 donor.owner.hash, targetID ? ItemText(*targetID) : "failed",
                 donorID ? ItemText(*donorID) : "failed",
                 available ? "exact"
                 : absent  ? "absent"
                           : "unknown");

    if (!worldStable || !exact || (!available && !absent)) {
        return "STOP. World or donor identity unverified. No write.";
    }

    // A donor lost during retirement would repeat W2j. Preserve the final observation even
    // if the game consumes the preview copy during the donor add.
    if (!available && trial.previewStep != Phase::Baseline &&
        trial.previewStep != Phase::Prepared && trial.previewStep != Phase::DonorSent) {
        trial.previewStep = Phase::Halted;
        return "STOP. Neon no longer resolves on the puppet. Reload without saving.";
    }

    using Attempt = CosmeticTrial::PreviewAttempt;
    const auto dispatch = [&](PreviewOperation operation, const WorldCosmetic& expected,
                              const OwnedItemIdentity& visual, Phase next) -> std::string {
        // Never retry a possibly dispatched operation.
        trial.previewStep = Phase::Halted;
        logger->info("[Temporary] [W2k] operation={} physical={} appearanceItem={} referenceEntity={}",
                     operation == PreviewOperation::Remove ? "remove"
                     : operation == PreviewOperation::Add  ? "add-default"
                                                           : "add-dont-cache",
                     ItemText(expected.composition.identity.item), ItemText(visual.item),
                     expected.assembly.identity.weapon.hash);

        if (trial.target.stop_requested() || trial.session.stop_requested()) {
            return "STOP. Target expired. No write.";
        }

        const auto status = ChangePreviewSlot(operation, expected, visual, *inventory, command);

        if (status != PreviewStatus::Accepted) {
            return status == PreviewStatus::Rejected
                       ? "STOP. Preflight rejected. Reload without saving."
                       : "STOP. Slot operation failed. Reload without saving.";
        }

        trial.previewStep = next;
        return operation == PreviewOperation::Remove ? "Removal accepted. Read the empty slot."
                                                     : "Add accepted. Let it settle, then read.";
    };

    if (detached) {
        const auto& baseline = *trial.previewBaseline;
        const auto vacancy = CheckPreviewVacancy(baseline.composition, *inventory);
        logger->info("[Temporary] [W2k] vacancy={} previewSelected={} attempt={}",
                     static_cast<unsigned>(vacancy), preview.has_value(),
                     static_cast<unsigned>(trial.attempt));

        if (vacancy == PreviewVacancy::ItemUnavailable || vacancy == PreviewVacancy::PartsChanged) {
            trial.previewStep = Phase::Halted;
            return vacancy == PreviewVacancy::ItemUnavailable
                       ? "STOP. Empty slot, retained target unavailable. Reload without saving."
                       : "STOP. Empty slot, parts changed. Reload without saving.";
        }

        if (preview || vacancy != PreviewVacancy::Empty) {
            trial.previewStep = Phase::Removed;
            return "Empty slot not confirmed. Read again after settling. No write.";
        }

        const bool apply = trial.attempt == Attempt::Donor;
        const char* action = apply ? "neon" : trial.uncached ? "self_nocache" : "self";

        if (read) {
            trial.previewStep = Phase::Vacant;
            return fmt::format("Empty verified. Military retained. Ready for {}.", action);
        }

        if (trial.previewStep != Phase::Vacant || step != CName(action)) {
            return fmt::format("Read the empty slot before {}. No write.", action);
        }

        return dispatch(trial.uncached ? PreviewOperation::AddUncached : PreviewOperation::Add,
                        baseline, apply ? donor : baseline.composition.identity,
                        apply ? Phase::DonorSent : Phase::SelfSent);
    }

    if (!preview || preview->token.stop_requested()) {
        return "Preview target pending. Read after settling. No write.";
    }

    const auto previewRead =
        ReadMountedCosmetic(ItemOwnerContext::InventoryPreview, preview->token);
    const auto* mounted = std::get_if<WorldCosmetic>(&previewRead);

    if (!mounted) {
        return "Incomplete mounted snapshot. Read again after settling. No write.";
    }

    const auto& id = mounted->assembly.identity;

    if (id.owner != donor.owner || id.owner.hash != preview->owner ||
        preview->item != ItemIdentifier{id.item.tdbid.value, id.item.rngSeed, id.item.uniqueCounter,
                                        id.item.structure, id.item.flags} ||
        !ExactItemIDEqual(*targetID, id.item) ||
        mounted->assembly.entityTemplate != original.assembly.entityTemplate) {
        return "STOP. Preview identity changed. No write.";
    }

    const bool self = ExactItemIDEqual(mounted->cosmetic, id.item);
    const bool targetFinish =
        mounted->HasFinish(trial.targetFinish) && !mounted->HasFinish(trial.donorFinish);

    if (!trial.previewBaseline) {
        if (!read || !self || !targetFinish) {
            return "Need a baseline read with the original preview finish and self slot. No write.";
        }

        trial.inventory = *inventory;
        trial.previewBaseline = *mounted;
        return "Baseline captured. Ready for prepare.";
    }

    const auto& baseline = *trial.previewBaseline;
    const bool parts =
        std::ranges::is_permutation(baseline.composition.parts, mounted->composition.parts);
    const bool geometry = std::ranges::is_permutation(
        baseline.assembly.components, mounted->assembly.components, std::ranges::equal_to{},
        &LiveComponentOccurrence::descriptor, &LiveComponentOccurrence::descriptor);
    const bool fresh = id.weapon != baseline.assembly.identity.weapon;
    const bool intact = self && targetFinish && parts && geometry;
    logger->info("[Temporary] [W2k] fresh={} parts={} geometry={} self={} targetFinish={} phase={}",
                 fresh, parts, geometry, self, targetFinish,
                 static_cast<unsigned>(trial.previewStep));

    if (step == CName("prepare") && trial.previewStep == Phase::Baseline) {
        if (fresh || !intact || preview->token.stop_requested() || trial.target.stop_requested() ||
            trial.session.stop_requested() || inventory->stop_requested() ||
            command.stop_requested()) {
            return "STOP. Baseline changed before prepare. No write.";
        }

        if (available) {
            trial.previewStep = Phase::Prepared;
            return "Neon already present. Read to verify. No write.";
        }

        trial.previewStep = Phase::Halted;
        const auto status =
            GivePreviewDonor(trial.donor.composition.identity, donor, *inventory, command);
        logger->info("[Temporary] [W2k] GivePreviewItemByItemData owner={} donor={} status={}",
                     donor.owner.hash, ItemText(donor.item), static_cast<unsigned>(status));

        if (status != PreviewStatus::Accepted) {
            return status == PreviewStatus::Rejected
                       ? "STOP. Donor preflight rejected. No write."
                       : "STOP. Donor copy failed. Reload without saving.";
        }

        trial.previewStep = Phase::Prepared;
        return "Neon copy accepted. Let it settle, then read.";
    }

    if (read) {
        if (trial.previewStep == Phase::Prepared) {
            if (fresh || !intact) {
                trial.previewStep = Phase::Halted;
                return "STOP. Preparation changed Military. Reload without saving.";
            }

            if (!available) {
                return "Neon lookup pending. Repeat read only.";
            }

            trial.previewStep = Phase::Verified;
            return "Neon verified. Military intact. Ready for remove.";
        }

        if (trial.previewStep == Phase::SelfSent && intact) {
            if (fresh) {
                trial.selfEntity = id.weapon;
                trial.previewStep = Phase::SelfVerified;
                return "Self verified. Ready for remove, then read and neon.";
            }

            trial.previewStep = Phase::Reused;
        }

        if (trial.previewStep == Phase::Reused) {
            return trial.uncached ? "Self reused with cache flag. Stop here."
                                  : "Self reused. Ready for remove, then read and self_nocache.";
        }

        if (trial.previewStep == Phase::DonorSent) {
            return fmt::format(
                "Donor observation. resident={} donorSlot={} fresh={} parts={} geometrySame={}",
                available, ExactItemIDEqual(mounted->cosmetic, donor.item),
                fresh && id.weapon != trial.selfEntity, parts, geometry);
        }

        return fmt::format("Observation only. fresh={} intact={}", fresh, intact);
    }

    const bool first = trial.previewStep == Phase::Verified && !fresh;
    const bool retry = trial.previewStep == Phase::Reused && !fresh && !trial.uncached;
    const bool apply = trial.previewStep == Phase::SelfVerified && id.weapon == trial.selfEntity;

    if (step != CName("remove") || (!first && !retry && !apply) || !intact ||
        preview->token.stop_requested()) {
        return "Step or baseline mismatch. No write.";
    }

    trial.attempt = apply ? Attempt::Donor : retry ? Attempt::UncachedSelf : Attempt::Self;
    trial.uncached = trial.uncached || retry;
    return dispatch(PreviewOperation::Remove, *mounted, mounted->composition.identity,
                    Phase::Removed);
}

// [Temporary] W2d. Each write requires a separate command and a fresh observation.
std::string ResolutionCoordinator::ProbeWorldCosmetic(MeshProbeInput input,
                                                      const LifecycleCoordinator& lifecycle,
                                                      const std::stop_token& command)
{
    using Stage = CosmeticTrial::Stage;
    using RED4ext::CName;
    const auto session = lifecycle.SessionToken();
    const auto target = lifecycle.Target(TargetContext::World);
    const bool capture = input.action == CName("w2k_neon");
    const bool substitution = input.action == CName("w2n");
    const bool donor =
        capture || input.action == CName("w2n_donor") || input.action == CName("w2d_donor");
    const bool baseline = input.action == CName("w2d_target");
    const auto step = input.component;
    logger->info("[Temporary] [W2d] action={} argument={}", NameText(input.action), NameText(step));

    const bool follow = input.action == CName("w2k");

    // [Temporary] W2n outlives the original slot binding. A natural switch is the trigger.
    if (cosmeticTrial && cosmeticTrial->stage == Stage::PreviewSelection &&
        !cosmeticTrial->session.stop_requested()) {
        auto& trial = *cosmeticTrial;

        if (substitution && step == CName("stop")) {
            EngineNotificationBridge::WatchTemplate(0, {}, logger);
            trial.stage = Stage::Closed;
            return "Stopped. Existing preview untouched. Reload without saving.";
        }

        if (!substitution || step != CName("read") || !session || *session != trial.session ||
            !lifecycle.SessionReady() || command.stop_requested()) {
            return "Use w2n read or stop during the original session.";
        }

        const auto selected = EngineNotificationBridge::PreviewSelected(*session);
        ++wardrobeRead;
        const bool preview = lifecycle.PreviewOpen();
        const auto world =
            InspectWardrobe(ItemOwnerContext::World, *session, false, !preview, &trial);
        const auto puppet =
            InspectWardrobe(ItemOwnerContext::InventoryPreview, *session, false, preview, &trial);
        const auto stats = EngineNotificationBridge::ReadSample(
            EngineNotificationBridge::Sample::WeaponStats, wardrobeRead);
        return fmt::format("#{} {} stats={} {} | {}", wardrobeRead,
                           !selected   ? "inactive"
                           : *selected ? "fired"
                                       : "waiting",
                           stats, world, puppet);
    }

    if (substitution && (step == CName("read") || step == CName("stop"))) {
        return "No active substitution.";
    }

    if (cosmeticTrial && cosmeticTrial->stage == Stage::Following &&
        !cosmeticTrial->session.stop_requested()) {
        if (follow && step == CName("stop")) {
            EngineNotificationBridge::WatchTemplate(0, {}, logger);
            cosmeticTrial->stage = Stage::Closed;
            return "Trace stopped. No restoration. Reload without saving.";
        }

        if (!follow) {
            return "Already following. Use w2k read or stop. No write.";
        }

        if (!session || *session != cosmeticTrial->session || !lifecycle.SessionReady() ||
            command.stop_requested()) {
            return "Session unavailable. No write.";
        }

        const auto result = ProbePreviewSlot(step, lifecycle, command);

        if (step != CName("read")) {
            return result;
        }

        ++wardrobeRead;
        const bool preview = lifecycle.PreviewOpen();
        const auto world =
            InspectWardrobe(ItemOwnerContext::World, *session, false, !preview, &*cosmeticTrial);
        const auto puppet = InspectWardrobe(ItemOwnerContext::InventoryPreview, *session, false,
                                            preview, &*cosmeticTrial);
        return fmt::format("#{} {} {} | {}. No write.", wardrobeRead, result, world, puppet);
    }

    if (follow && (step == CName("read") || step == CName("stop") || step == CName("remove") ||
                   step == CName("prepare") || step == CName("self_nocache") ||
                   step == CName("self") || step == CName("neon"))) {
        return "No active W2k observation. No write.";
    }

    if (!session || session->stop_requested() ||
        (capture ? !lifecycle.PreviewOpen() || !lifecycle.SessionReady()
                 : !worldMutationAllowed || lifecycle.PreviewOpen()) ||
        !target || target->token.stop_requested() || command.stop_requested() || duplicateMesh ||
        automaticMeshTrial || meshTrial.Outstanding() || intent || !intentBatches.empty() ||
        material->active) {
        return "Need a drawn world weapon and no other trial. No write.";
    }

    if (cosmeticTrial && cosmeticTrial->session != *session) {
        cosmeticTrial.reset();
    }

    if (donor && cosmeticTrial && cosmeticTrial->stage >= Stage::SelfSent) {
        return "Trial already used. Reload the disposable save. No write.";
    }

    const bool inspect = substitution && step == CName("inspect");

    if (donor) {
        cosmeticTrial.reset();
    } else if (!cosmeticTrial && !inspect) {
        return "Capture the donor first. No write.";
    }

    auto read = ReadMountedCosmetic(ItemOwnerContext::World, target->token);

    if (const auto* failure = std::get_if<CosmeticStatus>(&read)) {
        return fmt::format("Read failed ({}). No write.", StatusText(*failure));
    }

    auto& current = std::get<WorldCosmetic>(read);
    const auto& id = current.assembly.identity;
    const auto& item = id.item;
    LogSnapshot(*logger, current);

    if (id.owner.hash != target->owner ||
        target->item != ItemIdentifier{item.tdbid.value, item.rngSeed, item.uniqueCounter,
                                       item.structure, item.flags}) {
        return "Selection and mounted weapon disagree. No write.";
    }

    if (inspect) {
        std::string definitions;
        std::vector<std::pair<std::uint64_t, CName>> seen;

        for (const auto& entry : current.assembly.components) {
            const auto& part = entry.descriptor;

            const auto key = std::pair{part.appearancePath.hash, part.appearanceName};

            if (!part.mesh || part.appearancePath.IsEmpty() || part.appearanceName.IsNone() ||
                std::ranges::find(seen, key) != seen.end()) {
                continue;
            }

            seen.push_back(key);
            definitions += fmt::format(" {} provider={} mesh={}", NameText(part.appearanceName),
                                       key.first, NameText(part.name));
        }

        return "Mounted definitions:" + definitions;
    }

    const bool empty = !current.cosmetic.tdbid.IsValid();
    const bool self = ExactItemIDEqual(current.cosmetic, item);

    if (donor || baseline || follow || substitution) {
        if ((!empty && !self) || !current.HasFinish(step)) {
            return "Existing override or expected finish absent. No write.";
        }

        if (donor) {
            auto& trial = cosmeticTrial.emplace();
            trial.session = *session;
            trial.donorFinish = step;
            if (capture) {
                const auto preview =
                    ReadMountedCosmetic(ItemOwnerContext::InventoryPreview, *session);
                const auto* mounted = std::get_if<WorldCosmetic>(&preview);
                const auto converted = ReadPreviewID(current.composition.identity, *session);

                if (!mounted || !converted || !mounted->HasFinish(step) ||
                    mounted->assembly.identity.owner == id.owner ||
                    mounted->assembly.entityTemplate != current.assembly.entityTemplate ||
                    !ExactItemIDEqual(mounted->assembly.identity.item, *converted) ||
                    !ExactItemIDEqual(mounted->cosmetic, *converted)) {
                    cosmeticTrial.reset();
                    return "Need matching drawn and preview donor. No write.";
                }

                trial.previewDonor = mounted->composition.identity;
                logger->info("[Temporary] [W2k] observed donor={} converted={} owner={}",
                             ItemText(trial.previewDonor->item), ItemText(*converted),
                             trial.previewDonor->owner.hash);
            }

            trial.donor = std::move(current);

            if (input.action == CName("w2n_donor")) {
                // The session-start trace can exhaust its mark budget during setup.
                EngineNotificationBridge::WatchTemplate(
                    0, *session, logger, &authoredPipeline, {},
                    EngineNotificationBridge::TraceMode::Lifecycle);
                const auto stats = EngineNotificationBridge::ReadSample(
                    EngineNotificationBridge::Sample::WeaponStats, 0);

                if (stats <= 0) {
                    cosmeticTrial.reset();
                    return fmt::format("Donor stats unavailable ({}). Not captured.", stats);
                }

                return fmt::format("Donor captured. stats={} Draw the target.", stats);
            }

            return "Donor captured. Draw the target. No write.";
        }

        auto& trial = *cosmeticTrial;
        const auto& source = trial.donor.composition.identity;

        if ((follow && !trial.previewDonor) || trial.stage != Stage::Donor ||
            source.owner != id.owner) {
            return "Capture a fresh donor on this owner first. No write.";
        }

        if (ExactItemIDEqual(source.item, item)) {
            return "Still on the donor item. Draw a different weapon. No write.";
        }

        if (current.assembly.entityTemplate != trial.donor.assembly.entityTemplate) {
            return fmt::format("Template mismatch target={} donor={}. No write.",
                               current.assembly.entityTemplate.hash,
                               trial.donor.assembly.entityTemplate.hash);
        }

        // [Temporary] W2n selects an owned item for vanilla to copy. Its assembled parts
        // can supply the same body through different live appearance resources.
        const bool sharedProvider = current.SharesProvider(trial.donor, step, trial.donorFinish);

        if (!substitution && !sharedProvider) {
            return "Need distinct definitions with the same provider. Check inspect. No write.";
        }

        if (substitution) {
            if (step == trial.donorFinish) {
                return "Need distinct target and donor definitions. No write.";
            }

            // Validate both exact world identities now. No transaction calls during selection.
            const auto previewDonor = ReadPreviewID(source, *session);
            const auto previewTarget = ReadPreviewID(current.composition.identity, *session);

            if (!previewDonor || !previewTarget ||
                ExactItemIDEqual(*previewDonor, *previewTarget) || target->token.stop_requested() ||
                session->stop_requested() || command.stop_requested()) {
                return "Owned identities or preview conversion unverified. No substitution.";
            }

            logger->info(
                "[Temporary] [W2n] arm target={} donor={} previewTarget={} previewDonor={} "
                "sharedProvider={} targetDefinition={} donorDefinition={}",
                ItemText(item), ItemText(source.item), ItemText(*previewTarget),
                ItemText(*previewDonor), sharedProvider, NameText(step),
                NameText(trial.donorFinish));
        }

        trial.targetFinish = step;
        trial.target = target->token;
        trial.baseline = std::move(current);

        if (substitution) {
            const auto& original = *trial.baseline;
            EngineNotificationBridge::WatchTemplate(
                original.assembly.entityTemplate.hash, *session, logger, &authoredPipeline, {},
                EngineNotificationBridge::TraceMode::Lifecycle,
                EngineNotificationBridge::PreviewSelection{original.composition.identity.item,
                                                           source.item});
            trial.stage = Stage::PreviewSelection;
            wardrobeSample.reset();
            wardrobeRead = 0;
            return "Armed once. Switch to a third weapon, then back to the target.";
        }

        // [Temporary] W2k arms directly from the untouched target. No self or donor request.
        if (follow) {
            EngineNotificationBridge::WatchTemplate(trial.baseline->assembly.entityTemplate.hash,
                                                    *session, logger, &authoredPipeline, {},
                                                    EngineNotificationBridge::TraceMode::Lifecycle);
            trial.stage = Stage::Following;
            wardrobeSample.reset();
            wardrobeRead = 0;
            return "Armed. Open inventory and use w2k read. No write.";
        }

        trial.stage = Stage::Target;
        return "Baseline captured. Ready for self. No write.";
    }

    auto& trial = *cosmeticTrial;

    if (!trial.baseline || trial.target != target->token || trial.target.stop_requested()) {
        return "Missing or expired target. No write.";
    }

    const auto& original = *trial.baseline;
    const bool sameEntity = original.assembly.identity == id &&
                            original.assembly.entityTemplate == current.assembly.entityTemplate;
    const bool parts = original.composition.parts == current.composition.parts;
    const bool geometry = original.SameGeometry(current);
    const bool transaction = original.transaction == current.transaction;
    const bool slot = ExactItemIDEqual(original.cosmetic, current.cosmetic);
    const bool fromDonor = ExactItemIDEqual(trial.donor.assembly.identity.item, current.cosmetic);
    const auto report =
        fmt::format("slot={} originalSlot={} entity={} parts={} geometry={} transaction={}",
                    empty       ? "empty"
                    : self      ? "self"
                    : fromDonor ? "donor"
                                : "other",
                    slot, sameEntity, parts, geometry, transaction);
    logger->info("[Temporary] [W2d] {}", report);

    if (!sameEntity || !parts || (!empty && !self && !fromDonor) ||
        current.assembly.components.size() < original.assembly.components.size()) {
        trial.stage = Stage::Closed;
        return "STOP. Reload the disposable save. " + report;
    }

    if (step == CName("check")) {
        if (trial.stage == Stage::SelfSent) {
            if (!geometry || !transaction || fromDonor) {
                trial.stage = Stage::Closed;
                return "STOP. Self changed the baseline. Reload. " + report;
            }

            trial.checked = current;
            trial.stage = Stage::SelfChecked;
            return "Self control passed. " + report;
        }

        if (trial.stage == Stage::DonorSent) {
            trial.checked = current;
            trial.stage = Stage::DonorChecked;
            return "Donor sampled. " + report;
        }

        if (trial.stage == Stage::RestoreSent) {
            trial.stage = Stage::Closed;
            return (geometry && transaction && !fromDonor
                        ? "Original composition observed. "
                        : "STOP. Restoration unverified. Reload. ") +
                   report;
        }

        return "Observation only. " + report;
    }

    const bool control = step == CName("self") && trial.stage == Stage::Target;
    const bool apply = step == CName("apply") && trial.stage == Stage::SelfChecked;
    const bool restore = step == CName("restore") && trial.stage == Stage::DonorChecked;

    if (!control && !apply && !restore) {
        return "Unexpected step. No write.";
    }

    const auto& expected = control ? original : *trial.checked;
    const auto& source = apply ? trial.donor : original;
    logger->info("[Temporary] [W2d] request owner={} target={} appearanceItem={}", id.owner.hash,
                 ItemText(item), ItemText(source.composition.identity.item));

    // Consume the step before the engine call. Never retry a possibly dispatched request.
    trial.stage = Stage::Closed;
    const auto status = RequestWorldCosmetic(expected, source, trial.target, command);

    if (status != CosmeticStatus::Dispatched) {
        return fmt::format("STOP ({}). Reload the disposable save.", StatusText(status));
    }

    trial.stage = control ? Stage::SelfSent : apply ? Stage::DonorSent : Stage::RestoreSent;
    return "Dispatched. Let the weapon settle, then check.";
}

} // namespace SkinShaker
