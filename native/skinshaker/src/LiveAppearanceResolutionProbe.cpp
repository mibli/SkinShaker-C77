#include "LiveAppearanceResolutionProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/LiveAppearanceResolution.hpp>

#include <algorithm>
#include <atomic>
#include <type_traits>

namespace SkinShaker {
namespace {

using namespace IronFixer;
using Clock = std::chrono::steady_clock;
constexpr auto observationWindow = std::chrono::minutes(5);
constexpr auto observationInterval = std::chrono::milliseconds(500);
constexpr std::size_t logLimit = 12;

enum class Phase : std::uint8_t {
    Invalid,
    WorldObserved,
    ExpectedMismatch,
    WorldAssociated,
    PreviewObserved,
    PreviewAssociated,
    Complete
};

const char* PhaseName(Phase phase)
{
    switch (phase) {
    case Phase::Invalid:
        return "invalid";
    case Phase::WorldObserved:
        return "world-observed";
    case Phase::ExpectedMismatch:
        return "expected-mismatch";
    case Phase::WorldAssociated:
        return "world-associated";
    case Phase::PreviewObserved:
        return "preview-observed";
    case Phase::PreviewAssociated:
        return "preview-associated";
    case Phase::Complete:
        return "complete";
    }

    return "unknown";
}

bool AssociatedCase(Phase phase)
{
    return phase == Phase::WorldAssociated || phase == Phase::PreviewAssociated;
}

PostNativeTask CountPosts(PostNativeTask native, const std::shared_ptr<std::atomic_size_t>& posts)
{
    return [native = std::move(native), posts](NativeTask task) {
        ++*posts;
        return native(std::move(task));
    };
}

bool SameSpecimen(const RED4ext::ItemID& left, const RED4ext::ItemID& right)
{
    // Diagnostic pairing only; pipeline identities (including flags) remain exact.
    return left.tdbid == right.tdbid && left.rngSeed == right.rngSeed &&
           left.uniqueCounter == right.uniqueCounter && left.structure == right.structure;
}

std::size_t MeshCount(const ResolvedLiveAppearance& model)
{
    return static_cast<std::size_t>(
        std::ranges::count_if(model.assembly.components, [](const auto& occurrence) {
            return occurrence.descriptor.mesh.has_value();
        }));
}

bool CheckGroups(const ResolvedLiveAppearance& model)
{
    std::vector<std::uint8_t> visits(model.assembly.components.size(), 0);

    for (const auto& group : model.groups) {
        if (group.componentIndices.empty() ||
            std::ranges::count_if(model.groups, [&](const auto& other) {
                return other.provider == group.provider && other.definition == group.definition;
            }) != 1) {
            return false;
        }

        for (const auto index : group.componentIndices) {
            if (index >= visits.size() || visits[index] != 0) {
                return false;
            }

            const auto& component = model.assembly.components[index];
            if (component.ordinal != index ||
                component.descriptor.appearancePath != group.provider ||
                component.descriptor.appearanceName != group.definition) {
                return false;
            }

            visits[index] = 1;
        }
    }

    return std::ranges::all_of(visits, [](auto count) { return count == 1; });
}

bool CheckAssociation(const ResolvedLiveAppearance& model)
{
    if (!model.composition) {
        return false;
    }

    const auto& composition = *model.composition;
    const auto& identity = model.assembly.identity;
    if (composition.identity !=
            OwnedItemIdentity{identity.context, identity.owner, identity.item} ||
        model.logical.size() != composition.parts.size() + 1) {
        return false;
    }

    bool needsTables = false;
    for (const auto& record : model.records) {
        if (!record.read || std::ranges::count(model.records, record.recordID,
                                               &LogicalRecordEvidence::recordID) != 1) {
            return false;
        }

        if (const auto* data = std::get_if<ItemAppearanceRecord>(&*record.read)) {
            needsTables |= !data->appearanceResourceName.IsNone();
            if (!record.alias || record.recordID != data->recordID ||
                (record.alias->status == FactoryLookupStatus::Unique &&
                 record.alias->matches.size() != 1)) {
                return false;
            }
        } else if (record.alias) {
            return false;
        }
    }

    if (needsTables) {
        if (model.catalogueScopes.size() != 2 ||
            model.catalogueScopes[0] != FactoryCatalogueScope::WeaponAppearances ||
            model.catalogueScopes[1] != FactoryCatalogueScope::PartAppearances) {
            return false;
        }
    } else if (!model.catalogueScopes.empty()) {
        return false;
    }

    std::vector<std::uint8_t> used(model.records.size(), 0);
    for (std::size_t index = 0; index < model.logical.size(); ++index) {
        const auto& occurrence = model.logical[index];
        const auto expectedRecord =
            index == 0 ? composition.identity.item.tdbid : composition.parts[index - 1].item.tdbid;
        const auto expectedPart =
            index == 0 ? std::optional<std::size_t>{} : std::optional{index - 1};
        if (occurrence.partIndex != expectedPart ||
            occurrence.recordIndex >= model.records.size() ||
            model.records[occurrence.recordIndex].recordID != expectedRecord) {
            return false;
        }

        used[occurrence.recordIndex] = 1;
    }

    if (!std::ranges::all_of(used, [](auto value) { return value == 1; })) {
        return false;
    }

    // Independently check all candidate edges, including zero and multiply matched groups.
    for (const auto& group : model.groups) {
        std::vector<std::size_t> expected;
        for (std::size_t index = 0; index < model.logical.size(); ++index) {
            const auto& alias = model.records[model.logical[index].recordIndex].alias;
            if (alias && alias->status == FactoryLookupStatus::Unique &&
                !group.provider.IsEmpty() &&
                alias->matches.front().row.resource == group.provider) {
                expected.push_back(index);
            }
        }

        if (expected != group.logicalCandidates) {
            return false;
        }
    }

    return true;
}

bool CheckObservedOnly(const ResolvedLiveAppearance& model)
{
    return !model.composition && model.logical.empty() && model.records.empty() &&
           model.catalogueScopes.empty() &&
           std::ranges::all_of(model.groups,
                               [](const auto& group) { return group.logicalCandidates.empty(); });
}

void ReportModel(spdlog::logger& logger, Phase phase, const ResolvedLiveAppearance& model,
                 std::size_t posts)
{
    const auto& identity = model.assembly.identity;
    const auto& item = identity.item;
    const auto exactGroups = std::ranges::count_if(
        model.groups, [](const auto& group) { return group.ExactKey().has_value(); });
    const auto unassociated = std::ranges::count_if(model.groups, [](const auto& group) {
        return group.ExactKey().has_value() && group.logicalCandidates.empty();
    });
    const auto ambiguous = std::ranges::count_if(
        model.groups, [](const auto& group) { return group.logicalCandidates.size() > 1; });

    logger.info("[Temporary] [LR] model; case={}; owner={}; weapon={}; record={}; seed={}; "
                "counter={}; structure={}; flags={}; components={}; meshes={}; groups={}; "
                "exactGroups={}; unassociatedExact={}; multiCandidate={}; logical={}; "
                "records={}; tables={}; nativePosts={}; workerThread={}",
                PhaseName(phase), identity.owner.hash, identity.weapon.hash, item.tdbid.value,
                item.rngSeed, item.uniqueCounter, item.structure, item.flags,
                model.assembly.components.size(), MeshCount(model), model.groups.size(),
                exactGroups, unassociated, ambiguous, model.logical.size(), model.records.size(),
                model.catalogueScopes.size(), posts, GetCurrentThreadId());

    for (std::size_t index = 0; index < std::min(model.groups.size(), logLimit); ++index) {
        const auto& group = model.groups[index];
        const auto meshes = std::ranges::count_if(group.componentIndices, [&](auto componentIndex) {
            return model.assembly.components[componentIndex].descriptor.mesh.has_value();
        });

        logger.info("[Temporary] [LR] group; case={}; index={}; provider={}; definition={}; "
                    "components={}; meshes={}; candidates={}",
                    PhaseName(phase), index, group.provider.hash, group.definition.hash,
                    group.componentIndices.size(), meshes, group.logicalCandidates.size());
    }

    if (model.groups.size() > logLimit) {
        logger.info("[Temporary] [LR] omitted groups={}", model.groups.size() - logLimit);
    }

    if (!model.composition) {
        return;
    }

    for (std::size_t index = 0; index < std::min(model.logical.size(), logLimit); ++index) {
        const auto& occurrence = model.logical[index];
        const auto& record = model.records[occurrence.recordIndex];
        const auto& part = occurrence.partIndex
                               ? model.composition->parts[*occurrence.partIndex].item
                               : model.composition->identity.item;
        const auto slot =
            occurrence.partIndex ? model.composition->parts[*occurrence.partIndex].slot.value : 0;
        const auto matches = std::ranges::count_if(model.groups, [&](const auto& group) {
            return std::ranges::find(group.logicalCandidates, index) !=
                   group.logicalCandidates.end();
        });
        const auto* data = record.read ? std::get_if<ItemAppearanceRecord>(&*record.read) : nullptr;
        const auto provider = record.alias && record.alias->status == FactoryLookupStatus::Unique
                                  ? record.alias->matches.front().row.resource.hash
                                  : 0;
        const auto* error = record.read ? std::get_if<RecordReadFailure>(&*record.read) : nullptr;

        logger.info(
            "[Temporary] [LR] logical; case={}; index={}; slot={}; record={}; seed={}; "
            "counter={}; structure={}; flags={}; alias={}; lookup={}; provider={}; "
            "matches={}; readError={}",
            PhaseName(phase), index, slot, part.tdbid.value, part.rngSeed, part.uniqueCounter,
            part.structure, part.flags, data ? data->appearanceResourceName.hash : 0,
            record.alias ? std::to_string(static_cast<unsigned>(record.alias->status)) : "n/a",
            provider, matches, error ? std::to_string(static_cast<unsigned>(error->error)) : "n/a");

        if (record.alias && record.alias->status == FactoryLookupStatus::Unique) {
            logger.debug("[Temporary] [LR] logical path; index={}; path={}", index,
                         record.alias->matches.front().row.path);
        }
    }

    if (model.logical.size() > logLimit) {
        logger.info("[Temporary] [LR] omitted logical occurrences={}",
                    model.logical.size() - logLimit);
    }
}

void ReportFailure(spdlog::logger& logger, Phase phase,
                   const LiveAppearanceResolutionPipeline::Failed& failure)
{
    const auto& partial = failure.partial;
    logger.info("[Temporary] [LR] failure; case={}; stage={}; assembly={}; composition={}; "
                "groups={}; records={}; tables={}",
                PhaseName(phase), failure.stageIndex, partial.assembly.has_value(),
                partial.composition.has_value(), partial.groups.size(), partial.records.size(),
                partial.factories.size());

    if (const auto* reason = std::get_if<LiveAppearanceFailure>(&failure.reason)) {
        std::visit(
            [&](const auto& error) {
                using Error = std::decay_t<decltype(error)>;
                if constexpr (std::is_same_v<Error, LiveAssemblyFailure> ||
                              std::is_same_v<Error, InstalledCompositionFailure>) {
                    logger.info("[Temporary] [LR] observation failure; code={}; method={}",
                                static_cast<unsigned>(error.error), error.method.hash);
                } else if constexpr (std::is_same_v<Error, FactoryCatalogueFailure>) {
                    logger.info("[Temporary] [LR] factory failure; scope={}; code={}",
                                static_cast<unsigned>(error.scope),
                                static_cast<unsigned>(error.error));
                } else {
                    logger.info("[Temporary] [LR] domain failure; code={}",
                                static_cast<unsigned>(error));
                }
            },
            *reason);
    }
}

bool IsWaiting(LiveAssemblyError error)
{
    using enum LiveAssemblyError;
    return error == OwnerUnavailable || error == OwnerNotAttached || error == SlotEmpty ||
           error == WeaponNotAttached || error == ChangedDuringRead || error == WrongWeaponType;
}

} // namespace

struct LiveAppearanceResolutionProbe::State {
    State(const NativeFlightRegistry::RequestFactory& factory, const PostNativeTask& native,
          std::shared_ptr<spdlog::logger> sink)
        : logger(std::move(sink)), posts(std::make_shared<std::atomic_size_t>(0)),
          pipeline(MakeLiveAppearanceResolutionPipeline(factory, CountPosts(native, posts)))
    {
    }

