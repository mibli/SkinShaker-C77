#include "EngineNotificationBridge.hpp"
#include "ResolutionCoordinator.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>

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

// [Temporary] W2d. Each write requires a separate command and a fresh observation.
std::string ResolutionCoordinator::ProbeWorldCosmetic(MeshProbeInput input,
                                                      const LifecycleCoordinator& lifecycle,
                                                      const std::stop_token& command)
{
    using Stage = CosmeticTrial::Stage;
    using RED4ext::CName;
    const auto session = lifecycle.SessionToken();
    const auto target = lifecycle.Target(TargetContext::World);
    const bool donor = input.action == CName("w2d_donor");
    const bool baseline = input.action == CName("w2d_target");
    const auto step = input.component;
    logger->info("[Temporary] [W2d] action={} argument={}", NameText(input.action), NameText(step));

    const bool follow = input.action == CName("w2h");

    if (cosmeticTrial && cosmeticTrial->stage == Stage::Following &&
        !cosmeticTrial->session.stop_requested()) {
        if (follow && step == CName("stop")) {
            EngineNotificationBridge::WatchTemplate(0, {}, logger);
            cosmeticTrial->stage = Stage::Closed;
            return "Control stopped. No write.";
        }

        if (!follow || step != CName("read")) {
            return "Already following. Use w2h read or stop. No write.";
        }

        if (!session || *session != cosmeticTrial->session || !lifecycle.SessionReady() ||
            command.stop_requested()) {
            return "Session unavailable. No write.";
        }

        // Reacquire both owners independently. Never extend the expired write token.
        ++wardrobeRead;
        const bool preview = lifecycle.PreviewOpen();
        const auto world =
            InspectWardrobe(ItemOwnerContext::World, *session, false, !preview, &*cosmeticTrial);
        const auto puppet = InspectWardrobe(ItemOwnerContext::InventoryPreview, *session, false,
                                            preview, &*cosmeticTrial);
        return fmt::format("#{} {} | {}. No write.", wardrobeRead, world, puppet);
    }

    if (follow && (step == CName("read") || step == CName("stop"))) {
        return "No active W2h observation. No write.";
    }

    if (!session || session->stop_requested() || !worldMutationAllowed || lifecycle.PreviewOpen() ||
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

    if (donor) {
        cosmeticTrial.reset();
    } else if (!cosmeticTrial) {
        return "Capture the donor first. No write.";
    }

    auto read = ReadWorldCosmetic(target->token);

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

    const bool empty = !current.cosmetic.tdbid.IsValid();
    const bool self = ExactItemIDEqual(current.cosmetic, item);

    if (donor || baseline || follow) {
        if ((!empty && !self) || !current.HasFinish(step)) {
            return "Existing override or expected finish absent. No write.";
        }

        if (donor) {
            auto& trial = cosmeticTrial.emplace();
            trial.session = *session;
            trial.donorFinish = step;
            trial.donor = std::move(current);
            return "Donor captured. Draw the target. No write.";
        }

        auto& trial = *cosmeticTrial;
        const auto& source = trial.donor.composition.identity;

        if (trial.stage != Stage::Donor || source.owner != id.owner ||
            ExactItemIDEqual(source.item, item) ||
            !current.SharesProvider(trial.donor, step, trial.donorFinish)) {
            return "Need a different owned finish on the same template and provider. No write.";
        }

        trial.targetFinish = step;
        trial.target = target->token;
        trial.baseline = std::move(current);
        // [Temporary] W2h arms directly from the untouched target. No self or donor request.
        if (follow) {
            EngineNotificationBridge::WatchTemplate(trial.baseline->assembly.entityTemplate.hash,
                                                    *session, logger, &authoredPipeline, {},
                                                    EngineNotificationBridge::TraceMode::Lifecycle);
            trial.stage = Stage::Following;
            wardrobeSample.reset();
            wardrobeRead = 0;
            return "Control armed. Use w2h read. No write.";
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
