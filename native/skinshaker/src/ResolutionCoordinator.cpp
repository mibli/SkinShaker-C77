#include "ResolutionCoordinator.hpp"

#include <spdlog/logger.h>

#include <algorithm>
#include <type_traits>
#include <utility>
#include <variant>

namespace SkinShaker {
namespace {

using namespace IronFixer;

ItemOwnerContext NativeContext(TargetContext context)
{
    return context == TargetContext::World ? ItemOwnerContext::World
                                           : ItemOwnerContext::InventoryPreview;
}

const char* ContextName(TargetContext context)
{
    return context == TargetContext::World ? "world" : "preview";
}

bool MatchesIdentity(const LiveAssemblyIdentity& identity, TargetContext context,
                     const TargetSelection& target)
{
    const auto& item = identity.item;
    return identity.context == NativeContext(context) && identity.owner.hash == target.owner &&
           target.item == ItemIdentifier{item.tdbid.value, item.rngSeed, item.uniqueCounter,
                                         item.structure, item.flags};
}

template <class Error> int ErrorCode(const Error& error)
{
    if constexpr (std::is_enum_v<Error>) {
        return static_cast<int>(error);
    } else if constexpr (requires { error.error; }) {
        return static_cast<int>(error.error);
    } else {
        return -1;
    }
}

template <class Failure>
void LogFailure(spdlog::logger& logger, const char* path, std::uint64_t id, std::uint64_t record,
                const Failure& failure)
{
    std::visit(
        [&](const auto& error) {
            using Error = std::decay_t<decltype(error)>;

            if constexpr (std::is_same_v<Error, PipelineError>) {
                logger.debug("{} failed; request={}; record={}; stage={}; pipelineError={}", path,
                             id, record, failure.stageIndex, ErrorCode(error));
            } else {
                const auto code =
                    std::visit([](const auto& value) { return ErrorCode(value); }, error);
                logger.debug("{} failed; request={}; record={}; stage={}; domain={}; code={}", path,
                             id, record, failure.stageIndex, error.index(), code);
            }
        },
        failure.reason);
}

} // namespace

ResolutionCoordinator::ResolutionCoordinator(const NativeFlightRegistry::RequestFactory& factory,
                                             const PostNativeTask& native,
                                             std::shared_ptr<spdlog::logger> logger)
    : logger(std::move(logger)),
      livePipeline(MakeLiveAppearanceResolutionPipeline(factory, native)),
      authoredPipeline(MakeAppearanceResolutionPipeline(factory, native))
{
}

void ResolutionCoordinator::Synchronize(const LifecycleCoordinator& lifecycle, ExecutionHost& host)
{
    const auto session = lifecycle.SessionToken();
    const auto previewDemand = lifecycle.PreviewDemandToken();

    for (const auto context : {TargetContext::World, TargetContext::Preview}) {
        auto& current = live[static_cast<std::size_t>(context)];
        const auto demand = context == TargetContext::World ? session : previewDemand;
        const auto target = lifecycle.Target(context);

        if (!lifecycle.SessionReady() || !demand || !target ||
            (!target->visual && !target->seeded)) {
            current.reset();
            continue;
        }

        // A seed can be read once when already mounted. A subsequent visual event
        // supersedes that provisional observation even if the selection token is unchanged.
        if (current && current->Matches(*target, *demand) &&
            current->target.visual == target->visual) {
            continue;
        }

        current.reset();
        current.emplace(*target, *demand, RequestStamp{++nextRequestId, lifecycle.Epoch()});
        SubmitLive(context, *current, host);
    }

    const auto preview = lifecycle.Target(TargetContext::Preview);

    if (!lifecycle.SessionReady() || !previewDemand || !preview) {
        catalogue.reset();
        return;
    }

    if (catalogue && catalogue->Matches(*preview, *previewDemand)) {
        return;
    }

    catalogue.reset();
    catalogue.emplace(*preview, *previewDemand, RequestStamp{++nextRequestId, lifecycle.Epoch()});
    SubmitCatalogue(*catalogue, host);
}

void ResolutionCoordinator::SubmitLive(TargetContext context, LiveRequest& request,
                                       ExecutionHost& host)
{
    const auto target = request.target;
    const auto relevance = request.relevance.get_token();
    const auto id = request.stamp.id;
    const auto path = ContextName(context);
    logger->debug("Live request; request={}; epoch={}; context={}; record={}; seed={}; "
                  "visualHint={}; seeded={}",
                  id, request.stamp.epoch, path, target.item.record, target.item.seed,
                  target.visual, target.seeded);
    request.operation = host.Submit(
        livePipeline,
        LiveAppearanceRecipe{NativeContext(context), LiveAppearanceDetail::ObservedOnly, {}}, {},
        [sink = logger, publication = request.publication, target, relevance, id, context,
         path](LiveAppearanceResolutionPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || target.token.stop_requested()) {
                    sink->debug(
                        "Live discarded; request={}; context={}; record={}; reason=superseded", id,
                        path, target.item.record);
                    return;
                }

                if (auto* resolved = std::get_if<ResolvedLiveAppearance>(&outcome)) {
                    if (!MatchesIdentity(resolved->assembly.identity, context, target)) {
                        const auto& observed = resolved->assembly.identity;
                        const auto& item = observed.item;
                        sink->debug("Live discarded; request={}; context={}; record={}; "
                                    "reason=identity-mismatch; "
                                    "expected(owner={},seed={},counter={},structure={},flags={}); "
                                    "observed(context={},owner={},record={},seed={},counter={},"
                                    "structure={},flags={},weapon={})",
                                    id, path, target.item.record, target.owner, target.item.seed,
                                    target.item.counter, target.item.structure, target.item.flags,
                                    static_cast<unsigned>(observed.context), observed.owner.hash,
                                    item.tdbid.value, item.rngSeed, item.uniqueCounter,
                                    item.structure, item.flags, observed.weapon.hash);
                        return;
                    }

                    const auto meshes = std::ranges::count_if(
                        resolved->assembly.components, [](const auto& component) {
                            return component.descriptor.mesh.has_value();
                        });
                    sink->debug(
                        "Live resolved; request={}; context={}; record={}; seed={}; weapon={}; "
                        "components={}; meshes={}; groups={}; workerThread={}",
                        id, path, target.item.record, target.item.seed,
                        resolved->assembly.identity.weapon.hash,
                        resolved->assembly.components.size(), meshes, resolved->groups.size(),
                        GetCurrentThreadId());
                    publication->result.store(
                        std::make_shared<const ResolvedLiveAppearance>(std::move(*resolved)));
                } else if (const auto* failure =
                               std::get_if<LiveAppearanceResolutionPipeline::Failed>(&outcome)) {
                    LogFailure(*sink, path, id, target.item.record, *failure);
                } else {
                    sink->debug("Live cancelled; request={}; context={}; record={}", id, path,
                                target.item.record);
                }
            } catch (...) {
                // A completion must not throw across the worker host, even if logging fails.
                publication->result.store(nullptr);
                try {
                    sink->error("Resolution delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    request.Link();

    if (!request.operation) {
        logger->debug("Live admission rejected; request={}; context={}; record={}", id, path,
                      target.item.record);
    }
}

void ResolutionCoordinator::SubmitCatalogue(CatalogueRequest& request, ExecutionHost& host)
{
    const auto target = request.target;
    const auto relevance = request.relevance.get_token();
    const auto id = request.stamp.id;
    RED4ext::TweakDBID record;
    record.value = target.item.record;
    logger->debug("Catalogue request; request={}; epoch={}; record={}; seed={}", id,
                  request.stamp.epoch, target.item.record, target.item.seed);
    request.operation = host.Submit(
        authoredPipeline,
        AppearanceResolutionRecipe{
            RecordAppearanceSource{record, {FactoryCatalogueScope::WeaponAppearances}}},
        {},
        [sink = logger, publication = request.publication, target, relevance,
         id](AppearanceResolutionPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || target.token.stop_requested()) {
                    sink->debug("Catalogue discarded; request={}; record={}; reason=superseded", id,
                                target.item.record);
                    return;
                }

                if (auto* resolved = std::get_if<AppearanceResolutionResult>(&outcome)) {
                    if (auto* candidates = std::get_if<ResolvedAppearanceCatalogue>(resolved)) {
                        sink->debug("Catalogue resolved; request={}; record={}; provider={}; "
                                    "definitions={}; workerThread={}",
                                    id, target.item.record, candidates->catalogue.provider.hash,
                                    candidates->catalogue.definitions.size(), GetCurrentThreadId());
                        publication->result.store(
                            std::make_shared<const ResolvedAppearanceCatalogue>(
                                std::move(*candidates)));
                    }
                } else if (const auto* failure =
                               std::get_if<AppearanceResolutionPipeline::Failed>(&outcome)) {
                    LogFailure(*sink, "Catalogue", id, target.item.record, *failure);
                } else {
                    sink->debug("Catalogue cancelled; request={}; record={}", id,
                                target.item.record);
                }
            } catch (...) {
                // A completion must not throw across the worker host, even if logging fails.
                publication->result.store(nullptr);
                try {
                    sink->error("Resolution delivery failed; request={}", id);
                } catch (...) {
                    return;
                }
            }
        });
    request.Link();

    if (!request.operation) {
        logger->debug("Catalogue admission rejected; request={}; record={}", id,
                      target.item.record);
    }
}

void ResolutionCoordinator::Close() noexcept
{
    for (auto& request : live) {
        request.reset();
    }

    catalogue.reset();
}

std::shared_ptr<const ResolvedLiveAppearance>
ResolutionCoordinator::Live(TargetContext context) const noexcept
{
    const auto& request = live[static_cast<std::size_t>(context)];
    return request ? request->Result() : nullptr;
}

std::shared_ptr<const ResolvedAppearanceCatalogue> ResolutionCoordinator::Catalogue() const noexcept
{
    return catalogue ? catalogue->Result() : nullptr;
}

} // namespace SkinShaker
