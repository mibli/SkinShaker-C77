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

} // namespace IronFixer
