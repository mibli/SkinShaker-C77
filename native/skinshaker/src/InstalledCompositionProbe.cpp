#include "InstalledCompositionProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/InstalledCompositionDiscovery.hpp>
#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include <algorithm>
#include <atomic>

namespace SkinShaker {
namespace {

using namespace IronFixer;
using Clock = std::chrono::steady_clock;
constexpr auto observationWindow = std::chrono::minutes(5);
constexpr auto observationInterval = std::chrono::milliseconds(500);
constexpr std::size_t partLogLimit = 12;

enum class Phase : std::uint8_t {
    FindWorld,
    World,
    FindPreview,
    Preview,
    FindReplacement,
    Previous,
    Replacement,
    InvalidItem,
    WrongOwner,
    Complete
};

const char* PhaseName(Phase phase)
{
    switch (phase) {
    case Phase::FindWorld:
        return "find-world";
    case Phase::World:
        return "world";
    case Phase::FindPreview:
        return "find-preview";
    case Phase::Preview:
        return "preview";
    case Phase::FindReplacement:
        return "find-replacement";
    case Phase::Previous:
        return "previous-world";
    case Phase::Replacement:
        return "replacement-world";
    case Phase::InvalidItem:
        return "invalid-item";
    case Phase::WrongOwner:
        return "wrong-owner";
    case Phase::Complete:
        return "complete";
    }

    return "unknown";
}

using Recipe = std::variant<ItemOwnerContext, OwnedItemIdentity>;
using Read = std::variant<LiveAssemblyResult, InstalledCompositionResult>;
using ProbePipeline = Pipeline<Recipe, std::optional<Read>, Read, NativeRequestError>;

ProbePipeline MakeObservationPipeline(PostNativeTask native)
{
    std::vector<ProbePipeline::StageType> stages;
    stages.emplace_back([native = std::move(native)](ProbePipeline::Context& context) {
        const auto& recipe = context.GetRecipe();
        if (const auto* ownerContext = std::get_if<ItemOwnerContext>(&recipe)) {
            return context.Await<LiveAssemblyResult>(
                MakeLiveAssemblyRequest(native, *ownerContext),
                [](ProbePipeline::Context& resumed,
                   LiveAssemblyResult result) -> StageResult<NativeRequestError> {
                    resumed.GetPayload() = Read{std::move(result)};
                    return Advance{};
                });
        }

        return context.Await<InstalledCompositionResult>(
            MakeInstalledCompositionRequest(native, std::get<OwnedItemIdentity>(recipe)),
            [](ProbePipeline::Context& resumed,
               InstalledCompositionResult result) -> StageResult<NativeRequestError> {
                resumed.GetPayload() = Read{std::move(result)};
                return Advance{};
            });
    });

    return {std::move(stages),
            [](std::optional<Read>&& payload) { return std::move(payload.value()); }};
}

// The probe's serialized phase transitions require these values. Fail explicitly if a
// diagnostic prerequisite was not captured rather than constructing an invented identity.
template <class Value> const Value& Require(const std::optional<Value>& value)
{
    if (!value) {
        throw std::logic_error("Missing IC probe phase prerequisite");
    }

    return *value;
}

OwnedItemIdentity OwnedIdentity(const LiveAssemblyIdentity& identity)
{
    return {identity.context, identity.owner, identity.item};
}

// Cross-context diagnostic pairing only. Contextual flags remain exact in the actual request.
bool SameSpecimen(const RED4ext::ItemID& left, const RED4ext::ItemID& right)
{
    return left.tdbid == right.tdbid && left.rngSeed == right.rngSeed &&
           left.uniqueCounter == right.uniqueCounter && left.structure == right.structure;
}

void ReportComposition(spdlog::logger& logger, Phase phase, const InstalledComposition& result)
{
    const auto& identity = result.identity;
    const auto& item = identity.item;
    logger.info("[Temporary] [IC] composition; case={}; owner={}; record={}; seed={}; counter={}; "
                "structure={}; flags={}; parts={}; workerThread={}",
                PhaseName(phase), identity.owner.hash, item.tdbid.value, item.rngSeed,
                item.uniqueCounter, item.structure, item.flags, result.parts.size(),
                GetCurrentThreadId());

    const auto count = std::min(result.parts.size(), partLogLimit);

    for (std::size_t index = 0; index < count; ++index) {
        const auto& part = result.parts[index];
        logger.info("[Temporary] [IC] part; case={}; ordinal={}; slot={}; record={}; seed={}; "
                    "counter={}; structure={}; flags={}",
                    PhaseName(phase), index, part.slot.value, part.item.tdbid.value,
                    part.item.rngSeed, part.item.uniqueCounter, part.item.structure,
                    part.item.flags);
    }

    if (result.parts.size() > count) {
        logger.info("[Temporary] [IC] omitted parts={}", result.parts.size() - count);
    }
}

bool IsVisualAssembly(const LiveAssemblySnapshot& snapshot)
{
    return std::ranges::any_of(snapshot.components, [](const auto& component) {
        return component.descriptor.mesh.has_value();
    });
}

void ReportFailure(spdlog::logger& logger, Phase phase, const InstalledCompositionFailure& failure)
{
    logger.info("[Temporary] [IC] failure; case={}; code={}; method={}; occurrence={}",
                PhaseName(phase), static_cast<unsigned>(failure.error), failure.method.hash,
                failure.occurrence ? std::to_string(*failure.occurrence) : "n/a");

    if (failure.returnedItem) {
        const auto& id = *failure.returnedItem;
        logger.info("[Temporary] [IC] returned item; record={}; seed={}; counter={}; "
                    "structure={}; flags={}",
                    id.tdbid.value, id.rngSeed, id.uniqueCounter, id.structure, id.flags);
    }
}

} // namespace

struct InstalledCompositionProbe::State {
    State(const PostNativeTask& native, std::shared_ptr<spdlog::logger> sink)
        : logger(std::move(sink)), pipeline(MakeObservationPipeline(native))
    {
    }

