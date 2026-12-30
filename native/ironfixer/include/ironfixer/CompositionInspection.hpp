#pragma once

#include <ironfixer/AppearancePackage.hpp>
#include <ironfixer/LiveAppearanceResolution.hpp>

namespace IronFixer {

/** [Temporary] One exact group from the supplied observation, preserving failed reads.
 * Unmatched indices refer to package order and live assembly order respectively.
 * Equal descriptors are consumed once per occurrence, without inferring identity. */
struct GroupInspection {
    std::size_t group;
    AppearancePackageRead read;
    std::vector<std::size_t> packageOnly;
    std::vector<std::size_t> liveOnly;
};

/** [Temporary] Owned configured slots and passive package comparisons in live group order. */
struct CompositionInspection {
    std::optional<RecordReadResult<WeaponSlotConfiguration>> slots;
    std::vector<GroupInspection> groups;
};

using CompositionInspectionPipeline =
    Pipeline<std::shared_ptr<const ResolvedLiveAppearance>, CompositionInspection,
             CompositionInspection, NativeRequestError>;

/** [Temporary, ConsumerThread] Start with a resolved observation and empty payload.
 * Read configured slots and each complete live key sequentially via registered native flights.
 * Compare name, class, enabled state, declared mesh path and look on the worker. No writes,
 * inferred definitions or spawning. Host must pump flights through retirement. */
[[nodiscard]] CompositionInspectionPipeline
MakeCompositionInspectionPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                  const PostNativeTask& native);

} // namespace IronFixer