    std::shared_ptr<spdlog::logger> logger;
    std::shared_ptr<std::atomic_size_t> posts;
    LiveAppearanceResolutionPipeline pipeline;
    std::atomic_bool ready{false};
    Phase phase = Phase::Invalid;
    std::optional<LiveAssemblyIdentity> world;
    std::optional<LiveAssemblyIdentity> preview;
    std::optional<LiveAssemblyError> waiting;
    bool invalid = false;
    bool expectedMismatch = false;
    bool worldObserved = false;
    bool worldAssociated = false;
    bool previewObserved = false;
    bool previewAssociated = false;
    bool failed = false;

    LiveAppearanceRecipe NextRecipe() const
    {
        switch (phase) {
        case Phase::Invalid:
            return {static_cast<ItemOwnerContext>(255), LiveAppearanceDetail::ObservedOnly, {}};
        case Phase::WorldObserved:
            return {ItemOwnerContext::World, LiveAppearanceDetail::ObservedOnly, {}};
        case Phase::ExpectedMismatch:
            if (world) {
                auto mismatch = *world;
                // Alter only the recipe's expected value, not any engine ItemID.
                mismatch.item.rngSeed ^= 1U;
                return {ItemOwnerContext::World, LiveAppearanceDetail::LogicalAssociations,
                        mismatch};
            }
            break;
        case Phase::WorldAssociated:
            if (world) {
                return {ItemOwnerContext::World, LiveAppearanceDetail::LogicalAssociations, world};
            }
            break;
        case Phase::PreviewObserved:
            return {ItemOwnerContext::InventoryPreview, LiveAppearanceDetail::ObservedOnly, {}};
        case Phase::PreviewAssociated:
            if (preview) {
                return {ItemOwnerContext::InventoryPreview,
                        LiveAppearanceDetail::LogicalAssociations, preview};
            }
            break;
        case Phase::Complete:
            break;
        }

        throw std::logic_error("Missing LR probe phase prerequisite");
    }