    std::shared_ptr<spdlog::logger> logger;
    ProbePipeline pipeline;
    std::atomic_bool ready{false};
    Phase phase = Phase::FindWorld;
    std::optional<LiveAssemblyError> unavailable;
    std::optional<OwnedItemIdentity> world;
    std::optional<OwnedItemIdentity> preview;
    std::optional<LiveAssemblyIdentity> replacement;
    std::optional<InstalledComposition> baseline;
    bool worldMatch = false;
    bool previewMatch = false;
    bool previousMatch = false;
    bool replacementMatch = false;
    bool invalidItemMatch = false;
    bool wrongOwnerMatch = false;
    bool failed = false;

    Recipe NextRecipe() const
    {
        switch (phase) {
        case Phase::FindWorld:
        case Phase::FindReplacement:
            return ItemOwnerContext::World;
        case Phase::FindPreview:
            return ItemOwnerContext::InventoryPreview;
        case Phase::World:
        case Phase::Previous:
            return Require(world);
        case Phase::Preview:
            return Require(preview);
        case Phase::Replacement:
            return OwnedIdentity(Require(replacement));
        case Phase::InvalidItem: {
            auto invalid = Require(world);
            invalid.item = {};
            return invalid;
        }
        case Phase::WrongOwner: {
            auto invalid = Require(world);
            // The observed weapon entity is nonzero and is not the selected player owner.
            invalid.owner = Require(replacement).weapon;
            return invalid;
        }
        case Phase::Complete:
            break;
        }

        throw std::logic_error("Finished IC probe has no request");
    }

    void ObserveAssembly(const LiveAssemblyResult& native)
    {
        if (const auto* error = std::get_if<NativeRequestError>(&native)) {
            logger->warn("[Temporary] [IC] assembly boundary failure; code={}",
                         static_cast<unsigned>(*error));
            failed = true;
            return;
        }

        const auto& read = std::get<LiveAssemblyRead>(native);
        if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
            if (unavailable != failure->error) {
                logger->info("[Temporary] [IC] waiting; case={}; assemblyCode={}; method={}",
                             PhaseName(phase), static_cast<unsigned>(failure->error),
                             failure->method.hash);
                unavailable = failure->error;
            }

            return;
        }

        unavailable.reset();
        const auto& assembly = std::get<LiveAssemblySnapshot>(read);
        if (!IsVisualAssembly(assembly)) {
            return;
        }

        const auto identity = OwnedIdentity(assembly.identity);
        switch (phase) {
        case Phase::FindWorld:
            world = identity;
            phase = Phase::World;
            break;
        case Phase::FindPreview:
            if (SameSpecimen(identity.item, Require(world).item)) {
                preview = identity;
                phase = Phase::Preview;
            }
            break;
        case Phase::FindReplacement:
            if (identity.owner == Require(world).owner &&
                !SameSpecimen(identity.item, Require(world).item)) {
                replacement = assembly.identity;
                phase = Phase::Previous;
                logger->info(
                    "[Temporary] [IC] replacement observed; owner={}; weapon={}; record={}; "
                    "seed={}; rereading previous exact item without slot lookup",
                    identity.owner.hash, assembly.identity.weapon.hash, identity.item.tdbid.value,
                    identity.item.rngSeed);
            }
            break;
        default:
            failed = true;
            break;
        }
    }

