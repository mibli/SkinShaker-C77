#include "EngineNotificationProbe.hpp"

#include "ExecutionHost.hpp"

#include <ironfixer/InstalledCompositionDiscovery.hpp>
#include <ironfixer/LiveAssemblyDiscovery.hpp>
#include <ironfixer/Pipeline.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string_view>

namespace SkinShaker {
namespace {

using Clock = std::chrono::steady_clock;
using IronFixer::ItemOwnerContext;

struct Event {
    RED4ext::CName kind;
    std::int32_t epoch = 0;
    std::int32_t context = 0;
    RED4ext::EntityID owner;
    RED4ext::EntityID entity;
    RED4ext::ItemID item{};
    RED4ext::ItemID part{};
    RED4ext::TweakDBID slot;
    std::int32_t detail = 0;
    std::uint64_t sequence = 0;
    DWORD thread = 0;
    Clock::time_point received;
};

// This bridge outlives PluginState. No callbacks capture plugin pointers or native handles.
// Pinning is intentional for the diagnostic because RTTI functions have no proven unload fence.
struct Ingress {
    std::mutex mutex;
    std::array<Event, 1024> events{};
    std::size_t next = 0;
    std::size_t count = 0;
    std::atomic_uint64_t dropped{0};
    std::atomic_bool accepting{true};
    std::uint64_t sequence = 0;
};

Ingress& Queue()
{
    static auto* queue = new Ingress();
    return *queue;
}

void Notify(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*, const RED4ext::rtti::IType*)
{
    Event event{};
    RED4ext::GetParameter(frame, &event.kind);
    RED4ext::GetParameter(frame, &event.epoch);
    RED4ext::GetParameter(frame, &event.context);
    RED4ext::GetParameter(frame, &event.owner);
    RED4ext::GetParameter(frame, &event.entity);
    RED4ext::GetParameter(frame, &event.item);
    RED4ext::GetParameter(frame, &event.part);
    RED4ext::GetParameter(frame, &event.slot);
    RED4ext::GetParameter(frame, &event.detail);
    ++frame->code;
    event.thread = GetCurrentThreadId();
    event.received = Clock::now();

    auto& queue = Queue();
    if (!queue.accepting.load()) {
        return;
    }

    std::unique_lock lock(queue.mutex, std::try_to_lock);
    if (!lock || queue.count == queue.events.size()) {
        ++queue.dropped;
        return;
    }

    if (!queue.accepting.load()) {
        return;
    }

    event.sequence = ++queue.sequence;
    queue.events[(queue.next + queue.count) % queue.events.size()] = event;
    ++queue.count;
}

void RegisterTypes()
{
}

void PostRegisterTypes()
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    auto* function = RED4ext::CGlobalFunction::Create("SSENNotify", "SSENNotify", &Notify);
    function->flags.isNative = true;
    function->flags.isStatic = true;
    function->AddParam("CName", "kind");
    function->AddParam("Int32", "epoch");
    function->AddParam("Int32", "context");
    function->AddParam("entEntityID", "owner");
    function->AddParam("entEntityID", "entity");
    function->AddParam("gameItemID", "item");
    function->AddParam("gameItemID", "part");
    function->AddParam("TweakDBID", "slot");
    function->AddParam("Int32", "detail");
    rtti->RegisterFunction(function);
}

bool Is(const Event& event, const char* name)
{
    return event.kind == RED4ext::CName(name);
}

// A narrow metadata-only check for the unverified loading/scenario/native listener routes.
void LogCandidates(const std::shared_ptr<spdlog::logger>& logger)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return;
    }

    for (const auto* name :
         {"inkLoadingStateChangeCallback", "inkISystemRequestsHandler", "inkSystem",
          "inkMenuScenario", "MenuScenario_Inventory", "gameuiInventoryGameController",
          "gameIAttachmentSlotsListener", "gameAttachmentSlotsScriptCallback"}) {
        auto* type = rtti->GetClass(name);
        logger->info("[Temporary] [EN] candidate class; name={}; present={}", name,
                     type != nullptr);
        if (!type) {
            continue;
        }

        std::size_t logged = 0;
        for (auto* function : type->funcs) {
            if (!function || logged >= 24) {
                continue;
            }
            const auto* label = function->shortName.ToString();
            const std::string_view method = label ? label : "";
            if (method.find("Loading") == std::string_view::npos &&
                method.find("Scenario") == std::string_view::npos &&
                method.find("Equipp") == std::string_view::npos &&
                method.find("Refreshed") == std::string_view::npos &&
                method.find("AppearanceComplete") == std::string_view::npos &&
                method != "OnInitialize" && method != "OnUninitialize" &&
                method != "OnIntroComplete") {
                continue;
            }
            ++logged;
            logger->info(
                "[Temporary] [EN] candidate method; class={}; name={}; params={}; native={}", name,
                method, function->params.Size(), static_cast<bool>(function->flags.isNative));
        }
    }
}