    void RetryObservation()
    {
        phase = phase == Phase::WorldAssociated ? Phase::WorldObserved : Phase::PreviewObserved;
        waiting.reset();
    }

    void ObserveFailure(const LiveAppearanceResolutionPipeline::Failed& failure)
    {
        const auto* reason = std::get_if<LiveAppearanceFailure>(&failure.reason);
        const auto* domain = reason ? std::get_if<LiveAppearanceError>(reason) : nullptr;
        const auto* assembly = reason ? std::get_if<LiveAssemblyFailure>(reason) : nullptr;

        if (phase == Phase::Invalid) {
            invalid = domain && *domain == LiveAppearanceError::InvalidRecipe && posts->load() == 0;
            logger->info("[Temporary] [LR] invalid recipe control; passed={}; nativePosts={}",
                         invalid, posts->load());
            phase = Phase::WorldObserved;
            return;
        }

        if (phase == Phase::ExpectedMismatch && domain &&
            *domain == LiveAppearanceError::AssemblyIdentityMismatch) {
            const auto& partial = failure.partial;
            if (partial.assembly && world && partial.assembly->identity == *world) {
                expectedMismatch = posts->load() == 1 && !partial.composition &&
                                   partial.records.empty() && partial.factories.empty() &&
                                   !partial.groups.empty();
                logger->info(
                    "[Temporary] [LR] expected identity control; passed={}; nativePosts={}",
                    expectedMismatch, posts->load());
                phase = Phase::WorldAssociated;
            } else {
                // A user switch raced the negative control. Capture a fresh specimen first.
                phase = Phase::WorldObserved;
            }
            return;
        }

        if (!AssociatedCase(phase) && assembly && IsWaiting(assembly->error)) {
            if (waiting != assembly->error) {
                logger->info("[Temporary] [LR] waiting; case={}; code={}; method={}",
                             PhaseName(phase), static_cast<unsigned>(assembly->error),
                             assembly->method.hash);
                waiting = assembly->error;
            }

            return;
        }

        ReportFailure(*logger, phase, failure);
        if (AssociatedCase(phase) &&
            ((domain && (*domain == LiveAppearanceError::AssemblyIdentityMismatch ||
                         *domain == LiveAppearanceError::CompositionChanged)) ||
             (assembly && IsWaiting(assembly->error)))) {
            RetryObservation();
            return;
        }

        failed = true;
    }

