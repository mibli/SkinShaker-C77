#include "LiveAssemblyProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include <array>
#include <atomic>
#include <bit>
#include <map>
#include <set>
#include <tuple>

namespace SkinShaker {
namespace {

using namespace IronFixer;
using Clock = std::chrono::steady_clock;
constexpr auto observationWindow = std::chrono::minutes(5);
constexpr auto observationInterval = std::chrono::milliseconds(500);
constexpr std::size_t samplesPerContext = 2;
constexpr std::size_t groupLogLimit = 12;
constexpr std::array contexts{LiveAssemblyContext::World, LiveAssemblyContext::InventoryPreview};

using Pipeline = IronFixer::Pipeline<LiveAssemblyContext, std::optional<LiveAssemblyResult>,
                                     LiveAssemblyResult, NativeRequestError>;

const char* ContextName(LiveAssemblyContext context)
{
    return context == LiveAssemblyContext::World ? "world" : "preview";
}

Pipeline MakeObservationPipeline(PostNativeTask native)
{
    std::vector<Pipeline::StageType> stages;
    stages.emplace_back([native = std::move(native)](Pipeline::Context& context) {
        return context.Await<LiveAssemblyResult>(
            MakeLiveAssemblyRequest(native, context.GetRecipe()),
            [](Pipeline::Context& resumed,
               LiveAssemblyResult result) -> StageResult<NativeRequestError> {
                resumed.GetPayload() = std::move(result);
                return Advance{};
            });
    });
    return {std::move(stages),
            [](std::optional<LiveAssemblyResult>&& payload) { return std::move(payload.value()); }};
}

// Diagnostic observation signature only. It matches the sampled identities/stamps/materials,
// not every transform/binding or the engine's actual readiness state.
std::string Fingerprint(const LiveAssemblySnapshot& snapshot)
{
    const auto& identity = snapshot.identity;
    const auto& item = identity.item;
    std::string result =
        fmt::format("{}:{}:{}:{}:{}:{}:{}:{}:{}", identity.owner.hash, identity.weapon.hash,
                    item.tdbid.name.hash, item.tdbid.name.length, item.rngSeed, item.uniqueCounter,
                    item.structure, item.flags, snapshot.entityAppearance.hash);

    for (const auto& occurrence : snapshot.components) {
        const auto& descriptor = occurrence.descriptor;
        result += fmt::format("|{}:{}:{}:{}:{}:{}:{}:{}", occurrence.ordinal,
                              std::bit_cast<std::uint64_t>(occurrence.id),
                              static_cast<unsigned>(occurrence.ownership), descriptor.type.hash,
                              descriptor.name.hash, descriptor.appearancePath.hash,
                              descriptor.appearanceName.hash, descriptor.enabled);

        if (descriptor.mesh) {
            result += fmt::format(":{}:{}:{}", descriptor.mesh->mesh.hash,
                                  descriptor.mesh->appearance.hash, descriptor.mesh->chunkMask);
        }
    }

    return result;
}

bool ContainsMesh(const LiveAssemblySnapshot& snapshot)
{
    for (const auto& occurrence : snapshot.components) {
        if (occurrence.descriptor.mesh) {
            return true;
        }
    }

    return false;
}

void ReportSnapshot(const LiveAssemblySnapshot& snapshot, spdlog::logger& logger)
{
    const auto& identity = snapshot.identity;
    const auto& item = identity.item;
    std::map<std::pair<std::uint64_t, std::uint64_t>, std::array<std::size_t, 2>> groups;
    std::set<std::uint64_t> ids;
    std::set<std::tuple<std::uint64_t, std::uint64_t, std::uint64_t>> meshKeys;
    std::size_t meshes = 0;
    std::size_t stampedMeshes = 0;
    std::size_t placements = 0;
    std::size_t skinBindings = 0;
    std::size_t ownerMatches = 0;
    std::size_t ownerNone = 0;
    std::size_t duplicateIDs = 0;
    std::size_t repeatedMeshKeys = 0;

    for (const auto& occurrence : snapshot.components) {
        const auto& descriptor = occurrence.descriptor;
        auto& counts = groups[{descriptor.appearancePath.hash, descriptor.appearanceName.hash}];
        ++counts[0];
        placements += descriptor.placement ? 1U : 0U;
        skinBindings += descriptor.skinning ? 1U : 0U;
        ownerMatches += occurrence.ownership == ComponentOwnership::Assembly ? 1U : 0U;
        ownerNone += occurrence.ownership == ComponentOwnership::None ? 1U : 0U;
        duplicateIDs += ids.insert(std::bit_cast<std::uint64_t>(occurrence.id)).second ? 0U : 1U;

        if (descriptor.mesh) {
            ++meshes;
            ++counts[1];
            stampedMeshes +=
                !descriptor.appearancePath.IsEmpty() && !descriptor.appearanceName.IsNone() ? 1U
                                                                                            : 0U;
            repeatedMeshKeys += meshKeys.emplace(descriptor.type.hash, descriptor.name.hash,
                                                 descriptor.mesh->mesh.hash)
                                        .second
                                    ? 0U
                                    : 1U;
        }
    }

    logger.info(
        "[Temporary] [LA] snapshot; context={}; owner={}; weapon={}; record={}; "
        "seed={}; counter={}; structure={}; flags={}; template={}; appearance={}; workerThread={}",
        ContextName(identity.context), identity.owner.hash, identity.weapon.hash, item.tdbid.value,
        item.rngSeed, item.uniqueCounter, item.structure, item.flags, snapshot.entityTemplate.hash,
        snapshot.entityAppearance.hash, GetCurrentThreadId());
    logger.info("[Temporary] [LA] occurrences; components={}; meshes={}; stampedMeshes={}; "
                "placements={}; skinBindings={}; groups={}; ownerMatches={}; ownerNone={}; "
                "ownerOther={}; duplicateCRUIDs={}; repeatedMeshKeys={}",
                snapshot.components.size(), meshes, stampedMeshes, placements, skinBindings,
                groups.size(), ownerMatches, ownerNone,
                snapshot.components.size() - ownerMatches - ownerNone, duplicateIDs,
                repeatedMeshKeys);

    std::size_t logged = 0;

    for (const auto& [key, counts] : groups) {
        if (logged++ >= groupLogLimit) {
            break;
        }

        logger.info("[Temporary] [LA] group; provider={}; definition={}; components={}; meshes={}",
                    key.first, key.second, counts[0], counts[1]);
    }

    if (groups.size() > groupLogLimit) {
        logger.info("[Temporary] [LA] omitted groups={}", groups.size() - groupLogLimit);
    }
}

struct ContextObservations {
    std::optional<LiveAssemblyError> unavailable;
    std::string previous;
    std::set<std::string> seen;
};

} // namespace

struct LiveAssemblyProbe::State {
    State(const PostNativeTask& native, std::shared_ptr<spdlog::logger> sink)
        : logger(std::move(sink)), pipeline(MakeObservationPipeline(native))
    {
    }

