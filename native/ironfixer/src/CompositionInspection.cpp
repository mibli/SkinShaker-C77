#include <ironfixer/CompositionInspection.hpp>

#include <algorithm>

namespace IronFixer {
namespace {

using Context = CompositionInspectionPipeline::Context;
using Step = StageResult<NativeRequestError>;

// EAC could observe these fields on both sides. Stamps are absent during extraction.
bool SameOccurrence(const ComponentDescriptor& left, const ComponentDescriptor& right)
{
    if (left.name != right.name || left.type != right.type || left.enabled != right.enabled ||
        left.mesh.has_value() != right.mesh.has_value()) {
        return false;
    }

    return !left.mesh || (right.mesh && left.mesh->mesh == right.mesh->mesh &&
                          left.mesh->appearance == right.mesh->appearance);
}

void Compare(GroupInspection& result, const ResolvedLiveAppearance& live)
{
    const auto* package = std::get_if<AppearancePackage>(&result.read);
    if (!package) {
        return;
    }

    result.liveOnly = live.groups[result.group].componentIndices;
    for (std::size_t i = 0; i < package->components.size(); ++i) {
        const auto match = std::ranges::find_if(result.liveOnly, [&](std::size_t index) {
            return SameOccurrence(package->components[i],
                                  live.assembly.components[index].descriptor);
        });

        if (match == result.liveOnly.end()) {
            result.packageOnly.push_back(i);
        } else {
            result.liveOnly.erase(match);
        }
    }
}

Step ReadGroup(Context& context, const NativeFlightRegistry::RequestFactory& factory,
               const PostNativeTask& native, std::size_t index)
{
    const auto& groups = context.GetRecipe()->groups;
    while (index < groups.size()) {
        const auto key = groups[index].ExactKey();
        if (key) {
            return context.Await<AppearancePackageResult>(
                MakeAppearancePackageRequest(factory, native, *key),
                [factory, native, index](Context& resumed, AppearancePackageResult result) -> Step {
                    if (const auto* failure = std::get_if<NativeRequestError>(&result)) {
                        return StageFailure<NativeRequestError>{*failure};
                    }

                    auto& row = resumed.GetPayload().groups.emplace_back(GroupInspection{
                        index, std::get<AppearancePackageRead>(std::move(result)), {}, {}});
                    Compare(row, *resumed.GetRecipe());
                    return ReadGroup(resumed, factory, native, index + 1);
                });
        }

        ++index;
    }

    return Advance{};
}

} // namespace

CompositionInspectionPipeline
MakeCompositionInspectionPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                  const PostNativeTask& native)
{
    std::vector<CompositionInspectionPipeline::StageType> stages;
    stages.emplace_back([native](Context& context) -> Step {
        const auto& live = context.GetRecipe();
        if (!live) {
            return PipelineError::InvalidStageResult;
        }

        return context.Await<WeaponSlotConfigurationResult>(
            MakeWeaponSlotConfigurationRequest(native, live->assembly.identity.item.tdbid),
            [](Context& resumed, WeaponSlotConfigurationResult result) -> Step {
                if (const auto* failure = std::get_if<NativeRequestError>(&result)) {
                    return StageFailure<NativeRequestError>{*failure};
                }

                resumed.GetPayload().slots =
                    std::get<RecordReadResult<WeaponSlotConfiguration>>(std::move(result));
                return Advance{};
            });
    });
    stages.emplace_back(
        [factory, native](Context& context) { return ReadGroup(context, factory, native, 0); });

    return {std::move(stages), [](CompositionInspection&& payload) { return std::move(payload); }};
}

} // namespace IronFixer