struct Sample {
    Event last;
    std::uint64_t first = 0;
    ItemOwnerContext context;
    bool composition = false;
    std::optional<IronFixer::OwnedItemIdentity> explicitItem;
};

struct Observation {
    std::optional<IronFixer::LiveAssemblyResult> assembly;
    std::optional<IronFixer::InstalledCompositionResult> composition;
};

using SamplePipeline = IronFixer::Pipeline<Sample, Observation, Observation, int>;

SamplePipeline MakeSamplePipeline(const IronFixer::PostNativeTask& native)
{
    using namespace IronFixer;
    return SamplePipeline(
        {
            [native](SamplePipeline::Context& context) -> StageResult<int> {
                return context.Await<LiveAssemblyResult>(
                    MakeLiveAssemblyRequest(native, context.GetRecipe().context),
                    [](auto& resume, LiveAssemblyResult result) -> StageResult<int> {
                        resume.GetPayload().assembly = std::move(result);
                        return Advance{};
                    });
            },
            [native](SamplePipeline::Context& context) -> StageResult<int> {
                const auto& recipe = context.GetRecipe();
                if (!recipe.composition) {
                    return Advance{};
                }

                auto identity = recipe.explicitItem;
                if (!identity && context.GetPayload().assembly) {
                    const auto* read =
                        std::get_if<LiveAssemblyRead>(&*context.GetPayload().assembly);
                    const auto* assembly = read ? std::get_if<LiveAssemblySnapshot>(read) : nullptr;
                    if (assembly) {
                        identity = OwnedItemIdentity{recipe.context, assembly->identity.owner,
                                                     assembly->identity.item};
                    }
                }

                if (!identity) {
                    return Advance{};
                }

                return context.Await<InstalledCompositionResult>(
                    MakeInstalledCompositionRequest(native, *identity),
                    [](auto& resume, InstalledCompositionResult result) -> StageResult<int> {
                        resume.GetPayload().composition = std::move(result);
                        return Advance{};
                    });
            },
        },
        [](Observation&& value) { return std::move(value); });
}

void LogObservation(const std::shared_ptr<spdlog::logger>& logger, const Sample& sample,
                    SamplePipeline::Outcome outcome)
{
    const auto* observation = std::get_if<Observation>(&outcome);
    const auto sequence = sample.last.sequence;
    const auto context = sample.context == ItemOwnerContext::World ? "world" : "preview";
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - sample.last.received)
            .count();

    if (!observation) {
        logger->info("[Temporary] [EN] observation cancelled/failed; epoch={}; events={}-{}; "
                     "context={}; outcome={}",
                     sample.last.epoch, sample.first, sequence, context, outcome.index());
        return;
    }

    if (observation->assembly) {
        const auto* read = std::get_if<IronFixer::LiveAssemblyRead>(&*observation->assembly);
        const auto* assembly = read ? std::get_if<IronFixer::LiveAssemblySnapshot>(read) : nullptr;
        if (assembly) {
            const auto& id = assembly->identity;
            const auto meshes = std::ranges::count_if(assembly->components, [](const auto& entry) {
                return entry.descriptor.mesh.has_value();
            });
            const auto stamped = std::ranges::count_if(assembly->components, [](const auto& entry) {
                return entry.descriptor.mesh && entry.descriptor.appearancePath.hash &&
                       !entry.descriptor.appearanceName.IsNone();
            });
            logger->info("[Temporary] [EN] LA; epoch={}; events={}-{}; context={}; owner={}; "
                         "weapon={}; record={}; seed={}; counter={}; structure={}; flags={}; "
                         "components={}; meshes={}; stamped={}; elapsedUs={}; workerThread={}",
                         sample.last.epoch, sample.first, sequence, context, id.owner.hash,
                         id.weapon.hash, id.item.tdbid.value, id.item.rngSeed,
                         id.item.uniqueCounter, id.item.structure, id.item.flags,
                         assembly->components.size(), meshes, stamped, elapsed,
                         GetCurrentThreadId());
        } else {
            const auto* failure =
                read ? std::get_if<IronFixer::LiveAssemblyFailure>(read) : nullptr;
            logger->info("[Temporary] [EN] LA unavailable; epoch={}; events={}-{}; context={}; "
                         "code={}; elapsedUs={}",
                         sample.last.epoch, sample.first, sequence, context,
                         failure ? static_cast<int>(failure->error) : -1, elapsed);
        }
    }

    if (observation->composition) {
        const auto* read =
            std::get_if<IronFixer::InstalledCompositionRead>(&*observation->composition);
        const auto* composition =
            read ? std::get_if<IronFixer::InstalledComposition>(read) : nullptr;
        if (composition) {
            const auto& id = composition->identity;
            logger->info("[Temporary] [EN] IC; epoch={}; events={}-{}; context={}; owner={}; "
                         "record={}; seed={}; counter={}; structure={}; flags={}; parts={}",
                         sample.last.epoch, sample.first, sequence, context, id.owner.hash,
                         id.item.tdbid.value, id.item.rngSeed, id.item.uniqueCounter,
                         id.item.structure, id.item.flags, composition->parts.size());
            for (const auto& part : composition->parts) {
                logger->info("[Temporary] [EN] IC part; event={}; slot={}; record={}; seed={}; "
                             "counter={}; structure={}; flags={}",
                             sequence, part.slot.value, part.item.tdbid.value, part.item.rngSeed,
                             part.item.uniqueCounter, part.item.structure, part.item.flags);
            }
        } else {
            const auto* failure =
                read ? std::get_if<IronFixer::InstalledCompositionFailure>(read) : nullptr;
            logger->info(
                "[Temporary] [EN] IC unavailable; epoch={}; events={}-{}; context={}; code={}",
                sample.last.epoch, sample.first, sequence, context,
                failure ? static_cast<int>(failure->error) : -1);
        }
    }
}

} // namespace