    std::shared_ptr<spdlog::logger> logger;
    Pipeline pipeline;
    std::array<ContextObservations, contexts.size()> observations;
    std::atomic_bool ready{false};
    bool failed = false;

    void Observe(std::size_t index, Pipeline::Outcome outcome) noexcept
    {
        try {
            auto& current = observations[index];
            const auto context = contexts[index];
            const auto* native = std::get_if<LiveAssemblyResult>(&outcome);

            if (!native) {
                logger->warn("[Temporary] [LA] pipeline stopped; context={}", ContextName(context));
                failed = true;
            } else if (const auto* error = std::get_if<NativeRequestError>(native)) {
                logger->warn("[Temporary] [LA] native boundary unavailable; context={}; code={}",
                             ContextName(context), static_cast<unsigned>(*error));
                failed = true;
            } else {
                const auto& read = std::get<LiveAssemblyRead>(*native);
                if (const auto* unavailable = std::get_if<LiveAssemblyFailure>(&read)) {
                    current.previous.clear();
                    if (current.unavailable != unavailable->error) {
                        logger->info(
                            "[Temporary] [LA] unavailable; context={}; code={}; method={}; "
                            "occurrence={}",
                            ContextName(context), static_cast<unsigned>(unavailable->error),
                            unavailable->method.hash,
                            unavailable->occurrence ? std::to_string(*unavailable->occurrence)
                                                    : "n/a");
                        current.unavailable = unavailable->error;
                    }
                } else {
                    const auto& snapshot = std::get<LiveAssemblySnapshot>(read);
                    current.unavailable.reset();
                    auto signature = Fingerprint(snapshot);

                    if (current.previous == signature && !current.seen.contains(signature) &&
                        current.seen.size() < samplesPerContext && ContainsMesh(snapshot)) {
                        ReportSnapshot(snapshot, *logger);
                        current.seen.insert(signature);
                        logger->info("[Temporary] [LA] stable sample; context={}; samples={}/{}",
                                     ContextName(context), current.seen.size(), samplesPerContext);
                    }

                    current.previous = std::move(signature);
                }
            }

            logger->flush();
        } catch (...) {
            failed = true;
        }

        ready.store(true, std::memory_order_release);
    }
};

void LiveAssemblyProbe::Start(const PostNativeTask& native,
                              const std::shared_ptr<spdlog::logger>& logger)
{
    state = std::make_shared<State>(native, logger);
    deadline = Clock::now() + observationWindow;
    nextPoll = Clock::now();
    logger->flush_on(spdlog::level::info);
    logger->info("[Temporary] [LA] probe started; nativeThread={}; readOnly=true; "
                 "two stable mesh-bearing samples per context",
                 GetCurrentThreadId());
}

void LiveAssemblyProbe::Update(ExecutionHost& host)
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
    const auto world = state->observations[0].seen.size();
    const auto preview = state->observations[1].seen.size();

    if (state->failed || now >= deadline ||
        (world >= samplesPerContext && preview >= samplesPerContext)) {
        state->logger->info(
            "[Temporary] [LA] probe complete; world={}; preview={}; controlsMatch={}; "
            "deadlineReached={}; failed={}",
            world, preview, world >= samplesPerContext && preview >= samplesPerContext,
            now >= deadline, state->failed);
        state.reset();
        return;
    }

    if (now < nextPoll) {
        return;
    }

    auto index = nextContext;
    if (state->observations[index].seen.size() >= samplesPerContext) {
        index = (index + 1) % contexts.size();
    }

    nextContext = (index + 1) % contexts.size();
    nextPoll = now + observationInterval;
    operation = host.Submit(state->pipeline, contexts[index], {},
                            [mailbox = state, index](Pipeline::Outcome outcome) {
                                mailbox->Observe(index, std::move(outcome));
                            });

    if (!operation) {
        state->logger->warn("[Temporary] [LA] operation rejected");
        state.reset();
    }
}

void LiveAssemblyProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }

    state.reset();
}

} // namespace SkinShaker
