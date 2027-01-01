#include "EngineNotificationBridge.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Scripting/Natives/Generated/ent/EntityID.hpp>
#include <RED4ext/Scripting/Natives/entEntity.hpp>
#include <spdlog/logger.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <functional>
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
// [Temporary] ATS4 transfers a weak reference under the trace mutex. The SDK
// increments weak counts atomically. Only the native update may promote it.
struct AssemblySample {
    RED4ext::EntityID entity{};
    std::uint64_t object{};
    std::uint64_t trigger{};
    bool open{};
    std::uint64_t initializedAt{};
    RED4ext::WeakHandle<RED4ext::IScriptable> initialized;
};

// [Temporary] No transaction reads or owner promotion on a scripted choice thread.
struct PendingChoice {
    std::uint64_t mark{};
    RED4ext::WeakHandle<RED4ext::IScriptable> owner;
    RED4ext::ItemID item{};
    RED4ext::ItemID part{};
};

// [Temporary] ATS8. The worker publishes once. The update thread freezes visibility
// for the entire choice batch so a late catalogue cannot change an earlier forecast.
struct AuthoredRecord {
    std::optional<IronFixer::ResolvedAppearanceCatalogue> source;
    std::atomic_bool finished{};
};

struct ForecastEntry {
    RED4ext::TweakDBID id{};
    std::shared_ptr<AuthoredRecord> publication;
    std::optional<IronFixer::OperationHandle> operation;
    bool visible{};
};

// [Temporary] W3b publishes only IDs and the session-local player token.
struct WorldRegistration {
    std::uint64_t owner;
    RED4ext::ItemID target;
    RED4ext::ItemID donor;
    std::chrono::steady_clock::time_point expires;
};

struct AssemblyTrace {
    explicit AssemblyTrace(const IronFixer::AppearanceResolutionPipeline& pipeline)
        : pipeline(pipeline)
    {
    }

    IronFixer::AppearanceResolutionPipeline pipeline;
    std::array<ForecastEntry, 48> records{};
    std::size_t count{};
    std::size_t submitted{};

    // [VerifiedEngineContext] The bounded watch retains no item instances or live group stamps
    // here.
    ForecastEntry* Include(RED4ext::TweakDBID id)
    {
        for (std::size_t index = 0; index < count; ++index) {
            if (records[index].id == id) {
                return &records[index];
            }
        }

        if (count == records.size() || !id.value) {
            return nullptr;
        }

        auto& entry = records[count++];
        entry.id = id;
        return &entry;
    }

    // [Temporary] W2n selection is immutable after publication.
    std::optional<EngineNotificationBridge::PreviewSelection> selection;
    std::atomic_bool selected{};
    // [Temporary] GUI2. A different private alias must leave the pending batch available.
    std::atomic_uint64_t attachmentAlias{};
    std::atomic<std::shared_ptr<RED4ext::Handle<RED4ext::IScriptable>>> attachments;
    bool attachmentsPublished = false;
    std::atomic<std::shared_ptr<const WorldRegistration>> registration;
    bool lifecycleOnly = false;
    // [Temporary] W2h. Only the verified update thread advances the observation window.
    unsigned remainingUpdates = 0;
    unsigned slotSample = 0;
    const DWORD updateThread = GetCurrentThreadId();
    std::atomic_uint64_t sequence{};
    std::atomic_uint64_t dropped{};
    std::atomic_bool pending{};
    std::mutex mutex;
    std::array<AssemblySample, 8> samples{};
    std::array<PendingChoice, 16> choices{};
    std::size_t choiceCount{};
};

struct TemplateWatch {
    std::uint64_t path;
    std::stop_token session;
    std::weak_ptr<spdlog::logger> sink;
    std::uint64_t assembly;
    std::shared_ptr<AssemblyTrace> trace;
    bool wardrobe;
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

// [Temporary] ATS carries only a watch generation and scalar observations across callbacks.
void AssemblyWatch(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                   const RED4ext::rtti::IType*)
{
    ++frame->code;

    if (result) {
        const auto watch = Queue().watch.load();
        *static_cast<std::uint64_t*>(result) =
            watch && !watch->session.stop_requested() ? watch->assembly : 0;
    }
}

// [Temporary, VerifiedEngineContext] Publish a prepared, detached attachment batch once per watch.
void PublishAttachments(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                        const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::CName alias;
    RED4ext::Handle<RED4ext::IScriptable> attachments;
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &alias);
    RED4ext::GetParameter(frame, &attachments);
    ++frame->code;
    const auto watch = Queue().watch.load();

    if (!result) {
        return;
    }

    auto& published = *static_cast<bool*>(result);
    published = false;

    if (!attachments || !watch || !watch->trace || watch->assembly != generation ||
        watch->session.stop_requested() || watch->trace->updateThread != GetCurrentThreadId() ||
        watch->trace->attachmentsPublished) {
        return;
    }

    watch->trace->attachmentsPublished = true;
    watch->trace->attachmentAlias.store(alias.hash);
    watch->trace->attachments.store(std::make_shared<decltype(attachments)>(std::move(attachments)));
    published = true;
}

// [Temporary, Entity/Extract] Claim only after REDscript verifies the private main group.
void TakeAttachments(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                     const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::CName alias;
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &alias);
    ++frame->code;
    const auto watch = Queue().watch.load();

    if (!result) {
        return;
    }

    auto& attachments = *static_cast<RED4ext::Handle<RED4ext::IScriptable>*>(result);
    attachments.Reset();

    if (!watch || !watch->trace || watch->assembly != generation ||
        watch->session.stop_requested() || watch->trace->attachmentAlias.load() != alias.hash) {
        return;
    }

    if (auto prepared = watch->trace->attachments.exchange(nullptr)) {
        attachments = std::move(*prepared);
    }
}

// [Temporary, ThreadSafe] W1 shares the assembly sequence without running ATS8 prediction.
void WardrobeWatch(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                   const RED4ext::rtti::IType*)
{
    ++frame->code;

    if (result) {
        const auto watch = Queue().watch.load();
        *static_cast<std::uint64_t*>(result) =
            watch && watch->wardrobe && !watch->session.stop_requested() ? watch->assembly : 0;
    }
}

