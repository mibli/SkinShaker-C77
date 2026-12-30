#include "EngineNotificationBridge.hpp"

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/EntityID.hpp>
#include <spdlog/logger.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <utility>

namespace SkinShaker {
namespace {

struct RawNotification {
    RED4ext::CName kind;
    std::int32_t epoch = 0;
    std::int32_t context = 0;
    std::int32_t binding = 0;
    RED4ext::EntityID owner;
    RED4ext::ItemID item{};
    RED4ext::ItemID part{};
};

enum class IngressFailure : std::uint8_t { None, Overflow, InvalidEvent };

// Registered RTTI functions can outlive PluginState. No ingress call retains a plugin pointer.
struct TemplateWatch {
    std::uint64_t path;
    std::stop_token session;
    std::weak_ptr<spdlog::logger> sink;
};

struct Ingress {
    std::atomic<std::shared_ptr<const TemplateWatch>> watch;
    std::mutex mutex;
    std::array<RawNotification, 256> events{};
    std::size_t next = 0;
    std::size_t count = 0;
    std::atomic_bool pending{false};
    std::atomic<IngressFailure> failure{IngressFailure::None};
    std::atomic_bool accepting{true};
    std::optional<AppearanceSelectionCommand> selectionCommand;
    std::atomic_bool selectionPending{false};
    std::atomic<std::shared_ptr<AppearanceQueryReply>> latestReply;
};

Ingress& Queue()
{
    static auto* queue = new Ingress();
    return *queue;
}

void Push(const RawNotification& event)
{
    auto& queue = Queue();

    if (!queue.accepting.load() || queue.failure.load() != IngressFailure::None) {
        return;
    }

    // Only bounded value copies are guarded. A busy drain is not a lost event.
    // The consumer never holds this lock while calling engine functions or logging.
    std::lock_guard lock(queue.mutex);

    if (!queue.accepting.load() || queue.failure.load() != IngressFailure::None) {
        return;
    }

    if (queue.count == queue.events.size()) {
        // Losing even one invalidation makes the contextual state untrustworthy.
        auto expected = IngressFailure::None;
        static_cast<void>(
            queue.failure.compare_exchange_strong(expected, IngressFailure::Overflow));
        return;
    }

    queue.events[(queue.next + queue.count) % queue.events.size()] = event;
    ++queue.count;
    queue.pending.store(true);
}

void Notify(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*, const RED4ext::rtti::IType*)
{
    RawNotification event{};
    RED4ext::GetParameter(frame, &event.kind);
    RED4ext::GetParameter(frame, &event.epoch);
    RED4ext::GetParameter(frame, &event.context);
    RED4ext::GetParameter(frame, &event.binding);
    RED4ext::GetParameter(frame, &event.owner);
    RED4ext::GetParameter(frame, &event.item);
    RED4ext::GetParameter(frame, &event.part);
    ++frame->code;
    Push(event);
}

// [Temporary] Native console entry points perform no engine reads or selection work.
void PushSelection(AppearanceSelectionCommand command)
{
    auto& queue = Queue();
    command.reply = std::make_shared<AppearanceQueryReply>();
    std::shared_ptr<AppearanceQueryReply> previous;

    {
        std::lock_guard lock(queue.mutex);
        if (!queue.accepting.load() || queue.failure.load() != IngressFailure::None) {
            command.reply->Publish("Native notification ingress unavailable.");
            return;
        }

        previous = queue.latestReply.exchange(command.reply);
        queue.selectionCommand = std::move(command);
        queue.selectionPending.store(true);
    }

    // Stop callbacks may schedule worker work. Never invoke them under the ingress lock.
    if (previous) {
        previous->Cancel();
    }
}

void InspectSelection(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                      const RED4ext::rtti::IType*)
{
    AppearanceSelectionCommand command;
    RED4ext::GetParameter(frame, &command.slot);
    ++frame->code;
    PushSelection(std::move(command));
}

void ReadAppearanceCommand(RED4ext::CStackFrame* frame, AppearanceCommandKind kind)
{
    AppearanceSelectionCommand command;
    command.kind = kind;
    RED4ext::TweakDBID part;
    RED4ext::CName name;
    RED4ext::GetParameter(frame, &command.slot);
    RED4ext::GetParameter(frame, &part);
    RED4ext::GetParameter(frame, &name);
    ++frame->code;
    command.partSlot = part.value;
    command.definition = name.hash;
    PushSelection(std::move(command));
}

void SelectAppearance(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                      const RED4ext::rtti::IType*)
{
    ReadAppearanceCommand(frame, AppearanceCommandKind::Select);
}

// [Temporary] Authored resource comparison and batch planning only.
void PlanResourceAppearance(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                            const RED4ext::rtti::IType*)
{
    ReadAppearanceCommand(frame, AppearanceCommandKind::PlanResources);
}

// [Temporary] Explicit experimental admission of the partial authored resource plan.
void ApplyCorrespondenceAppearance(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                                   const RED4ext::rtti::IType*)
{
    ReadAppearanceCommand(frame, AppearanceCommandKind::ApplyCorrespondence);
}

void ApplyAppearance(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                     const RED4ext::rtti::IType*)
{
    ReadAppearanceCommand(frame, AppearanceCommandKind::Apply);
}

void SetAppearanceIntent(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                         const RED4ext::rtti::IType*)
{
    ReadAppearanceCommand(frame, AppearanceCommandKind::SetIntent);
}

// [Temporary] Explicit synthetic visibility target, not a persisted appearance selection.
void ProbeVisibility(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                     const RED4ext::rtti::IType*)
{
    AppearanceSelectionCommand command;
    command.kind = AppearanceCommandKind::ProbeVisibility;
    RED4ext::TweakDBID part;
    RED4ext::CName mode;
    RED4ext::CName component;
    RED4ext::GetParameter(frame, &command.slot);
    RED4ext::GetParameter(frame, &part);
    RED4ext::GetParameter(frame, &mode);
    RED4ext::GetParameter(frame, &component);
    ++frame->code;
    command.partSlot = part.value;
    command.definition = mode.hash;
    command.component = component.hash;
    PushSelection(std::move(command));
}

// [Temporary] Explicit synthetic multi-property target with a caller-provided material.
void ProbeProperties(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                     const RED4ext::rtti::IType*)
{
    AppearanceSelectionCommand command;
    command.kind = AppearanceCommandKind::ProbeVisibility;
    RED4ext::TweakDBID part;
    RED4ext::CName component;
    RED4ext::CName appearance;
    RED4ext::GetParameter(frame, &command.slot);
    RED4ext::GetParameter(frame, &part);
    RED4ext::GetParameter(frame, &component);
    RED4ext::GetParameter(frame, &appearance);
    ++frame->code;
    command.partSlot = part.value;
    command.definition = RED4ext::CName("combined").hash;
    command.component = component.hash;
    command.meshAppearance = appearance.hash;
    PushSelection(std::move(command));
}

// [Temporary] One explicit step of the asynchronous mesh replacement trial.
void ProbeMeshResource(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                       const RED4ext::rtti::IType*)
{
    AppearanceSelectionCommand command;
    command.kind = AppearanceCommandKind::ProbeMeshResource;
    RED4ext::CName action;
    RED4ext::CName component;
    RED4ext::GetParameter(frame, &action);
    RED4ext::GetParameter(frame, &component);
    ++frame->code;
    command.definition = action.hash;
    command.component = component.hash;
    PushSelection(std::move(command));
}

void ClearAppearanceIntent(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                           const RED4ext::rtti::IType*)
{
    ++frame->code;
    AppearanceSelectionCommand command;
    command.kind = AppearanceCommandKind::ClearIntent;
    PushSelection(std::move(command));
}

void RestoreAppearance(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                       const RED4ext::rtti::IType*)
{
    ++frame->code;
    AppearanceSelectionCommand command;
    command.kind = AppearanceCommandKind::Restore;
    PushSelection(std::move(command));
}

void ReadSelectionResult(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                         const RED4ext::rtti::IType*)
{
    ++frame->code;
    if (!result) {
        return;
    }

    const auto& queue = Queue();
    const auto reply = queue.latestReply.load();
    auto text = !queue.accepting.load() ? std::string("Native notification ingress unavailable.")
                : reply                 ? reply->Read()
                                        : std::string("No weapon query submitted.");
    *static_cast<RED4ext::CString*>(result) = RED4ext::CString(text);
}

// [Temporary] Entity/Extract can run outside the plugin tick. Only read value arguments.
void WatchedTemplate(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                     const RED4ext::rtti::IType*)
{
    ++frame->code;
    if (result) {
        const auto watch = Queue().watch.load();
        *static_cast<std::uint64_t*>(result) =
            watch && !watch->session.stop_requested() ? watch->path : 0;
    }
}

void TemplateEvidence(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                      const RED4ext::rtti::IType*)
{
    RED4ext::EntityID entity{};
    std::uint64_t path{};
    std::int32_t count{};
    RED4ext::CString components;
    RED4ext::GetParameter(frame, &entity);
    RED4ext::GetParameter(frame, &path);
    RED4ext::GetParameter(frame, &count);
    RED4ext::GetParameter(frame, &components);
    ++frame->code;
    const auto watch = Queue().watch.load();
    if (watch && watch->path == path && !watch->session.stop_requested()) {
        if (const auto sink = watch->sink.lock()) {
            sink->info("[Temporary] [VCD] EntityBuilderTemplateWrapper entity={}; template={}; "
                       "count={}; components={}",
                       entity.hash, path, count, components.c_str());
        }
    }
}

void RegisterTypes()
{
}

void PostRegisterTypes()
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    auto* function =
        RED4ext::CGlobalFunction::Create("SkinShakerNotify", "SkinShakerNotify", &Notify);
    function->flags.isNative = true;
    function->flags.isStatic = true;
    function->AddParam("CName", "kind");
    function->AddParam("Int32", "epoch");
    function->AddParam("Int32", "context");
    function->AddParam("Int32", "binding");
    function->AddParam("entEntityID", "owner");
    function->AddParam("gameItemID", "item");
    function->AddParam("gameItemID", "part");
    rtti->RegisterFunction(function);