    void ObserveComposition(InstalledCompositionResult native)
    {
        if (const auto* error = std::get_if<NativeRequestError>(&native)) {
            logger->warn("[Temporary] [IC] composition boundary failure; code={}",
                         static_cast<unsigned>(*error));
            failed = true;
            return;
        }

        auto& read = std::get<InstalledCompositionRead>(native);
        if (const auto* failure = std::get_if<InstalledCompositionFailure>(&read)) {
            ReportFailure(*logger, phase, *failure);
            // Preview may expose a distinct item-data identity; keep remaining controls useful.
            switch (phase) {
            case Phase::Preview:
                logger->info("[Temporary] [IC] preview control did not match; continuing");
                phase = Phase::FindReplacement;
                break;
            case Phase::InvalidItem:
                invalidItemMatch = failure->error == InstalledCompositionError::InvalidItemIdentity;
                phase = Phase::WrongOwner;
                break;
            case Phase::WrongOwner:
                wrongOwnerMatch = failure->error == InstalledCompositionError::OwnerMismatch;
                phase = Phase::Complete;
                break;
            default:
                failed = true;
                break;
            }

            return;
        }

        auto& composition = std::get<InstalledComposition>(read);
        ReportComposition(*logger, phase, composition);

        switch (phase) {
        case Phase::World:
            worldMatch = composition.identity == Require(world) && !composition.parts.empty();
            baseline = std::move(composition);
            phase = Phase::FindPreview;
            logger->info("[Temporary] [IC] world captured; open inventory with the same weapon");
            break;
        case Phase::Preview:
            previewMatch = composition.identity == Require(preview) && !composition.parts.empty();
            logger->info("[Temporary] [IC] paired composition; worldParts={}; previewParts={}; "
                         "exactPartMultiset={}; rootFlags={}/{}",
                         Require(baseline).parts.size(), composition.parts.size(),
                         std::is_permutation(Require(baseline).parts.begin(),
                                             Require(baseline).parts.end(),
                                             composition.parts.begin(), composition.parts.end()),
                         Require(world).item.flags, composition.identity.item.flags);
            phase = Phase::FindReplacement;
            logger->info(
                "[Temporary] [IC] preview captured; return to world and draw a different weapon");
            break;
        case Phase::Previous:
            previousMatch =
                composition.identity == Require(world) &&
                std::is_permutation(Require(baseline).parts.begin(), Require(baseline).parts.end(),
                                    composition.parts.begin(), composition.parts.end());
            logger->info("[Temporary] [IC] previous world item; exactPartMultiset={}",
                         previousMatch);
            phase = Phase::Replacement;
            break;
        case Phase::Replacement:
            replacementMatch = composition.identity == OwnedIdentity(Require(replacement)) &&
                               !composition.parts.empty();
            phase = Phase::InvalidItem;
            break;
        case Phase::InvalidItem:
            phase = Phase::WrongOwner;
            break;
        case Phase::WrongOwner:
            phase = Phase::Complete;
            break;
        default:
            failed = true;
            break;
        }
    }

    void Observe(ProbePipeline::Outcome outcome) noexcept
    {
        try {
            auto* read = std::get_if<Read>(&outcome);
            if (!read) {
                logger->warn("[Temporary] [IC] pipeline stopped; case={}", PhaseName(phase));
                failed = true;
            } else if (const auto* assembly = std::get_if<LiveAssemblyResult>(read)) {
                ObserveAssembly(*assembly);
            } else {
                ObserveComposition(std::move(std::get<InstalledCompositionResult>(*read)));
            }

            logger->flush();
        } catch (...) {
            failed = true;
        }

        ready.store(true, std::memory_order_release);
    }

    void ReportComplete(bool deadlineReached) const
    {
        logger->info("[Temporary] [IC] probe complete; world={}; preview={}; previous={}; "
                     "replacement={}; invalidItem={}; wrongOwner={}; controlsMatch={}; "
                     "deadlineReached={}; failed={}",
                     worldMatch, previewMatch, previousMatch, replacementMatch, invalidItemMatch,
                     wrongOwnerMatch,
                     worldMatch && previewMatch && previousMatch && replacementMatch &&
                         invalidItemMatch && wrongOwnerMatch,
                     deadlineReached, failed);
    }
};

void InstalledCompositionProbe::Start(const PostNativeTask& native,
                                      const std::shared_ptr<spdlog::logger>& logger)
{
    state = std::make_shared<State>(native, logger);
    deadline = Clock::now() + observationWindow;
    nextPoll = Clock::now();
    logger->flush_on(spdlog::level::info);
    logger->info("[Temporary] [IC] probe started; nativeThread={}; readOnly=true; "
                 "world/preview/previous-world/replacement/negative controls",
                 GetCurrentThreadId());
}

void InstalledCompositionProbe::Update(ExecutionHost& host)
{
    if (!state) {
        return;
    }

    if (operation) {
        if (!state->ready.exchange(false, std::memory_order_acquire)) {
            return;
        }

        operation.reset();
    }

    const auto now = Clock::now();
    if (state->failed || state->phase == Phase::Complete || now >= deadline) {
        state->ReportComplete(now >= deadline);
        state.reset();
        return;
    }

    if (now < nextPoll) {
        return;
    }

    nextPoll = now + observationInterval;
    auto recipe = state->NextRecipe();
    operation =
        host.Submit(state->pipeline, recipe, {}, [mailbox = state](ProbePipeline::Outcome outcome) {
            mailbox->Observe(std::move(outcome));
        });

    if (!operation) {
        state->logger->warn("[Temporary] [IC] operation rejected");
        state.reset();
    }
}

void InstalledCompositionProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }

    state.reset();
}

} // namespace SkinShaker
