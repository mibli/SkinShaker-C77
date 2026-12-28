#pragma once

#include <ironfixer/AppearanceComparison.hpp>
#include <ironfixer/AppearancePackage.hpp>
#include <ironfixer/MeshResourceEvidence.hpp>

#include <ironfixer/LiveAppearanceResolution.hpp>
#include <memory>

#include <span>

namespace IronFixer {

/** Explicit visual scope, not a logical part selector. The caller chooses both exact keys
 * and supplies the desired ordered values from an authored package or an observed donor.
 * Missing values request discovery; a supplied empty list is a real comparison input.
 * The caller is responsible for the provenance of the supplied desired values.
 */
struct AppearanceGroupTarget {
    AppearanceDefinitionKey current;
    AppearanceDefinitionKey desired;
    std::optional<std::vector<ComponentDescriptor>> components;
    // Explicit, experimental same-name resource substitution; never inferred from unmatched names.
    bool allowMeshResourceReplacement = false;
};

/** Read-only reconciliation result tied to the exact input observation and target list.
 * Indices address the original immutable inputs, not a later live entity. Uncompared
 * occurrences (including blocked requests and incomplete stamps) are preserved.
 * No removal, injection, resource swap, or material write is authorized by this result.
 */
struct AppearanceReconciliation {
    LiveAssemblyIdentity identity;
    std::vector<std::size_t> preservedCurrent;
    std::vector<AppearanceGroupComparison> comparisons;
    std::vector<AppearanceDefinitionKey> neededDefinitions;
};

/** [WorkerThread] Compare owned live and requested descriptor values, without engine access.
 * Only unique type/name/mesh-path candidates in an explicitly selected same-provider group
 * are paired, unless the caller explicitly admits same-name resource replacement. Repeated
 * candidates are never assigned by order, CRUID or first match. Placement and bindings must agree
 * to classify mesh appearance, chunk mask or enabled-state difference. Other differences and
 * unmatched/ambiguous occurrences are evidence, not executable operations. Missing desired
 * descriptors yield deduplicated exact keys for an optional later resolution step; this function
 * never requests native resources. Keep the input model and targets unchanged while using the
 * result's indices.
 */
[[nodiscard]] AppearanceReconciliation
ReconcileAppearance(const ResolvedLiveAppearance& current,
                    std::span<const AppearanceGroupTarget> targets);

/** Explicit target intent against one immutable observation. No implicit variant choice. */
struct AppearanceReconciliationRecipe {
    std::shared_ptr<const ResolvedLiveAppearance> observation;
    std::vector<AppearanceGroupTarget> targets;
    bool inspectResourceCorrespondence = false;
};

struct ResolvedAppearanceReconciliation;

/** [Temporary] A graph link is evidence about names within the selected provider only.
 * SameName does not establish an engine binding; CandidatePair is an unverified hypothesis. */
enum class CrossNameReference : std::uint8_t {
    Neither,
    OneSided,
    SameName,
    ExactPair,
    CandidatePair,
    Different,
    Ambiguous
};

struct CrossNameBindingEvidence {
    CrossNameReference reference;
    bool metadataEqual;
};

struct CrossNameCandidate {
    std::size_t currentIndex;
    std::size_t desiredIndex;
    std::size_t currentOptions;
    std::size_t desiredOptions;
    bool sameResource;
    bool sameMeshAppearance;
    bool sameChunkMask;
    bool sameEnabled;
    bool sameLocalPose;
    CrossNameBindingEvidence parent;
    CrossNameBindingEvidence skinning;
    std::size_t currentChildren;
    std::size_t desiredChildren;
};

enum class CrossNameStatus : std::uint8_t { Enumerated, NotCompared, LimitExceeded };

struct CrossNameGroupEvidence {
    CrossNameStatus status;
    std::vector<CrossNameCandidate> candidates;
    std::vector<std::size_t> currentWithoutCandidates;
    std::vector<std::size_t> desiredWithoutCandidates;
};

/** [Temporary, WorkerThread] Enumerate differently named, same-class unmatched candidates
 * in each successfully compared provider. Preserve all competition, do not rank, select
 * or add pairs to the reconciliation. Bound the raw cross product per group; skip oversized
 * groups instead of returning partial evidence. No resource loading or engine calls.
 * Result groups and indices refer to the unchanged resolved input. */
[[nodiscard]] std::vector<CrossNameGroupEvidence>
InspectCrossNameCandidates(const ResolvedAppearanceReconciliation& resolved);

/** [Temporary] Provisional structural evidence, never a component correspondence for application.
 */
enum class StructuralReason : std::uint8_t {
    ResourceAnchor,
    ReciprocalSingleton,
    ParentOfHypothesis,
    ChildOfHypothesis,
    BothLinks,
    BoneOverlapAndBounds,
    BoundsTieChunkPattern
};

struct StructuralHypothesis {
    std::size_t candidateIndex;
    StructuralReason reason;
    std::size_t round;
    std::vector<std::size_t> witnesses;
    std::vector<std::size_t> resourceCompetitors{};
};

struct StructuralGroupEvidence {
    CrossNameStatus status;
    std::vector<StructuralHypothesis> hypotheses;
    std::vector<std::size_t> competingProposals;
    std::vector<std::size_t> inconsistentLinks;
    std::vector<std::size_t> residualCandidates;
    std::vector<std::size_t> unresolvedCurrent;
    std::vector<std::size_t> unresolvedDesired;
    std::vector<std::size_t> currentWithoutResidual;
    std::vector<std::size_t> desiredWithoutResidual;
};

/** [Temporary] Classification preserves the CCC/SCR provenance, not admission. */
enum class ResourcePairKind : std::uint8_t { Supported, Residual, Eliminated, ExactName };

struct ResourcePairEvidence {
    std::size_t target;
    std::optional<std::size_t> candidate;
    std::size_t current;
    std::size_t desired;
    ResourcePairKind kind;
    RED4ext::ResourcePath currentPath;
    RED4ext::ResourcePath desiredPath;
    std::optional<MeshResourceComparison> comparison;
};

/** [Temporary, WorkerThread] Run the same structural refinement with the supplied resource
 * comparisons (empty span runs only the original structural tiers). First admit mutually
 * unique same-resource/paired-parent anchors, original reciprocal singletons, and propagated
 * parent/child links. Then propose only reciprocally corroborated
 * edges against original competitors (including consumed endpoints). Require complete incident
 * bounds in equal local poses, nonempty bone overlap, and either strictly stronger overlap AND
 * nearer bounds, or a genuine nearest-bounds tie on both ends with equal overlap evidence and
 * a unique matching nonempty selected chunk repetition pattern. No weights, name rules,
 * tolerances, elimination-only promotion, native reads, or application admission.
 * Re-propagate structural links from new hypotheses. Unavailable evidence remains unresolved.
 */
[[nodiscard]] std::vector<StructuralGroupEvidence>
RefineCorrespondence(const ResolvedAppearanceReconciliation& resolved,
                     std::span<const CrossNameGroupEvidence> crossName,
                     std::span<const ResourcePairEvidence> resources = {});

/** [Temporary] One operation-local evidence graph and deduplicated resource snapshot set. */
struct CorrespondenceInspection {
    std::vector<CrossNameGroupEvidence> crossName;
    std::vector<StructuralGroupEvidence> structural;
    std::vector<StructuralGroupEvidence> combined;
    std::vector<ResourcePairEvidence> pairs;
    std::size_t distinctPaths{};
    bool resourceLimitExceeded{};
    std::optional<NativeRequestError> requestError;
    MeshResourcesRead resources;
};

/** [Temporary] Incident candidate counts for one endpoint. Tied includes this candidate;
 * nearer/tied are meaningful only when the inspected pair has comparable bounds. */
struct ResidualBoundsRank {
    std::size_t options{};
    std::size_t comparable{};
    std::size_t nearer{};
    std::size_t tied{};
};

/** [Temporary] Independent gates for a provisional residual hypothesis. No weighted score;
 * a false gate (including unavailable evidence) prevents support. */
struct ResidualRefinementEvidence {
    bool reciprocalOriginal{};
    bool reciprocalResidual{};
    bool positiveOverlap{};
    bool corroboratedBindings{};
    bool sharedBones{};
    bool matchingChunkPattern{};