    auto* watched = RED4ext::CGlobalFunction::Create("SkinShakerWatchedTemplate",
                                                     "SkinShakerWatchedTemplate", &WatchedTemplate);
    watched->flags.isNative = true;
    watched->flags.isStatic = true;
    watched->SetReturnType("Uint64");
    rtti->RegisterFunction(watched);

    auto* report = RED4ext::CGlobalFunction::Create(
        "SkinShakerTemplateEvidence", "SkinShakerTemplateEvidence", &TemplateEvidence);
    report->flags.isNative = true;
    report->flags.isStatic = true;
    report->AddParam("entEntityID", "entity");
    report->AddParam("Uint64", "path");
    report->AddParam("Int32", "count");
    report->AddParam("String", "components");
    rtti->RegisterFunction(report);

    auto* inspect = RED4ext::CGlobalFunction::Create("SkinShakerQueryWeapon",
                                                     "SkinShakerQueryWeapon", &InspectSelection);
    inspect->flags.isNative = true;
    inspect->flags.isStatic = true;
    inspect->AddParam("Int32", "slot");
    rtti->RegisterFunction(inspect);

    auto* select = RED4ext::CGlobalFunction::Create(
        "SkinShakerSelectWeaponAppearance", "SkinShakerSelectWeaponAppearance", &SelectAppearance);
    select->flags.isNative = true;
    select->flags.isStatic = true;
    select->AddParam("Int32", "slot");
    select->AddParam("TweakDBID", "partSlot");
    select->AddParam("CName", "definition");
    rtti->RegisterFunction(select);