// [Temporary, VerifiedEngineContext] Only inspect declarations on arm. Native calls may bypass
// script.
void LogWardrobeSignatures(spdlog::logger& sink)
{
    auto* rtti = RED4ext::CRTTISystem::Get();

    for (const auto* name : {"gameTransactionSystem", "gameITransactionSystem", "EquipmentSystem",
                             "EquipmentSystemPlayerData", "EquipmentBaseTransition",
                             "EquipCycleInitEvents", "gameuiInGameMenuGameController"}) {
        const auto* type = rtti ? rtti->GetClass(RED4ext::CName(name)) : nullptr;
        sink.info("[Temporary] [W1] class={} found={}", name, type != nullptr);

        if (!type) {
            continue;
        }

        const auto inspect = [&](const RED4ext::CBaseFunction* method) {
            if (!method) {
                return;
            }

            constexpr std::string_view names[] = {"AddItemToSlot",
                                                  "OnItemAddedToEquipmentSlot",
                                                  "ClearAttachmentAppearance",
                                                  "RemoveItemFromSlot",
                                                  "ChangeItemToSlot",
                                                  "ChangeItemAppearanceByItemID",
                                                  "ChangeItemAppearanceByName",
                                                  "ResetItemAppearance",
                                                  "PrefetchItemAppearance",
                                                  "GetItemAppearance",
                                                  "GetVisualTagsByItemID",
                                                  "GetItemData",
                                                  "GetItemInSlot",
                                                  "GetActiveItemInSlot",
                                                  "EquipActiveItemInSlot",
                                                  "SetActiveItemInSlot",
                                                  "EquipItem",
                                                  "EquipVisuals",
                                                  "EquipWardrobeSet",
                                                  "ChangeAppearanceToItem",
                                                  "GetSlotOverridenVisualItem",
                                                  "DrawItem",
                                                  "SetSlotActiveItem",
                                                  "GetSlotActiveItem",
                                                  "Debug_FillESSlotData",
                                                  "IsItemOfCategory",
                                                  "SetRightHandItemParam",
                                                  "OnPuppetReady",
                                                  "OnEquipmentChanged",
                                                  "ShouldSlotBeHidden",
                                                  "OnEnter",
                                                  "SetAnimWrapperBasedOnItemFriendlyName",
                                                  "CreatePreviewItemID"};
            const auto* shortName = method->shortName.ToString();

            if (!shortName || std::ranges::find(names, shortName) == std::end(names)) {
                return;
            }

            const auto text = [](RED4ext::CName key) {
                const auto* value = key.ToString();
                return value ? value : "?";
            };
            std::string args;

            for (const auto* param : method->params) {
                if (!param || !param->type) {
                    args += " [?]";
                    continue;
                }

                args += std::format(" [{}{}{}={} bytes={}]", param->flags.isOptional ? "opt " : "",
                                    param->flags.isOut ? "out " : "", text(param->name),
                                    text(param->type->GetName()), param->type->GetSize());
            }

            const auto* result = method->returnType ? method->returnType->type : nullptr;
            sink.info(
                "[Temporary] [W1] class={} full={} native={} static={} args={} return={} bytes={}",
                name, text(method->fullName), method->flags.isNative != 0,
                method->flags.isStatic != 0, args, result ? text(result->GetName()) : "Void",
                result ? result->GetSize() : 0);
        };

        for (const auto* method : type->funcs) {
            inspect(method);
        }

        for (const auto* method : type->staticFuncs) {
            inspect(method);
        }
    }
}

// [Temporary, VerifiedEngineContext] Called inside the ATS7 transaction read, before its end mark.
void PredictAppearance(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                       const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::TweakDBID root{}, record{};
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &root);
    RED4ext::GetParameter(frame, &record);
    ++frame->code;
    const auto watch = Queue().watch.load();

    if (!result || !watch || watch->wardrobe || !watch->trace || generation != watch->assembly ||
        watch->session.stop_requested() || watch->trace->updateThread != GetCurrentThreadId()) {
        return;
    }

    auto& trace = *watch->trace;
    auto* weapon = trace.Include(root);
    auto* entry = trace.Include(record);
    auto& output = *static_cast<RED4ext::CString*>(result);

    if (!entry || !entry->visible || !entry->publication->source) {
        const auto reason = !entry ? "limit" : entry->visible ? "failed" : "cold";
        output = RED4ext::CString(std::format(" forecast={} recordID={}", reason, record.value));
        return;
    }

    RED4ext::CName rootName{};

    if (weapon && weapon != entry && weapon->visible && weapon->publication->source) {
        rootName = IronFixer::PredictDefinition(*weapon->publication->source).name;
    }

    const auto& source = *entry->publication->source;
    const auto prediction = IronFixer::PredictDefinition(source, rootName);
    const auto* name = prediction.name.ToString();
    output = RED4ext::CString(std::format(" forecast={} recordID={} provider={} predicted={} "
                                          "hash={} basis={} matches={} definitions={}",
                                          prediction.name.IsNone() ? "unresolved" : "candidate",
                                          record.value, source.catalogue.provider.hash,
                                          name ? name : "?", prediction.name.hash,
                                          static_cast<unsigned>(prediction.basis),
                                          prediction.matches, source.catalogue.definitions.size()));
}

// [Temporary, ThreadSafe] Preserve each stage even when multiple choices share one ItemID.
void QueueChoice(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                 const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    PendingChoice choice;
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &choice.mark);
    RED4ext::GetParameter(frame, &choice.owner);
    RED4ext::GetParameter(frame, &choice.item);
    RED4ext::GetParameter(frame, &choice.part);
    ++frame->code;

    if (!result) {
        return;
    }

    auto& queued = *static_cast<bool*>(result);
    queued = false;
    const auto watch = Queue().watch.load();

    if (!choice.mark || !watch || !watch->trace || watch->trace->lifecycleOnly ||
        generation != watch->assembly || watch->session.stop_requested()) {
        return;
    }

    auto& trace = *watch->trace;
    std::unique_lock lock(trace.mutex, std::try_to_lock);

    if (!lock || trace.choiceCount == trace.choices.size()) {
        ++trace.dropped;
        return;
    }

    trace.choices[trace.choiceCount++] = std::move(choice);
    trace.pending = true;
    queued = true;
}