    void ObserveModel(const ResolvedLiveAppearance& model)
    {
        waiting.reset();
        if (phase == Phase::Invalid || phase == Phase::ExpectedMismatch ||
            phase == Phase::Complete) {
            failed = true;
            return;
        }

        // This is a specimen-selection criterion for the diagnostic, not library readiness.
        if (MeshCount(model) == 0) {
            if (AssociatedCase(phase)) {
                RetryObservation();
            }
            return;
        }

        const auto& identity = model.assembly.identity;
        const bool associated = AssociatedCase(phase);
        const auto count = posts->load();
        const auto expectedPosts =
            associated ? 4 + model.records.size() + model.catalogueScopes.size() : 1;
        const bool valid = CheckGroups(model) && count == expectedPosts &&
                           (associated ? CheckAssociation(model) : CheckObservedOnly(model));

        if (!valid) {
            logger->warn(
                "[Temporary] [LR] model control failed; case={}; nativePosts={}; expected={}",
                PhaseName(phase), count, expectedPosts);
            failed = true;
            return;
        }

        if (phase == Phase::PreviewObserved &&
            (!world || !SameSpecimen(identity.item, world->item))) {
            return;
        }

        ReportModel(*logger, phase, model, count);
        switch (phase) {
        case Phase::WorldObserved:
            worldObserved = true;
            world = identity;
            phase = Phase::ExpectedMismatch;
            break;
        case Phase::WorldAssociated:
            worldAssociated = world && identity == *world;
            phase = Phase::PreviewObserved;
            logger->info("[Temporary] [LR] world associated; open inventory with the same weapon");
            break;
        case Phase::PreviewObserved:
            previewObserved = true;
            preview = identity;
            phase = Phase::PreviewAssociated;
            break;
        case Phase::PreviewAssociated:
            previewAssociated = preview && identity == *preview;
            phase = Phase::Complete;
            break;
        default:
            failed = true;
            break;
        }
    }