    auto* planResources =
        RED4ext::CGlobalFunction::Create("SkinShakerPlanWeaponAppearance",
                                         "SkinShakerPlanWeaponAppearance", &PlanResourceAppearance);
    planResources->flags.isNative = true;
    planResources->flags.isStatic = true;
    planResources->AddParam("Int32", "slot");
    planResources->AddParam("TweakDBID", "partSlot");
    planResources->AddParam("CName", "definition");
    rtti->RegisterFunction(planResources);

    auto* applyCorrespondence = RED4ext::CGlobalFunction::Create("SkinShakerApplyCorrespondence",
                                                                 "SkinShakerApplyCorrespondence",
                                                                 &ApplyCorrespondenceAppearance);
    applyCorrespondence->flags.isNative = true;
    applyCorrespondence->flags.isStatic = true;
    applyCorrespondence->AddParam("Int32", "slot");
    applyCorrespondence->AddParam("TweakDBID", "partSlot");
    applyCorrespondence->AddParam("CName", "definition");
    rtti->RegisterFunction(applyCorrespondence);

    auto* apply = RED4ext::CGlobalFunction::Create(
        "SkinShakerApplyWeaponAppearance", "SkinShakerApplyWeaponAppearance", &ApplyAppearance);
    apply->flags.isNative = true;
    apply->flags.isStatic = true;
    apply->AddParam("Int32", "slot");
    apply->AddParam("TweakDBID", "partSlot");
    apply->AddParam("CName", "definition");
    rtti->RegisterFunction(apply);

