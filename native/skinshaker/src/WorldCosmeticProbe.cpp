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

// [Temporary] AXL7c uses only the owned values from the existing mounted snapshot.
std::string BindingText(const std::optional<BindingDescriptor>& binding)
{
    if (!binding) {
        return "absent";
    }

    auto text = fmt::format("{}/{} enabled={} slot={}", NameText(binding->type),
                            NameText(binding->name), binding->enabled,
                            binding->slot ? NameText(*binding->slot) : "n/a");

    for (const auto tag : binding->hardTags) {
        text += " hard=" + NameText(tag);
    }

    for (const auto tag : binding->softTags) {
        text += " soft=" + NameText(tag);
    }

    for (const auto tag : binding->excludedTags) {
        text += " excluded=" + NameText(tag);
    }

    return text;
}

std::string ReferenceText(const std::optional<AnimationReference>& reference)
{
    if (!reference) {
        return "n/a";
    }

    const auto* status = !reference->tokenPresent ? "no-token"
                         : reference->loaded       ? "loaded"
                         : reference->failed       ? "failed"
                                                   : "pending";
    return fmt::format("{}/{}", reference->path.hash, status);
}

void LogMount(spdlog::logger& log, const WorldCosmetic& snapshot, const char* stage)
{
    for (const auto& entry : snapshot.assembly.components) {
        const auto& descriptor = entry.descriptor;

        if (!descriptor.placement) {
            continue;
        }

        const auto& placement = *descriptor.placement;
        const auto& pos = placement.positionBits;
        const auto& rotation = placement.rotation;
        log.info("[Temporary] [AXL7c] stage={} id={} name={} localBits={},{},{} "
                 "rotation={},{},{},{} parent={} skin={}",
                 stage, entry.id.unk00, NameText(descriptor.name), pos[0], pos[1], pos[2],
                 rotation[0], rotation[1], rotation[2], rotation[3],
                 BindingText(placement.parent), BindingText(descriptor.skinning));
    }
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

// [Temporary] AXL7c. One fitted Nue substitution per loaded session.
std::string ResolutionCoordinator::ProbeArchiveAppearance(RED4ext::CName step,
                                                          const LifecycleCoordinator& lifecycle,
                                                          const std::stop_token& command)
{
    using namespace IronFixer;
    using Sample = EngineNotificationBridge::Sample;
    using RED4ext::CName;
    const auto session = lifecycle.SessionToken();

    if (step == CName("stop")) {
        if (archiveBaseline && session && archiveSession == *session) {
            const auto released = EngineNotificationBridge::ReadSample(Sample::ArchiveRequest, 0);
            logger->info("[Temporary] [AXL7c] release code={}", released);
        }

        EngineNotificationBridge::WatchTemplate(0, {}, logger);
        archiveBaseline.reset();
        return "Trace stopped. Exit without saving to discard the trial.";
    }

    if (!session || !lifecycle.SessionReady() || lifecycle.PreviewOpen() ||
        command.stop_requested()) {
        return "Use in the ready world with inventory closed. No write.";
    }

    const bool start = step == CName("start");
    const bool load = step == CName("load");
    const bool check = step == CName("check");
    const bool apply = step == CName("apply");
    const bool rail = step == CName("rail");

    if (!start && !load && !check && !apply && !rail && step != CName("read")) {
        return "Use start, load, check, apply, rail, read or stop.";
    }

    if (!start && (archiveSession != *session || !archiveBaseline)) {
        return "Start with Default Nue drawn. No write.";
    }

    if (archiveSent && archiveSession == *session && !rail && step != CName("read")) {
        return "Already dispatched. Read or stop, then exit without saving.";
    }

    const bool inspect = start || step == CName("read");
    std::vector<MountedAnimation> animations;
    auto result = ReadMountedCosmetic(ItemOwnerContext::World, *session,
                                      inspect ? &animations : nullptr);
    auto* current = std::get_if<WorldCosmetic>(&result);

    if (!current) {
        if (archiveSession == *session && archiveBaseline) {
            InspectWardrobe(ItemOwnerContext::World, *session, false, true);
        }

        return "Mounted world data unavailable. No write.";
    }

    const auto& id = current->assembly.identity;

    if (start) {
        if (id.item.tdbid != RED4ext::TweakDBID("Items.Preset_Nue_Default") ||
            !current->HasFinish(CName("default")) || current->assembly.entityTemplate.IsEmpty() ||
            (current->cosmetic.tdbid.IsValid() && !ExactItemIDEqual(current->cosmetic, id.item))) {
            return "Need an unchanged Default Nue with scope and muzzle in the right hand. No write.";
        }

        EngineNotificationBridge::WatchTemplate(current->assembly.entityTemplate.hash, *session,
                                                logger, &authoredPipeline, {},
                                                EngineNotificationBridge::TraceMode::Lifecycle);
        archiveBaseline = *current;
        archiveSession = *session;
        archiveSent = false;
        scopeReplayAttempted = false;
        wardrobeRead = 0;
    }

    const auto mark = EngineNotificationBridge::MarkWeaponSelection(*session);

    if (!mark) {
        return "Trace inactive. No write.";
    }

    const auto& original = *archiveBaseline;
    const bool same = id == original.assembly.identity;
    const bool parts = current->composition.parts == original.composition.parts;
    const bool geometry = current->SameGeometry(original);
    const auto stats = EngineNotificationBridge::ReadSample(Sample::WorldSelection, ++wardrobeRead);

    if (inspect) {
        const auto* stage = start ? "original" : "read";
        LogSnapshot(*logger, *current);
        LogMount(*logger, *current, stage);

        for (const auto& row : animations) {
            logger->info("[Temporary] [AXL7c] animation={} name={} id={} rig={} graph={} control={}",
                         stage, NameText(row.name), row.id.unk00, ReferenceText(row.rig),
                         ReferenceText(row.graph), row.controlRead ? BindingText(row.control) : "unreadable");
        }
    }

    const auto report =
        fmt::format("#{} mark={} entity={} same={} parts={} geometry={} stats={} "
                    "slot={} default={} neon2={} components={}",
                    wardrobeRead, mark, id.weapon.hash, same, parts, geometry, stats,
                    current->cosmetic.tdbid.value, current->HasFinish(CName("default")),
                    current->HasFinish(CName("neon2")), current->assembly.components.size());

    if (inspect) {
        const auto scope = std::ranges::find(animations, CName("Scope"), &MountedAnimation::name);
        const auto muzzle = std::ranges::find(animations, CName("Muzzle"), &MountedAnimation::name);

        if (scope == animations.end() || muzzle == animations.end()) {
            return fmt::format("{} animationRows={} Scope or Muzzle missing", report, animations.size());
        }

        return fmt::format("{} animationRows={} scopeRig={} scopeGraph={} "
                           "muzzleRig={} muzzleGraph={}",
                           report, animations.size(), ReferenceText(scope->rig),
                           ReferenceText(scope->graph), ReferenceText(muzzle->rig),
                           ReferenceText(muzzle->graph));
    }

    if (rail) {
        if (!archiveSent || scopeReplayAttempted || !same || !parts || stats < 1 ||
            current->cosmetic.tdbid != RED4ext::TweakDBID("Items.IF_AXL7_Nue") ||
            current->assembly.entityAppearance != CName("if_axl7_fitted") ||
            current->transaction != CName("if_axl7_fitted") ||
            !current->HasFinish(CName("neon2")) || command.stop_requested() ||
            session->stop_requested()) {
            return "Need the same fitted Neon2 Nue after apply, once per run. No replay. " + report;
        }

        scopeReplayAttempted = true;
        const auto started = std::chrono::steady_clock::now();
        const auto code = EngineNotificationBridge::ReadSample(Sample::ArchiveRequest, 4);
        const auto elapsed = std::chrono::steady_clock::now() - started;
        logger->info("[Temporary] [AXL7c] rail code={} elapsedUs={} {}", code,
                     std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count(), report);
        return code == 1 ? "ScopeData call returned. Check rail at hip fire, then read."
                         : fmt::format("ScopeData replay unavailable, code={}. Read then stop.", code);
    }

    if (!same || !parts || !geometry || stats < 1 ||
        !ExactItemIDEqual(original.cosmetic, current->cosmetic) ||
        original.transaction != current->transaction || command.stop_requested() ||
        session->stop_requested()) {
        return "Baseline changed or sample unavailable. No write. " + report;
    }

    logger->info("[Temporary] [AXL7c] preflight {}", report);
    const auto started = std::chrono::steady_clock::now();
    const auto code = EngineNotificationBridge::ReadSample(Sample::ArchiveRequest,
                                                           load ? 1 : check ? 2 : 3);
    const auto elapsed = std::chrono::steady_clock::now() - started;
    logger->info("[Temporary] [AXL7c] step={} code={} elapsedUs={}", NameText(step), code,
                 std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());

    if (code == 0 && !apply) {
        return "Waiting for resources or package buffers. Repeat check.";
    }

    if (code != 1) {
        return fmt::format("Preflight failed, code={}. Stop here.", code);
    }

    if (apply) {
        archiveSent = true;
        return "Dispatched once. Wait for the weapon to settle, then read.";
    }

    return load ? "Requests submitted. Run check."
                : "Both attachments verified. Ready to apply once.";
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