    void Observe(LiveAppearanceResolutionPipeline::Outcome outcome) noexcept
    {
        try {
            if (const auto* model = std::get_if<ResolvedLiveAppearance>(&outcome)) {
                ObserveModel(*model);
            } else if (const auto* failure =
                           std::get_if<LiveAppearanceResolutionPipeline::Failed>(&outcome)) {
                ObserveFailure(*failure);
            } else {
                failed = true;
            }

            logger->flush();
        } catch (...) {
            failed = true;
        }

        ready.store(true, std::memory_order_release);
    }

    void ReportComplete(bool deadlineReached) const
    {
        logger->info(
            "[Temporary] [LR] probe complete; invalid={}; expectedMismatch={}; worldObserved={}; "
            "worldAssociated={}; "
            "previewObserved={}; previewAssociated={}; controlsMatch={}; deadlineReached={}; "
            "failed={}",
            invalid, expectedMismatch, worldObserved, worldAssociated, previewObserved,
            previewAssociated,
            invalid && expectedMismatch && worldObserved && worldAssociated && previewObserved &&
                previewAssociated,
            deadlineReached, failed);
    }
};

void LiveAppearanceResolutionProbe::Start(const NativeFlightRegistry::RequestFactory& factory,
                                          const PostNativeTask& native,
                                          const std::shared_ptr<spdlog::logger>& logger)
{
    state = std::make_shared<State>(factory, native, logger);
    deadline = Clock::now() + observationWindow;
    nextPoll = Clock::now();
    logger->flush_on(spdlog::level::info);
    logger->info("[Temporary] [LR] probe started; nativeThread={}; readOnly=true; "
                 "world/preview observed and associated; no package extraction",
                 GetCurrentThreadId());
}

void LiveAppearanceResolutionProbe::Update(ExecutionHost& host)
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
    state->posts->store(0);
    operation = host.Submit(state->pipeline, state->NextRecipe(), {},
                            [mailbox = state](LiveAppearanceResolutionPipeline::Outcome outcome) {
                                mailbox->Observe(std::move(outcome));
                            });

    if (!operation) {
        state->logger->warn("[Temporary] [LR] operation rejected");
        state.reset();
    }
}

void LiveAppearanceResolutionProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }

    state.reset();
}

} // namespace SkinShaker