    auto* setIntent = RED4ext::CGlobalFunction::Create(
        "SkinShakerSetWeaponAppearance", "SkinShakerSetWeaponAppearance", &SetAppearanceIntent);
    setIntent->flags.isNative = true;
    setIntent->flags.isStatic = true;
    setIntent->AddParam("Int32", "slot");
    setIntent->AddParam("TweakDBID", "partSlot");
    setIntent->AddParam("CName", "definition");
    rtti->RegisterFunction(setIntent);

    auto* visibility = RED4ext::CGlobalFunction::Create(
        "SkinShakerProbeWeaponVisibility", "SkinShakerProbeWeaponVisibility", &ProbeVisibility);
    visibility->flags.isNative = true;
    visibility->flags.isStatic = true;
    visibility->AddParam("Int32", "slot");
    visibility->AddParam("TweakDBID", "partSlot");
    visibility->AddParam("CName", "mode");
    visibility->AddParam("CName", "component");
    rtti->RegisterFunction(visibility);

    auto* properties = RED4ext::CGlobalFunction::Create(
        "SkinShakerProbeWeaponProperties", "SkinShakerProbeWeaponProperties", &ProbeProperties);
    properties->flags.isNative = true;
    properties->flags.isStatic = true;
    properties->AddParam("Int32", "slot");
    properties->AddParam("TweakDBID", "partSlot");
    properties->AddParam("CName", "component");
    properties->AddParam("CName", "meshAppearance");
    rtti->RegisterFunction(properties);

    auto* mesh = RED4ext::CGlobalFunction::Create(
        "SkinShakerProbeMeshResource", "SkinShakerProbeMeshResource", &ProbeMeshResource);
    mesh->flags.isNative = true;
    mesh->flags.isStatic = true;
    mesh->AddParam("CName", "action");
    mesh->AddParam("CName", "component");
    rtti->RegisterFunction(mesh);

    auto* clearIntent =
        RED4ext::CGlobalFunction::Create("SkinShakerClearWeaponAppearance",
                                         "SkinShakerClearWeaponAppearance", &ClearAppearanceIntent);
    clearIntent->flags.isNative = true;
    clearIntent->flags.isStatic = true;
    rtti->RegisterFunction(clearIntent);

    auto* restore =
        RED4ext::CGlobalFunction::Create("SkinShakerRestoreWeaponAppearance",
                                         "SkinShakerRestoreWeaponAppearance", &RestoreAppearance);
    restore->flags.isNative = true;
    restore->flags.isStatic = true;
    rtti->RegisterFunction(restore);