// [Temporary, ThreadSafe] Scripted equipment choices can arrive outside the update context.
void RequestContext(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                    const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::GetParameter(frame, &generation);
    ++frame->code;

    if (result) {
        const auto watch = Queue().watch.load();
        *static_cast<bool*>(result) = watch && watch->trace && generation == watch->assembly &&
                                      !watch->session.stop_requested() &&
                                      GetCurrentThreadId() == watch->trace->updateThread;
    }
}

// Equality hint within one assembly only. Allocator reuse can repeat a token after destruction.
void ObjectToken(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                 const RED4ext::rtti::IType*)
{
    RED4ext::Handle<RED4ext::IScriptable> instance;
    RED4ext::GetParameter(frame, &instance);
    ++frame->code;

    if (result) {
        *static_cast<std::uint64_t*>(result) =
            instance ? std::hash<const void*>{}(instance.GetPtr()) : 0;
    }
}

// [Temporary, Codeware callback] Compare the owner with ObjectToken without following
// a potentially unfinished entity. Each component carries its own provenance.
void ComponentOrigin(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                     const RED4ext::rtti::IType*)
{
    RED4ext::Handle<RED4ext::ent::IComponent> component;
    RED4ext::GetParameter(frame, &component);
    ++frame->code;

    if (!result || !component) {
        return;
    }

    const auto owner = component->owner ? std::hash<const void*>{}(component->owner) : 0;
    *static_cast<RED4ext::CString*>(result) = RED4ext::CString(std::format(
        " origin={}/{}/{}", owner, component->appearancePath.hash, component->appearanceName.hash));
}

// [Temporary, Codeware callback] Only inspect the entity supplied by this event.
void AssemblyTags(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                  const RED4ext::rtti::IType*)
{
    RED4ext::Handle<RED4ext::ent::Entity> entity;
    RED4ext::GetParameter(frame, &entity);
    ++frame->code;

    if (!result || !entity) {
        return;
    }

    auto text = std::format(" appearanceHash={} tags=", entity->appearanceName.hash);

    for (const auto tag : entity->visualTags.tags) {
        text += std::to_string(tag.hash) + ",";
    }

    *static_cast<RED4ext::CString*>(result) = RED4ext::CString(text);
}

// [Temporary] Called from concurrent Codeware callbacks. Anonymous extracts wake every
// open candidate. Their eventual owner is established separately from component evidence.
void AssemblyMark(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                  const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::EntityID entity{};
    std::uint64_t object{};
    RED4ext::CName phase;
    RED4ext::WeakHandle<RED4ext::IScriptable> initialized;
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &entity);
    RED4ext::GetParameter(frame, &object);
    RED4ext::GetParameter(frame, &phase);
    RED4ext::GetParameter(frame, &initialized);
    ++frame->code;
    const auto watch = Queue().watch.load();

    if (result) {
        *static_cast<std::uint64_t*>(result) = 0;
    }

    if (!watch || !watch->trace || generation != watch->assembly ||
        watch->session.stop_requested()) {
        return;
    }

    auto& trace = *watch->trace;
    const auto mark = ++trace.sequence;

    // [Temporary] Bound W1 even if another mod repeatedly asks for visual items.
    if (watch->wardrobe && mark > 4096) {
        auto expected = watch;

        if (Queue().watch.compare_exchange_strong(expected, nullptr)) {
            if (const auto sink = watch->sink.lock()) {
                sink->warn("[Temporary] [W1] watch={} mark limit reached, disarmed", generation);
            }
        }

        return;
    }

    if (result) {
        *static_cast<std::uint64_t*>(result) = mark;
    }

    // [Temporary] W2h. Never re-enter transactions from a slot or install callback.
    if (trace.lifecycleOnly) {
        if (phase == RED4ext::CName("Slot") || phase == RED4ext::CName("Choice")) {
            trace.pending = true;
        }

        return;
    }

    const bool custom = phase == RED4ext::CName("Custom");
    const bool initialize = phase == RED4ext::CName("Initialize");
    const bool complete = phase == RED4ext::CName("Reassemble");

    if (!custom && (!entity.hash || !object ||
                    (!initialize && !complete && phase != RED4ext::CName("Attach") &&
                     phase != RED4ext::CName("AfterAttach")))) {
        return;
    }

    std::unique_lock lock(trace.mutex, std::try_to_lock);

    if (!lock) {
        ++trace.dropped;
        return;
    }

    if (custom) {
        for (auto& sample : trace.samples) {
            if (sample.open) {
                sample.trigger = mark;
                trace.pending = true;
            }
        }

        return;
    }

    auto slot = std::ranges::find_if(trace.samples, [&](const auto& sample) {
        return sample.entity.hash == entity.hash && sample.object == object;
    });

    if (slot == trace.samples.end()) {
        slot = std::ranges::find(trace.samples, 0, &AssemblySample::object);
    }

    if (slot == trace.samples.end()) {
        ++trace.dropped;
        return;
    }

    if (initialize) {
        slot->initialized.Swap(initialized);
        slot->initializedAt = mark;
    }

    slot->entity = entity;
    slot->object = object;
    slot->trigger = mark;
    slot->open = initialize || (slot->open && !complete);
    trace.pending = true;
}

// [Temporary] W2n. Only the synchronous outer paperdoll callback can supply the donor.
// Nested notifications mask it. A new generation cannot inherit a prior thread's scope.
struct PaperdollScope {
    std::uint64_t generation{};
    std::uint64_t entry{};
    unsigned depth{};
    bool eligible{};
};

thread_local PaperdollScope paperdoll;

void SetPaperdollScope(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                       const RED4ext::rtti::IType*)
{
    std::uint64_t generation{}, entry{};
    bool enter{}, eligible{};
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &entry);
    RED4ext::GetParameter(frame, &enter);
    RED4ext::GetParameter(frame, &eligible);
    ++frame->code;

    if (enter) {
        if (paperdoll.generation != generation || !paperdoll.depth) {
            paperdoll = {generation, entry, 1, eligible};
        } else {
            ++paperdoll.depth;
        }
    } else if (paperdoll.generation == generation && paperdoll.depth) {
        if (entry == paperdoll.entry || --paperdoll.depth == 0) {
            paperdoll = {};
        }
    }
}