    /** [WorkerThread] All required evidence corroborates this edge; does not admit a write. */
    [[nodiscard]] bool Supported() const noexcept
    {
        return reciprocalOriginal && reciprocalResidual && positiveOverlap &&
               corroboratedBindings && sharedBones && matchingChunkPattern;
    }
};

struct ResidualCandidateEvidence {
    std::size_t candidateIndex;
    std::optional<double> distance;
    std::optional<MeshBoundsShapeEvidence> shape;
    ResidualBoundsRank currentOriginal;
    ResidualBoundsRank desiredOriginal;
    ResidualBoundsRank currentResidual;
    ResidualBoundsRank desiredResidual;
    ResidualRefinementEvidence refinement;
};

/** [Temporary] A connected region of unresolved candidate edges, not a decomposition proposal. */
struct ResidualRegionEvidence {
    std::vector<std::size_t> current;
    std::vector<std::size_t> desired;
    std::vector<std::size_t> candidates;
};

struct ResidualGroupEvidence {
    CrossNameStatus status;
    std::vector<ResidualCandidateEvidence> candidates;
    std::vector<ResidualRegionEvidence> regions;
    std::vector<std::size_t> isolatedCurrent;
    std::vector<std::size_t> isolatedDesired;
    // Counts after hypothetically removing only supported, disjoint residual pairs.
    std::size_t remainingCurrent{};
    std::size_t remainingDesired{};
};

/** [Temporary, WorkerThread] Inspect CCR's remaining graph using its existing owned resource
 * comparisons. Compare bounds only for equal local poses, and retain original as well as residual
 * competitors to expose elimination-induced uniqueness. Regions reveal candidate cardinality,
 * not equivalent geometry. RCR additionally records provisional support only for original
 * reciprocal unique nearest edges with positive AABB overlap, equal local pose, exact paired
 * bindings (or absent on both sides, with at least one exact link), shared bones and matching
 * selected chunk repetition. No new resource reads, scores, CCR changes or native admission. */
[[nodiscard]] std::vector<ResidualGroupEvidence>
InspectResidualCorrespondence(const CorrespondenceInspection& inspection);

/** Owns both inputs for the reported comparison indices. Optional inspection is read-only. */
struct ResolvedAppearanceReconciliation {
    std::shared_ptr<const ResolvedLiveAppearance> observation;
    std::vector<AppearanceGroupTarget> targets;
    AppearanceReconciliation comparison;
    std::optional<CorrespondenceInspection> inspection{};
};

struct AppearanceReconciliationPayload {
    std::shared_ptr<const ResolvedLiveAppearance> observation;
    std::vector<AppearanceGroupTarget> targets;
    std::optional<AppearanceReconciliation> comparison;
    std::optional<ResolvedAppearanceReconciliation> resolved;
};

enum class ReconciliationRecipeError : std::uint8_t { MissingObservation, UnexpectedPackage };

using AppearanceReconciliationFailure =
    std::variant<ReconciliationRecipeError, AppearancePackageError, ResourceReadError,
                 NativeRequestError>;
using AppearanceReconciliationPipeline =
    Pipeline<AppearanceReconciliationRecipe, AppearanceReconciliationPayload,
             ResolvedAppearanceReconciliation, AppearanceReconciliationFailure>;

/** [ConsumerThread] Compare explicit targets, resolve only missing exact keys identified
 * by RC, then compare again. The caller retains relevance and supplies the verified context
 * and flight lifetime protection. Optional read-only correspondence inspection extends the same
 * operation with deduplicated asynchronous mesh reads. No selection policy, application, cache
 * or native mutation.
 */
[[nodiscard]] AppearanceReconciliationPipeline
MakeAppearanceReconciliationPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native);

} // namespace IronFixer