    auto* read = RED4ext::CGlobalFunction::Create("SkinShakerWeaponResult",
                                                  "SkinShakerWeaponResult", &ReadSelectionResult);
    read->flags.isNative = true;
    read->flags.isStatic = true;
    read->SetReturnType("String");
    rtti->RegisterFunction(read);
}

ItemIdentifier CopyItem(const RED4ext::ItemID& item)
{
    return {item.tdbid.value, item.rngSeed, item.uniqueCounter, item.structure, item.flags};
}

void LogIngressFailure(IngressFailure failure, std::size_t capacity, spdlog::logger& logger)
{
    const auto reason = failure == IngressFailure::Overflow ? "queue-full" : "invalid-event";
    logger.warn("Notification ingress lost state; reason={}; capacity={}; "
                "session processing disabled until restart.",
                reason, capacity);
}

std::optional<EngineNotification> Decode(const RawNotification& event)
{
    using enum NotificationKind;
    constexpr std::array names{
        std::pair{"Session/Pregame", Pregame},
        std::pair{"Session/Begin", SessionBegin},
        std::pair{"Session/Ready", SessionReady},
        std::pair{"Session/End", SessionEnd},
        std::pair{"Player/Attached", PlayerAttached},
        std::pair{"Inventory/Open", PreviewOpened},
        std::pair{"Inventory/Close", PreviewClosed},
        std::pair{"Inventory/BindingOpportunity", PreviewBindingOpportunity},
        std::pair{"Owner/Bound", OwnerBound},
        std::pair{"Owner/Unbound", OwnerUnbound},
        std::pair{"Slot/Seeded", SlotSeeded},
        std::pair{"Slot/Equipped", SlotEquipped},
        std::pair{"Slot/Visual", SlotVisual},
        std::pair{"Slot/Unequipped", SlotUnequipped},
        std::pair{"Inventory/PartAdded", PartAdded},
        std::pair{"Inventory/PartRemoved", PartRemoved},
    };

    for (const auto& [name, kind] : names) {
        if (event.kind != RED4ext::CName(name)) {
            continue;
        }

        if (kind >= OwnerBound && (event.context < 1 || event.context > 2)) {
            return std::nullopt;
        }

        return EngineNotification{kind,
                                  event.epoch,
                                  event.context == 2 ? TargetContext::Preview
                                                     : TargetContext::World,
                                  event.binding,
                                  event.owner.hash,
                                  CopyItem(event.item),
                                  CopyItem(event.part)};
    }

    return std::nullopt;
}

void BindOwner(std::int32_t epoch, TargetContext context, spdlog::logger& logger)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    auto* function = rtti ? rtti->GetFunction("SkinShakerBindOwner") : nullptr;

    if (!function && rtti) {
        function = rtti->GetFunction("SkinShakerBindOwner;Int32Int32");
    }

    std::int32_t status = -4;
    auto contextValue = context == TargetContext::World ? 1 : 2;
    const auto* intType = rtti ? rtti->GetType("Int32") : nullptr;
    const bool invoked =
        function && intType && function->params.Size() == 2 && function->returnType &&
        function->returnType->type == intType && function->params[0]->type == intType &&
        function->params[1]->type == intType &&
        RED4ext::ExecuteGlobalFunction(function->fullName, &status, epoch, contextValue);

    if (!invoked || status < 0) {
        logger.debug("Owner binding unavailable; epoch={}; context={}; status={}; invoked={}",
                     epoch, contextValue, status, invoked);
    }
}

void LogTransition(const RawNotification& raw, const EngineNotification& event,
                   const LifecycleCoordinator& coordinator, spdlog::logger& logger)
{
    using enum NotificationKind;
    const auto context = event.context == TargetContext::World ? "world" : "preview";
    const auto kind = raw.kind.ToString();

    if (event.kind == PartAdded || event.kind == PartRemoved) {
        logger.debug("{}; epoch={}; owner={}; record={}; seed={}; counter={}; structure={}; "
                     "flags={}; partRecord={}; partSeed={}; partCounter={}",
                     kind, event.epoch, event.owner, event.item.record, event.item.seed,
                     event.item.counter, event.item.structure, event.item.flags, event.part.record,
                     event.part.seed, event.part.counter);
        return;
    }

    if (event.kind >= OwnerBound) {
        const auto target = coordinator.Target(event.context);
        logger.debug("{}; epoch={}; context={}; owner={}; binding={}; record={}; seed={}; "
                     "counter={}; structure={}; flags={}; targetPresent={}; visual={}",
                     kind, event.epoch, context, event.owner, event.binding, event.item.record,
                     event.item.seed, event.item.counter, event.item.structure, event.item.flags,
                     target.has_value(), target && target->visual);
        return;
    }

    logger.debug("{}; epoch={}; sessionActive={}; attached={}; ready={}; previewOpen={}", kind,
                 event.epoch, coordinator.SessionToken().has_value(), coordinator.PlayerAttached(),
                 coordinator.SessionReady(), coordinator.PreviewOpen());
}

} // namespace

