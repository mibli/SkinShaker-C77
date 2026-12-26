#include "AppearanceReconciliationModel.hpp"

#include <ironfixer/AppearanceReconciliation.hpp>

namespace IronFixer {

AppearanceReconciliation ReconcileAppearance(const ResolvedLiveAppearance& current,
                                             std::span<const AppearanceGroupTarget> targets)
{
    auto values = Detail::CompareAppearanceGroups(
        std::span<const LiveComponentOccurrence>(current.assembly.components),
        std::span<const ObservedAppearanceGroup>(current.groups), targets);
    return {current.assembly.identity, std::move(values.preservedCurrent),
            std::move(values.comparisons), std::move(values.neededDefinitions)};
}

namespace {

using Context = AppearanceReconciliationPipeline::Context;
using Step = StageResult<AppearanceReconciliationFailure>;

template <class Error> Step Fail(Error error)
{
    return StageFailure<AppearanceReconciliationFailure>{std::move(error)};
}

Step CompareTargets(Context& context)
{
    auto& payload = context.GetPayload();
    if (!payload.observation) {
        return Fail(ReconciliationRecipeError::MissingObservation);
    }

    payload.comparison = ReconcileAppearance(*payload.observation, payload.targets);
    return Advance{};
}

Step ResolveMissing(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                    const PostNativeTask& native, std::size_t index)
{
    const auto& comparison = context.GetPayload().comparison;
    if (!comparison) {
        return PipelineError::InvalidStageResult;
    }

    if (index >= comparison->neededDefinitions.size()) {
        return Advance{};
    }

    const auto key = comparison->neededDefinitions[index];
    return context.Await<AppearancePackageResult>(
        MakeAppearancePackageRequest(factory, native, key),
        [factory, native, key, index](Context& resumed, AppearancePackageResult result) -> Step {
            if (const auto* error = std::get_if<NativeRequestError>(&result)) {
                return Fail(*error);
            }

            auto& read = std::get<AppearancePackageRead>(result);
            if (const auto* error = std::get_if<AppearancePackageError>(&read)) {
                return Fail(*error);
            }

            if (const auto* error = std::get_if<ResourceReadError>(&read)) {
                return Fail(*error);
            }

            const auto& package = std::get<AppearancePackage>(read);
            if (package.key != key) {
                return Fail(ReconciliationRecipeError::UnexpectedPackage);
            }

            auto& payload = resumed.GetPayload();
            for (std::size_t slot = 0; slot < payload.targets.size(); ++slot) {
                auto& target = payload.targets[slot];
                if (payload.comparison->comparisons[slot].status ==
                        ReconciliationGroupStatus::NeedsDescriptors &&
                    target.desired == key) {
                    target.components = package.components;
                }
            }

            return ResolveMissing(resumed, factory, native, index + 1);
        });
}

} // namespace

AppearanceReconciliationPipeline
MakeAppearanceReconciliationPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native)
{
    std::vector<AppearanceReconciliationPipeline::StageType> stages;
    stages.emplace_back([](Context& context) {
        auto& payload = context.GetPayload();
        payload.observation = context.GetRecipe().observation;
        payload.targets = context.GetRecipe().targets;
        return CompareTargets(context);
    });
    stages.emplace_back([factory, native](Context& context) {
        return ResolveMissing(context, factory, native, 0);
    });
    stages.emplace_back(CompareTargets);

    return {std::move(stages), [](AppearanceReconciliationPayload&& payload) {
                if (!payload.comparison) {
                    throw std::logic_error("Reconciliation completed without comparison");
                }

                return ResolvedAppearanceReconciliation{std::move(payload.observation),
                                                        std::move(payload.targets),
                                                        std::move(*payload.comparison)};
            }};
}

} // namespace IronFixer