// [Temporary, ThreadSafe] Value-only callback. Never query equipment on this thread.
void SelectPreviewItem(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                       const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::ItemID original{};
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &original);
    ++frame->code;

    if (!result) {
        return;
    }

    auto& selected = *static_cast<RED4ext::ItemID*>(result);
    selected = original;

    if (paperdoll.generation != generation || paperdoll.depth != 1 || !paperdoll.eligible) {
        return;
    }

    paperdoll.eligible = false;
    const auto watch = Queue().watch.load();

    if (!watch || watch->assembly != generation || !watch->trace || !watch->trace->selection ||
        watch->session.stop_requested()) {
        return;
    }

    auto& trace = *watch->trace;
    const auto& choice = *trace.selection;

    if (!IronFixer::ExactItemIDEqual(original, choice.target) || trace.selected.exchange(true)) {
        return;
    }

    selected = choice.donor;

    if (const auto sink = watch->sink.lock()) {
        sink->info("[Temporary] [W2n] watch={} mark={} thread={} paperdoll={} "
                   "original={}/{}/{}/{}/{} selected={}/{}/{}/{}/{}",
                   generation, ++trace.sequence, GetCurrentThreadId(), paperdoll.entry,
                   original.tdbid.value, original.rngSeed, original.uniqueCounter,
                   original.structure, original.flags, selected.tdbid.value, selected.rngSeed,
                   selected.uniqueCounter, selected.structure, selected.flags);
    }
}

// [Temporary] Only the verified update may publish a W3b choice. One per watch.
void ArmRegistration(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                     const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    WorldRegistration choice{};
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &choice.owner);
    RED4ext::GetParameter(frame, &choice.target);
    RED4ext::GetParameter(frame, &choice.donor);
    ++frame->code;
    const auto watch = Queue().watch.load();

    if (!result) {
        return;
    }

    auto& accepted = *static_cast<bool*>(result);
    accepted = false;

    if (!watch || !watch->path || watch->assembly != generation || !watch->trace ||
        !watch->trace->lifecycleOnly || watch->trace->selection ||
        watch->session.stop_requested() || watch->trace->updateThread != GetCurrentThreadId() ||
        !choice.owner || choice.target.flags || choice.donor.flags ||
        choice.target.tdbid != RED4ext::TweakDBID("Items.Preset_Nue_Neon") ||
        choice.donor.tdbid != RED4ext::TweakDBID("Items.Preset_Nue_Default")) {
        return;
    }

    choice.expires = std::chrono::steady_clock::now() + std::chrono::minutes(2);
    std::shared_ptr<const WorldRegistration> empty;
    accepted = watch->trace->registration.compare_exchange_strong(
        empty, std::make_shared<const WorldRegistration>(choice));
}

// [Temporary, ThreadSafe] Called by CET before forwarding. No live owner or inventory queries.
void RegistrationAppearance(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                            const RED4ext::rtti::IType*)
{
    std::uint64_t generation{}, owner{};
    RED4ext::ItemID item{}, original{};
    RED4ext::CName garment;
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &owner);
    RED4ext::GetParameter(frame, &item);
    RED4ext::GetParameter(frame, &garment);
    RED4ext::GetParameter(frame, &original);
    ++frame->code;

    if (!result) {
        return;
    }

    auto& output = *static_cast<RED4ext::ItemID*>(result);
    output = original;
    const auto watch = Queue().watch.load();

    if (!watch || !watch->trace || generation != watch->assembly ||
        watch->session.stop_requested() || !garment.IsNone() || original.tdbid.IsValid()) {
        return;
    }

    auto& trace = *watch->trace;
    const auto choice = trace.registration.load();

    if (!choice || choice->owner != owner || !IronFixer::ExactItemIDEqual(choice->target, item) ||
        std::chrono::steady_clock::now() >= choice->expires || trace.selected.exchange(true)) {
        return;
    }

    output = choice->donor;

    if (const auto sink = watch->sink.lock()) {
        sink->info("[Temporary] [W3b] watch={} mark={} thread={} owner={} target={}/{} donor={}/{} "
                   "selected",
                   generation, ++trace.sequence, GetCurrentThreadId(), owner, item.tdbid.value,
                   item.rngSeed, output.tdbid.value, output.rngSeed);
    }
}

// [Temporary, ThreadSafe] W2h joins CET value arguments to the ATS sequence.
// Ignore stale callbacks and never resolve an owner or query transactions on this thread.
void TransactionObservation(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void* result,
                            const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::TweakDBID slot{};
    RED4ext::ItemID item{}, donor{};
    RED4ext::CName garment;
    RED4ext::CString detail;
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &slot);
    RED4ext::GetParameter(frame, &item);
    RED4ext::GetParameter(frame, &donor);
    RED4ext::GetParameter(frame, &garment);
    RED4ext::GetParameter(frame, &detail);
    ++frame->code;
    const auto watch = Queue().watch.load();

    if (!result) {
        return;
    }

    auto& accepted = *static_cast<bool*>(result);
    accepted = false;

    if (!watch || !watch->trace || !watch->trace->lifecycleOnly || generation != watch->assembly ||
        watch->session.stop_requested()) {
        return;
    }

    if (const auto sink = watch->sink.lock()) {
        auto& trace = *watch->trace;
        const auto mark = ++trace.sequence;

        if (mark > 4096) {
            return;
        }

        if (slot == RED4ext::TweakDBID("AttachmentSlots.WeaponRight")) {
            trace.pending = true;
        }

        sink->info("[Temporary] [{}] watch={} mark={} thread={} {} slot={} "
                   "item={}/{}/{}/{}/{} donor={}/{}/{}/{}/{} garmentHash={}",
                   trace.selection ? "W2n"
                   : watch->path   ? "W2h"
                                   : "W2l",
                   generation, mark, GetCurrentThreadId(), detail.c_str(), slot.value,
                   item.tdbid.value, item.rngSeed, item.uniqueCounter, item.structure, item.flags,
                   donor.tdbid.value, donor.rngSeed, donor.uniqueCounter, donor.structure,
                   donor.flags, garment.hash);
        accepted = true;
    }
}