struct EngineNotificationProbe::State {
    IronFixer::PostNativeTask native;
    std::shared_ptr<spdlog::logger> logger;
    std::array<std::optional<Sample>, 2> pending;
    std::array<std::optional<IronFixer::OperationHandle>, 2> operations;
    std::uint64_t dropped = 0;
    std::int32_t epoch = 0;
    bool active = false;
    DWORD nativeThread = 0;

    void Cancel()
    {
        for (auto& operation : operations) {
            operation.reset();
        }

        for (auto& sample : pending) {
            sample.reset();
        }
    }

    void Mark(std::size_t index, const Event& event, bool composition, bool explicitItem)
    {
        const auto context =
            index == 0 ? ItemOwnerContext::World : ItemOwnerContext::InventoryPreview;
        auto& sample = pending[index];
        if (!sample) {
            sample = Sample{event, event.sequence, context, false, {}};
        }

        sample->last = event;
        sample->composition |= composition;
        if (explicitItem && event.owner.hash && event.item.tdbid.value) {
            sample->explicitItem = IronFixer::OwnedItemIdentity{context, event.owner, event.item};
        }
    }
};

EngineNotificationProbe::EngineNotificationProbe() = default;
EngineNotificationProbe::~EngineNotificationProbe() = default;

bool EngineNotificationProbe::Register()
{
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(&Notify), &pinned)) {
        return false;
    }

    // Construct before callbacks can execute; no initialization in callback hot path.
    static_cast<void>(Queue());
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) {
        return false;
    }

    rtti->AddRegisterCallback(RegisterTypes);
    rtti->AddPostRegisterCallback(PostRegisterTypes);
    return true;
}

void EngineNotificationProbe::Start(IronFixer::PostNativeTask native,
                                    std::shared_ptr<spdlog::logger> logger)
{
    state = std::make_unique<State>();
    state->native = std::move(native);
    state->logger = std::move(logger);
    state->nativeThread = GetCurrentThreadId();
    LogCandidates(state->logger);
    state->logger->info(
        "[Temporary] [EN] probe started; nativeThread={}; readOnly=true; diagnostic DLL pinned; "
        "callbacks buffered before Running; world/preview right slot observations",
        state->nativeThread);
}

