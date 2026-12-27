#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace IronFixer {

/** Unavailable or unsupported groups remain untouched. Compared does not authorize mutation. */
enum class ReconciliationGroupStatus : std::uint8_t {
    Compared,
    InvalidKey,
    ConflictingTargets,
    SourceNotObserved,
    InvalidObservation,
    DifferentProvider,
    OwnershipMismatch,
    NeedsDescriptors
};

/** Differences in captured fields, excluding source stamps. Not a compatibility guarantee. */
enum class ComponentDifference : std::uint8_t {
    EqualValues,
    MeshAppearanceOnly,
    OtherFields,
    ChunkMaskOnly,
    EnabledOnly,
    CombinedVisualFields,
    MeshResourceOnly,
    MeshResourceAndChunkMask,
    MeshResourceAndVisualFields
};

/** One unique candidate on both sides within an explicitly selected provider group.
 * Current index addresses the input assembly; desired index addresses the target's list.
 */
struct ComponentCorrespondence {
    std::size_t currentIndex;
    std::size_t desiredIndex;
    ComponentDifference difference;
};

/** One comparison per input target, in request order. The observed group index preserves
 * LR provenance (including ambiguous or absent logical candidates). No ownership inference.
 * A compared group partitions both lists into unique pairs, unmatched and ambiguous indices.
 * For other statuses only the observed group, when available, and status are reported.
 */
struct AppearanceGroupComparison {
    ReconciliationGroupStatus status;
    std::optional<std::size_t> observedGroupIndex;
    std::vector<ComponentCorrespondence> pairs;
    std::vector<std::size_t> unmatchedCurrent;
    std::vector<std::size_t> unmatchedDesired;
    std::vector<std::size_t> ambiguousCurrent;
    std::vector<std::size_t> ambiguousDesired;
};

namespace Detail {

/** Comparison data shared by the SDK-facing result and host tests. */
template <class Key> struct AppearanceComparisonValues {
    std::vector<std::size_t> preservedCurrent;
    std::vector<AppearanceGroupComparison> comparisons;
    std::vector<Key> neededDefinitions;
};

} // namespace Detail
} // namespace IronFixer