bool EngineNotificationBridge::Register()
{
    auto* rtti = RED4ext::CRTTISystem::Get();

    if (!rtti) {
        return false;
    }

    // Until a native RTTI unregistration/unload fence is established, the registered native
    // entry point must remain mapped even after normal plugin-state shutdown.
    HMODULE pinned = nullptr;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(&Notify), &pinned)) {
        return false;
    }

    static_cast<void>(Queue());
    rtti->AddRegisterCallback(RegisterTypes);
    rtti->AddPostRegisterCallback(PostRegisterTypes);
    return true;
}

bool EngineNotificationBridge::Drain(LifecycleCoordinator& coordinator, spdlog::logger& logger,
                                     bool& changed)
{
    auto& queue = Queue();

    if (queue.failure.load() != IngressFailure::None) {
        if (queue.accepting.exchange(false)) {
            coordinator.Close();
            changed = true;
            LogIngressFailure(queue.failure.load(), queue.events.size(), logger);
        }

        return true;
    }

    if (!queue.accepting.load() || !queue.pending.load()) {
        return true;
    }

    std::array<RawNotification, 32> events{};
    std::size_t count = 0;
    {
        std::unique_lock lock(queue.mutex, std::try_to_lock);

        if (!lock) {
            return false;
        }

        count = std::min(queue.count, events.size());

        for (std::size_t i = 0; i < count; ++i) {
            events[i] = queue.events[(queue.next + i) % queue.events.size()];
        }

        queue.next = (queue.next + count) % queue.events.size();
        queue.count -= count;
        queue.pending.store(queue.count != 0);
    }

    using enum NotificationKind;

    for (std::size_t i = 0; i < count && queue.failure.load() == IngressFailure::None; ++i) {
        const auto& raw = events[i];

        if (raw.kind == RED4ext::CName("Bridge/Ready")) {
            logger.info("Scoped REDscript notifications registered.");
            continue;
        }

        if (raw.kind == RED4ext::CName("Bridge/TemplateUnavailable")) {
            logger.warn("[Temporary] [VCD] Entity/Extract registration unavailable");
            continue;
        }

        const auto event = Decode(raw);

        if (!event) {
            // Includes an explicit script registration failure or mismatched wire protocol.
            auto expected = IngressFailure::None;
            static_cast<void>(
                queue.failure.compare_exchange_strong(expected, IngressFailure::InvalidEvent));
            logger.warn("Notification bridge rejected event: {}", raw.kind.ToString());
            break;
        }

        if (!coordinator.Apply(*event)) {
            continue;
        }

        changed = true;
        LogTransition(raw, *event, coordinator, logger);

        if (event->kind == PlayerAttached || event->kind == SessionReady) {
            BindOwner(event->epoch, TargetContext::World, logger);
        } else if (event->kind == PreviewOpened || event->kind == PreviewBindingOpportunity) {
            BindOwner(event->epoch, TargetContext::Preview, logger);
        }
    }

    if (queue.failure.load() != IngressFailure::None) {
        // Discard the remainder and close before permitting any further native work.
        coordinator.Close();
        changed = true;
        queue.accepting.store(false);
        LogIngressFailure(queue.failure.load(), queue.events.size(), logger);
        return true;
    }

    return !queue.pending.load();
}

std::optional<AppearanceSelectionCommand> EngineNotificationBridge::TakeSelectionCommand()
{
    auto& queue = Queue();
    if (!queue.accepting.load() || !queue.selectionPending.load()) {
        return std::nullopt;
    }

    std::unique_lock lock(queue.mutex, std::try_to_lock);
    if (!lock.owns_lock() || !queue.accepting.load()) {
        return std::nullopt;
    }

    queue.selectionPending.store(false);
    return std::exchange(queue.selectionCommand, std::nullopt);
}

void EngineNotificationBridge::WatchTemplate(std::uint64_t path, std::stop_token session,
                                             const std::shared_ptr<spdlog::logger>& sink)
{
    Queue().watch.store(path ? std::make_shared<TemplateWatch>(path, std::move(session), sink)
                             : nullptr);
}

void EngineNotificationBridge::Close(LifecycleCoordinator& coordinator) noexcept
{
    Queue().accepting.store(false);
    Queue().watch.store(nullptr);
    coordinator.Close();
}

} // namespace SkinShaker