void EngineNotificationProbe::Update(ExecutionHost& host)
{
    if (!state) {
        return;
    }

    auto& current = *state;
    auto& queue = Queue();
    std::array<Event, 32> events{};
    std::size_t count = 0;
    {
        std::unique_lock lock(queue.mutex, std::try_to_lock);
        if (lock) {
            count = std::min(queue.count, events.size());
            for (std::size_t i = 0; i < count; ++i) {
                events[i] = queue.events[(queue.next + i) % queue.events.size()];
            }
            queue.next = (queue.next + count) % queue.events.size();
            queue.count -= count;
        }
    }

    const auto dropped = queue.dropped.load();
    if (dropped != current.dropped) {
        current.logger->warn(
            "[Temporary] [EN] ingress lost events; total={}; invalidate correlation", dropped);
        current.dropped = dropped;
        current.Cancel();
    }

    bool inspect = false;
    bool inventory = false;
    std::uint64_t inspectSequence = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& event = events[i];
        const char* label = event.kind.ToString();
        current.logger->info(
            "[Temporary] [EN] event; seq={}; kind={}; epoch={}; context={}; owner={}; entity={}; "
            "slot={}; record={}; seed={}; counter={}; structure={}; flags={}; partRecord={}; "
            "partSeed={}; partCounter={}; partStructure={}; partFlags={}; detail={}; "
            "callbackThread={}; sameNativeThread={}; receivedUs={}",
            event.sequence, label ? label : "unknown", event.epoch, event.context, event.owner.hash,
            event.entity.hash, event.slot.value, event.item.tdbid.value, event.item.rngSeed,
            event.item.uniqueCounter, event.item.structure, event.item.flags,
            event.part.tdbid.value, event.part.rngSeed, event.part.uniqueCounter,
            event.part.structure, event.part.flags, event.detail, event.thread,
            event.thread == current.nativeThread,
            std::chrono::duration_cast<std::chrono::microseconds>(event.received.time_since_epoch())
                .count());

        // Negative session/entity detail values are registration controls, not notifications.
        if (event.detail < 0) {
            continue;
        }

        if (Is(event, "Session/BeforeStart") || Is(event, "Session/Start") ||
            Is(event, "Session/Ready")) {
            if (event.epoch != current.epoch || Is(event, "Session/BeforeStart")) {
                current.Cancel();
                current.epoch = event.epoch;
            }
            current.active = (event.detail & 1) == 0;
            inspect = inventory = current.active;
            inspectSequence = event.sequence;
        } else if (Is(event, "Session/BeforeEnd") || Is(event, "Session/End")) {
            current.Cancel();
            current.active = false;
            inspect = inventory = false;
        }

        if (!current.active || event.epoch != current.epoch) {
            continue;
        }

        const std::string_view kind = label ? label : "";
        const bool session = kind.starts_with("Session/");
        const bool player = kind.starts_with("Player/") || Is(event, "Equipment/Restored");
        const bool ui = kind.starts_with("InventoryUI/") || kind.starts_with("Chooser/") ||
                        Is(event, "Menu/IsInMenu");
        const bool entity = kind.starts_with("Entity/");
        const bool slot = kind.starts_with("Slot/");
        const bool part = kind.starts_with("Inventory/Part");
        if (!(session || player || ui || entity || slot || part)) {
            continue;
        }

        if (session || player || ui || entity) {
            inspect = true;
            inventory |= session || player;
            inspectSequence = event.sequence;
        }

        if (session || player || ui) {
            current.Mark(0, event, session || player, false);
            current.Mark(1, event, session || player, false);
        } else if (event.context == 1 || event.context == 2) {
            current.Mark(static_cast<std::size_t>(event.context - 1), event, slot || part, part);
        }
    }

    // Request script-side inventory availability/listener rebind only on an event, never poll.
    if (inspect && current.active) {
        std::int32_t result = -7;
        auto* rtti = RED4ext::CRTTISystem::Get();
        auto* function = rtti ? rtti->GetFunction("SSENInspect") : nullptr;
        if (!function && rtti) {
            function = rtti->GetFunction("SSENInspect;Bool");
        }
        bool invoked = function && function->params.Size() == 1 && function->returnType &&
                       function->params[0]->type == rtti->GetType("Bool") &&
                       function->returnType->type == rtti->GetType("Int32") &&
                       RED4ext::ExecuteGlobalFunction(function->fullName, &result, inventory);
        current.logger->info("[Temporary] [EN] inspect; epoch={}; event={}; inventoryRequested={}; "
                             "invoked={}; result={}; nativeThread={}",
                             current.epoch, inspectSequence, inventory, invoked, result,
                             current.nativeThread);
    }

    for (std::size_t i = 0; i < current.pending.size(); ++i) {
        auto& operation = current.operations[i];
        auto& sample = current.pending[i];
        if (operation && !operation->IsActive()) {
            operation.reset();
        }

        if (!operation && sample) {
            const auto request = *sample;
            sample.reset();
            operation = host.Submit(MakeSamplePipeline(current.native), request, Observation{},
                                    [logger = current.logger, request](auto outcome) {
                                        LogObservation(logger, request, std::move(outcome));
                                    });
        }
    }
}

void EngineNotificationProbe::Close() noexcept
{
    Queue().accepting.store(false);
    if (state) {
        state->Cancel();
        state->logger->info("[Temporary] [EN] closed; dropped={}; session={}; active={}",
                            Queue().dropped.load(), state->epoch, state->active);
        state.reset();
    }
}

} // namespace SkinShaker