void AssemblyEvidence(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
                      const RED4ext::rtti::IType*)
{
    std::uint64_t generation{};
    RED4ext::EntityID entity{};
    RED4ext::TweakDBID record{};
    RED4ext::ItemID item{};
    RED4ext::ItemID dataID{};
    RED4ext::CString report;
    RED4ext::GetParameter(frame, &generation);
    RED4ext::GetParameter(frame, &entity);
    RED4ext::GetParameter(frame, &record);
    RED4ext::GetParameter(frame, &item);
    RED4ext::GetParameter(frame, &dataID);
    RED4ext::GetParameter(frame, &report);
    ++frame->code;
    const auto watch = Queue().watch.load();

    if (!watch || !generation || watch->assembly != generation || watch->session.stop_requested()) {
        return;
    }

    if (const auto sink = watch->sink.lock()) {
        sink->info("[Temporary] [ATS] watch={} thread={} entity={} record={} seed={} counter={} "
                   "structure={} flags={} dataRecord={} dataSeed={} dataCounter={} "
                   "dataStructure={} dataFlags={} {}",
                   generation, GetCurrentThreadId(), entity.hash, record.value, item.rngSeed,
                   item.uniqueCounter, item.structure, item.flags, dataID.tdbid.value,
                   dataID.rngSeed, dataID.uniqueCounter, dataID.structure, dataID.flags,
                   report.c_str());
    }
}

void ExtractionEvidence(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*,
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
            sink->info("[Temporary] [EAC] entity={}; template={}; "
                       "copied={}; {}",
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

    auto* generation = RED4ext::CGlobalFunction::Create("SkinShakerAssemblyWatch",
                                                        "SkinShakerAssemblyWatch", &AssemblyWatch);
    generation->flags.isNative = true;
    generation->flags.isStatic = true;
    generation->SetReturnType("Uint64");
    rtti->RegisterFunction(generation);

    auto* wardrobe = RED4ext::CGlobalFunction::Create("SkinShakerWardrobeWatch",
                                                      "SkinShakerWardrobeWatch", &WardrobeWatch);
    wardrobe->flags.isNative = true;
    wardrobe->flags.isStatic = true;
    wardrobe->SetReturnType("Uint64");
    rtti->RegisterFunction(wardrobe);

    auto* predict = RED4ext::CGlobalFunction::Create(
        "SkinShakerPredictAppearance", "SkinShakerPredictAppearance", &PredictAppearance);
    predict->flags.isNative = true;
    predict->flags.isStatic = true;
    predict->AddParam("Uint64", "generation");
    predict->AddParam("TweakDBID", "root");
    predict->AddParam("TweakDBID", "record");
    predict->SetReturnType("String");
    rtti->RegisterFunction(predict);

    auto* choice = RED4ext::CGlobalFunction::Create("SkinShakerQueueChoice",
                                                    "SkinShakerQueueChoice", &QueueChoice);
    choice->flags.isNative = true;
    choice->flags.isStatic = true;
    choice->AddParam("Uint64", "generation");
    choice->AddParam("Uint64", "mark");

    if (choice->AddParam("whandle:IScriptable", "owner")) {
        choice->AddParam("gameItemID", "item");
        choice->AddParam("gameItemID", "part");
        choice->SetReturnType("Bool");
        rtti->RegisterFunction(choice);
    }

    auto* request = RED4ext::CGlobalFunction::Create("SkinShakerRequestContext",
                                                     "SkinShakerRequestContext", &RequestContext);
    request->flags.isNative = true;
    request->flags.isStatic = true;
    request->AddParam("Uint64", "generation");
    request->SetReturnType("Bool");
    rtti->RegisterFunction(request);

    auto* scope = RED4ext::CGlobalFunction::Create("SkinShakerPaperdollScope",
                                                   "SkinShakerPaperdollScope", &SetPaperdollScope);
    scope->flags.isNative = true;
    scope->flags.isStatic = true;
    scope->AddParam("Uint64", "generation");
    scope->AddParam("Uint64", "entry");
    scope->AddParam("Bool", "enter");
    scope->AddParam("Bool", "eligible");
    rtti->RegisterFunction(scope);

    auto* selectPreview = RED4ext::CGlobalFunction::Create(
        "SkinShakerSelectPreviewItem", "SkinShakerSelectPreviewItem", &SelectPreviewItem);
    selectPreview->flags.isNative = true;
    selectPreview->flags.isStatic = true;
    selectPreview->AddParam("Uint64", "generation");
    selectPreview->AddParam("gameItemID", "original");
    selectPreview->SetReturnType("gameItemID");
    rtti->RegisterFunction(selectPreview);

    auto* arm = RED4ext::CGlobalFunction::Create("SkinShakerArmRegistration",
                                                 "SkinShakerArmRegistration", &ArmRegistration);
    arm->flags.isNative = true;
    arm->flags.isStatic = true;
    arm->AddParam("Uint64", "generation");
    arm->AddParam("Uint64", "owner");
    arm->AddParam("gameItemID", "target");
    arm->AddParam("gameItemID", "donor");
    arm->SetReturnType("Bool");
    rtti->RegisterFunction(arm);

    auto* registration = RED4ext::CGlobalFunction::Create("SkinShakerRegistrationAppearance",
                                                          "SkinShakerRegistrationAppearance",
                                                          &RegistrationAppearance);
    registration->flags.isNative = true;
    registration->flags.isStatic = true;
    registration->AddParam("Uint64", "generation");
    registration->AddParam("Uint64", "owner");
    registration->AddParam("gameItemID", "item");
    registration->AddParam("CName", "garment");
    registration->AddParam("gameItemID", "original");
    registration->SetReturnType("gameItemID");
    rtti->RegisterFunction(registration);

    auto* observation = RED4ext::CGlobalFunction::Create("SkinShakerTransactionObservation",
                                                         "SkinShakerTransactionObservation",
                                                         &TransactionObservation);
    observation->flags.isNative = true;
    observation->flags.isStatic = true;
    observation->AddParam("Uint64", "generation");
    observation->AddParam("TweakDBID", "slot");
    observation->AddParam("gameItemID", "item");
    observation->AddParam("gameItemID", "donor");
    observation->AddParam("CName", "garment");
    observation->AddParam("String", "detail");
    observation->SetReturnType("Bool");
    rtti->RegisterFunction(observation);

    auto* token = RED4ext::CGlobalFunction::Create("SkinShakerObjectToken", "SkinShakerObjectToken",
                                                   &ObjectToken);
    token->flags.isNative = true;
    token->flags.isStatic = true;
    token->AddParam("handle:IScriptable", "instance");
    token->SetReturnType("Uint64");
    rtti->RegisterFunction(token);

    auto* origin = RED4ext::CGlobalFunction::Create("SkinShakerComponentOrigin",
                                                    "SkinShakerComponentOrigin", &ComponentOrigin);
    origin->flags.isNative = true;
    origin->flags.isStatic = true;
    origin->AddParam("handle:entIComponent", "component");
    origin->SetReturnType("String");
    rtti->RegisterFunction(origin);

    auto* tags = RED4ext::CGlobalFunction::Create("SkinShakerAssemblyTags",
                                                  "SkinShakerAssemblyTags", &AssemblyTags);
    tags->flags.isNative = true;
    tags->flags.isStatic = true;
    tags->AddParam("handle:entEntity", "entity");
    tags->SetReturnType("String");
    rtti->RegisterFunction(tags);

    auto* mark = RED4ext::CGlobalFunction::Create("SkinShakerAssemblyMark",
                                                  "SkinShakerAssemblyMark", &AssemblyMark);
    mark->flags.isNative = true;
    mark->flags.isStatic = true;
    mark->AddParam("Uint64", "generation");
    mark->AddParam("entEntityID", "entity");
    mark->AddParam("Uint64", "object");
    mark->AddParam("CName", "phase");

    if (mark->AddParam("whandle:IScriptable", "initialized")) {
        mark->SetReturnType("Uint64");
        rtti->RegisterFunction(mark);
    }

    auto* publish = RED4ext::CGlobalFunction::Create(
        "SkinShakerPublishAttachments", "SkinShakerPublishAttachments", &PublishAttachments);
    publish->flags.isNative = true;
    publish->flags.isStatic = true;
    publish->AddParam("Uint64", "generation");
    publish->AddParam("CName", "alias");
    publish->AddParam("handle:IScriptable", "attachments");
    publish->SetReturnType("Bool");
    rtti->RegisterFunction(publish);

    auto* take = RED4ext::CGlobalFunction::Create(
        "SkinShakerTakeAttachments", "SkinShakerTakeAttachments", &TakeAttachments);
    take->flags.isNative = true;
    take->flags.isStatic = true;
    take->AddParam("Uint64", "generation");
    take->AddParam("CName", "alias");
    take->SetReturnType("handle:IScriptable");
    rtti->RegisterFunction(take);

    auto* assembly = RED4ext::CGlobalFunction::Create(
        "SkinShakerAssemblyEvidence", "SkinShakerAssemblyEvidence", &AssemblyEvidence);
    assembly->flags.isNative = true;
    assembly->flags.isStatic = true;
    assembly->AddParam("Uint64", "generation");
    assembly->AddParam("entEntityID", "entity");
    assembly->AddParam("TweakDBID", "record");
    assembly->AddParam("gameItemID", "item");
    assembly->AddParam("gameItemID", "dataID");
    assembly->AddParam("String", "report");
    rtti->RegisterFunction(assembly);

    auto* report = RED4ext::CGlobalFunction::Create(
        "SkinShakerExtractionEvidence", "SkinShakerExtractionEvidence", &ExtractionEvidence);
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
        std::pair{"Equipment/RightUnequipped", RightHandUnequipped},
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

// [Temporary, VerifiedEngineContext] Each owner read gets its own sequence interval.
// Marks inside that interval overlap the read, so the slot cannot be attributed to one callback.
void TraceRightSlot(const TemplateWatch& watch, spdlog::logger& sink,
                    IronFixer::ItemOwnerContext context)
{
    auto& trace = *watch.trace;
    const auto begin = ++trace.sequence;
    const auto slots = IronFixer::ReadAttachedSlots(context, watch.session);
    const auto end = ++trace.sequence;
    const auto label = context == IronFixer::ItemOwnerContext::World ? "world" : "preview";
    const auto prefix = std::format("[Temporary] [{}] watch={} sample={} {} begin={} end={}",
                                    trace.selection ? "W2n"
                                    : watch.path    ? "W2k"
                                                    : "W2l",
                                    watch.assembly, trace.slotSample, label, begin, end);

    if (const auto* failure = std::get_if<IronFixer::LiveAssemblyFailure>(&slots)) {
        sink.info("{} slotsError={}", prefix, static_cast<unsigned>(failure->error));
        return;
    }

    const auto& [owner, rows] = std::get<IronFixer::AttachedSlots>(slots);
    const RED4ext::TweakDBID right("AttachmentSlots.WeaponRight");
    const auto id = [](const RED4ext::ItemID& item) {
        return std::format("{}/{}/{}/{}/{}", item.tdbid.value, item.rngSeed, item.uniqueCounter,
                           item.structure, item.flags);
    };
    bool found = false;

    for (const auto& row : rows) {
        if (row.slot != right) {
            continue;
        }

        found = true;
        sink.info("{} owner={} entity={} object={} spawning={} active={} previous={} appearance={}",
                  prefix, owner.hash, row.entity.hash, row.objectItem ? id(*row.objectItem) : "n/a",
                  id(row.spawning), id(row.active), id(row.previous), id(row.appearance));
    }

    if (!found) {
        sink.info("{} owner={} rightSlotMissing=true", prefix, owner.hash);
    }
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
            queue.watch.store(nullptr);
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
            logger.warn("[Temporary] [EAC] Entity/Extract registration unavailable");
            continue;
        }

        if (raw.kind == RED4ext::CName("Bridge/AssemblyUnavailable")) {
            logger.warn("[Temporary] [ATS] Incomplete lifecycle callback registration");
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

        if (event->kind == SessionEnd || event->kind == Pregame || event->kind == SessionBegin) {
            queue.watch.store(nullptr);
        }

        if (event->kind == PlayerAttached || event->kind == SessionReady) {
            BindOwner(event->epoch, TargetContext::World, logger);
        } else if (event->kind == PreviewOpened || event->kind == PreviewBindingOpportunity) {
            BindOwner(event->epoch, TargetContext::Preview, logger);
        }
    }

    if (queue.failure.load() != IngressFailure::None) {
        // Discard the remainder and close before permitting any further native work.
        queue.watch.store(nullptr);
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

void EngineNotificationBridge::WatchTemplate(
    std::uint64_t path, std::stop_token session, const std::shared_ptr<spdlog::logger>& sink,
    const IronFixer::AppearanceResolutionPipeline* pipeline,
    std::span<const IronFixer::LogicalRecordEvidence> records, TraceMode mode,
    std::optional<PreviewSelection> selection)
{
    const bool lifecycle = mode == TraceMode::Lifecycle || mode == TraceMode::Fitted;
    const bool wardrobe = mode == TraceMode::Wardrobe || lifecycle;
    static std::atomic_uint64_t serial{};
    auto trace = pipeline ? std::make_shared<AssemblyTrace>(*pipeline) : nullptr;

    if (wardrobe && sink && path && mode != TraceMode::Fitted) {
        LogWardrobeSignatures(*sink);
    }

    if (trace && lifecycle) {
        trace->selection = selection;
        trace->lifecycleOnly = true;
        trace->pending = true;
    }

    if (trace && mode == TraceMode::Forecast) {
        for (const auto& record : records) {
            trace->Include(record.recordID);
        }

        trace->pending = true;
    }

    Queue().watch.store(path || (trace && trace->lifecycleOnly)
                            ? std::make_shared<TemplateWatch>(path, std::move(session), sink,
                                                              trace ? ++serial : 0, trace, wardrobe)
                            : nullptr);
}

std::optional<bool> EngineNotificationBridge::PreviewSelected(const std::stop_token& session)
{
    const auto watch = Queue().watch.load();

    if (!watch || !watch->trace || !watch->trace->selection || watch->session != session ||
        session.stop_requested()) {
        return {};
    }

    return watch->trace->selected.load();
}

std::uint64_t EngineNotificationBridge::MarkWeaponSelection(const std::stop_token& session)
{
    const auto watch = Queue().watch.load();

    if (!watch || !watch->trace || watch->trace->selection || !watch->trace->lifecycleOnly ||
        watch->session != session || session.stop_requested() ||
        watch->trace->updateThread != GetCurrentThreadId()) {
        return 0;
    }

    if (const auto sink = watch->sink.lock()) {
        const auto mark = ++watch->trace->sequence;
        ++watch->trace->slotSample;
        sink->info("[Temporary] [W2l] watch={} checkpoint={} sample={}", watch->assembly, mark,
                   watch->trace->slotSample);
        TraceRightSlot(*watch, *sink, IronFixer::ItemOwnerContext::World);

        if (!session.stop_requested()) {
            TraceRightSlot(*watch, *sink, IronFixer::ItemOwnerContext::InventoryPreview);
        }

        return mark;
    }

    return 0;
}

const char* EngineNotificationBridge::RegistrationStatus(const std::stop_token& session)
{
    const auto watch = Queue().watch.load();

    if (!watch || !watch->trace || watch->session != session || session.stop_requested()) {
        return "inactive";
    }

    const auto choice = watch->trace->registration.load();

    if (!choice) {
        return "control";
    }

    if (watch->trace->selected.load()) {
        return "selected";
    }

    return std::chrono::steady_clock::now() >= choice->expires ? "expired" : "waiting";
}

std::int32_t EngineNotificationBridge::ReadSample(Sample kind, std::uint64_t sample)
{
    const auto watch = Queue().watch.load();

    if (!watch || !watch->wardrobe || !watch->trace || watch->session.stop_requested() ||
        watch->trace->updateThread != GetCurrentThreadId()) {
        return -1;
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    const char* name = kind == Sample::WorldComponents   ? "SkinShakerWorldComponents"
                       : kind == Sample::PreviewComponents ? "SkinShakerPreviewComponents"
                       : kind == Sample::WorldRegistration ? "SkinShakerWorldRegistration"
                       : kind == Sample::WorldSelection    ? "SkinShakerWorldSelection"
                       : kind == Sample::WeaponStats       ? "SkinShakerWeaponStats"
                                                           : "SkinShakerWardrobeSets";
    auto* method =
        rtti ? rtti->GetFunction(RED4ext::CName(fmt::format("{};Uint64", name).c_str())) : nullptr;

    if (!method && rtti) {
        method = rtti->GetFunction(RED4ext::CName(name));
    }

    if (!method || method->params.Size() != 1 || !method->params[0] ||
        method->params[0]->type != rtti->GetType("Uint64") || !method->returnType ||
        method->returnType->type != rtti->GetType("Int32")) {
        return -3;
    }

    std::int32_t result = -4;
    return RED4ext::ExecuteGlobalFunction(method->fullName, &result, sample) ? result : -4;
}

void EngineNotificationBridge::SampleAssemblies(ExecutionHost& host)
{
    const auto watch = Queue().watch.load();

    if (!watch || !watch->trace || watch->session.stop_requested()) {
        return;
    }

    auto& trace = *watch->trace;

    if (GetCurrentThreadId() != trace.updateThread) {
        return;
    }

    if (trace.lifecycleOnly) {
        // [Temporary] W2h. Coalesce callback bursts and stop after eight quiet updates.
        if (trace.pending.exchange(false)) {
            trace.remainingUpdates = 8;
        }

        if (trace.remainingUpdates == 0) {
            return;
        }

        --trace.remainingUpdates;

        if (const auto sink = watch->sink.lock()) {
            ++trace.slotSample;
            TraceRightSlot(*watch, *sink, IronFixer::ItemOwnerContext::World);

            if (!watch->session.stop_requested()) {
                TraceRightSlot(*watch, *sink, IronFixer::ItemOwnerContext::InventoryPreview);
            }
        }

        return;
    }

    if (!trace.pending && !trace.dropped) {
        return;
    }

    const auto sink = watch->sink.lock();

    if (!sink) {
        return;
    }

    decltype(trace.choices) choices{};
    std::size_t choiceCount{};
    decltype(trace.samples) batch{};
    {
        std::unique_lock lock(trace.mutex, std::try_to_lock);

        if (!lock) {
            return;
        }

        trace.pending = false;
        choiceCount = std::exchange(trace.choiceCount, 0);

        for (std::size_t index = 0; index < choiceCount; ++index) {
            choices[index] = std::move(trace.choices[index]);
        }

        for (std::size_t index = 0; index < batch.size(); ++index) {
            auto& sample = trace.samples[index];

            if (!sample.trigger) {
                continue;
            }

            // Transfer terminal references to the local batch for release outside the lock.
            if (sample.open) {
                batch[index] = sample;
                sample.trigger = 0;
            } else {
                batch[index] = std::exchange(sample, AssemblySample{});
            }
        }
    }

    if (const auto dropped = trace.dropped.exchange(0)) {
        sink->warn("[Temporary] [ATS8] watch={} dropped={} incomplete trace", watch->assembly,
                   dropped);
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    auto* function = rtti ? rtti->GetFunction("SkinShakerSampleAssembly") : nullptr;

    if (!function && rtti) {
        function =
            rtti->GetFunction("SkinShakerSampleAssembly;Uint64EntityIDUint64Uint64IScriptable");
    }

    const auto* number = rtti ? rtti->GetType("Uint64") : nullptr;
    const auto* scriptHandle = rtti ? rtti->GetType("handle:IScriptable") : nullptr;
    const bool ready = function && number && scriptHandle && function->params.Size() == 5 &&
                       function->returnType &&
                       function->returnType->type == rtti->GetType("Int32") &&
                       function->params[0]->type == number &&
                       function->params[1]->type == rtti->GetType("entEntityID") &&
                       function->params[2]->type == number && function->params[3]->type == number &&
                       function->params[4]->type == scriptHandle;

    for (std::size_t index = 0; index < trace.submitted; ++index) {
        auto& entry = trace.records[index];

        if (!entry.visible && entry.publication->finished.load()) {
            entry.visible = true;
            sink->info("[Temporary] [ATS8] watch={} catalogue={} ready={}", watch->assembly,
                       entry.id.value, entry.publication->source.has_value());
        }
    }

    if (choiceCount) {
        auto* resolve = rtti ? rtti->GetFunction("SkinShakerResolveChoice") : nullptr;

        if (!resolve && rtti) {
            resolve =
                rtti->GetFunction("SkinShakerResolveChoice;Uint64Uint64IScriptableItemIDItemID");
        }

        const auto* itemType = rtti ? rtti->GetType("gameItemID") : nullptr;
        const bool canResolve =
            resolve && number && scriptHandle && itemType && resolve->params.Size() == 5 &&
            resolve->returnType && resolve->returnType->type == rtti->GetType("Int32") &&
            resolve->params[0]->type == number && resolve->params[1]->type == number &&
            resolve->params[2]->type == scriptHandle && resolve->params[3]->type == itemType &&
            resolve->params[4]->type == itemType;

        for (std::size_t index = 0; index < choiceCount; ++index) {
            if (watch->session.stop_requested() || Queue().watch.load() != watch) {
                return;
            }

            auto& choice = choices[index];
            auto generation = watch->assembly;
            const auto begin = ++trace.sequence;
            auto owner = choice.owner.Lock();
            std::int32_t status = -1;
            const bool invoked =
                owner && canResolve &&
                RED4ext::ExecuteGlobalFunction(resolve->fullName, &status, generation, choice.mark,
                                               owner, choice.item, choice.part);
            const auto end = ++trace.sequence;
            sink->info("[Temporary] [ATS8] watch={} thread={} choice={} begin={} end={} "
                       "promoted={} ready={} invoked={} status={}",
                       generation, GetCurrentThreadId(), choice.mark, begin, end,
                       static_cast<bool>(owner), canResolve, invoked, status);
        }
    }

    for (auto& sample : batch) {
        if (!sample.trigger || watch->session.stop_requested() || Queue().watch.load() != watch) {
            continue;
        }

        // A successful lock protects lifetime only. Keep both reads on this verified update.
        auto generation = watch->assembly;
        auto begin = ++trace.sequence;
        auto initialized = sample.initialized.Lock();
        const bool promoted = static_cast<bool>(initialized);
        std::int32_t status = -1;
        const bool invoked = ready && RED4ext::ExecuteGlobalFunction(
                                          function->fullName, &status, generation, sample.entity,
                                          sample.object, begin, initialized);
        const auto end = ++trace.sequence;
        initialized.Reset();
        sink->info("[Temporary] [ATS8] watch={} thread={} entity={} object={} trigger={} "
                   "initializedAt={} promoted={} begin={} end={} invoked={} status={}",
                   generation, GetCurrentThreadId(), sample.entity.hash, sample.object,
                   sample.trigger, sample.initializedAt, promoted, begin, end, invoked, status);
    }
    // Cold records are eligible only on a future update. Never wait for authored metadata.
    using namespace IronFixer;

    while (trace.submitted < trace.count && !watch->session.stop_requested()) {
        auto& entry = trace.records[trace.submitted];
        entry.publication = std::make_shared<AuthoredRecord>();
        const RecordAppearanceSource recipe{
            entry.id,
            {FactoryCatalogueScope::WeaponAppearances, FactoryCatalogueScope::PartAppearances}};
        entry.operation = host.Submit(
            trace.pipeline, recipe, {},
            [publication = entry.publication, id = entry.id,
             session = watch->session](AppearanceResolutionPipeline::Outcome outcome) noexcept {
                if (session.stop_requested()) {
                    return;
                }

                if (auto* resolved = std::get_if<AppearanceResolutionResult>(&outcome)) {
                    if (auto* source = std::get_if<ResolvedAppearanceCatalogue>(resolved);
                        source && source->record && source->record->recordID == id) {
                        publication->source.emplace(std::move(*source));
                    }
                }

                publication->finished.store(true);
            });

        if (!entry.operation) {
            entry.publication->finished.store(true);
            sink->warn("[Temporary] [ATS8] catalogue admission rejected record={}", entry.id.value);
        }

        ++trace.submitted;
    }
}

void EngineNotificationBridge::Close(LifecycleCoordinator& coordinator) noexcept
{
    Queue().accepting.store(false);
    Queue().watch.store(nullptr);
    coordinator.Close();
}

} // namespace SkinShaker
