#pragma once

#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace IronFixer {

/** Compatibility of an SDK call with the selected RTTI method. */
enum class ComponentCallStatus : std::uint8_t { Compatible, OptionalTail, Incompatible };

/** Startup finding for a component method. Signatures are owned, with no live RTTI pointers. */
struct ComponentCallFinding {
    ComponentCallStatus status;
    std::string component;
    std::string expected;
    std::string actual;
};

/** [MainThread] Inspect mesh methods without invoking them. Returns only differences,
 * including compatible trailing optional inputs. Concrete instances are checked again at use.
 */
[[nodiscard]] std::vector<ComponentCallFinding> CheckComponentCalls();

/** [Temporary] Owned reflected declaration, not an invocable function or property handle. */
struct CompositionMethodDeclaration {
    std::string name;
    std::string fullName;
    std::string declaringClass;
    std::string signature;
    std::string parameters;
    bool native;
    bool staticMethod;
    bool publicMethod;
    bool protectedMethod;
    bool privateMethod;
    bool event;
    bool constMethod;
};

struct CompositionPropertyDeclaration {
    std::string name;
    std::string type;
    std::string declaringClass;
    bool scripted;
    bool publicProperty;
    bool protectedProperty;
    bool privateProperty;
    bool notSerializable;
    bool overriding;
};

struct CompositionClassDeclaration {
    std::string name;
    std::string parent;
    bool native;
    bool abstract;
    std::size_t declaredMethods;
    std::size_t declaredProperties;
    std::vector<CompositionMethodDeclaration> methods;
    std::vector<CompositionPropertyDeclaration> properties;
};

struct CompositionCapabilityTarget {
    std::string requested;
    bool found;
    std::string resolvedName;
    std::string source;
};

struct PreviewLoaderInspection {
    bool available = false;
    bool truncated = false;
    std::size_t missingDeclarations = 0;
    std::vector<CompositionCapabilityTarget> targets;
    std::vector<CompositionClassDeclaration> classes;
    std::size_t nativeTypes{};
    std::size_t nativeTypesScanned{};
    std::size_t globalFunctions{};
    std::size_t globalFunctionsScanned{};
    std::vector<CompositionMethodDeclaration> globals;
};

/** [Temporary, VerifiedEngineContext] Inspect appearance proxy, controller, preview loader,
 * listener and preset declarations, assembly-related weapon and item data members,
 * their ancestry, direct loader declaration types, and bounded
 * name-filtered native type and global function metadata. Copy signatures, parameter names and
 * flags only. Never invoke a discovered operation, access instance values, instantiate, load
 * resources, enumerate item records, or alter existing startup compatibility/admission. */
[[nodiscard]] PreviewLoaderInspection InspectPreviewLoaderCapabilities();

/** [Temporary] Result of the reflected resource read, not a mutation admission. */
enum class MeshResourceReadStatus : std::uint8_t {
    Observed,
    UnsupportedClass,
    InvalidOccurrence,
    MissingProperty,
    IncompatibleProperty,
    MissingHandle,
    ControlMismatch,
    InvalidResource,
    CatalogueLimit
};

struct LiveMeshResourceObservation {
    std::uint32_t occurrence{};
    RED4ext::CName name;
    RED4ext::CName type;
    bool skinned{};
    bool enabled{};
    MeshResourceReadStatus status = MeshResourceReadStatus::InvalidOccurrence;
    RED4ext::ResourcePath declaredResource;
    RED4ext::ResourcePath observedResource;
    RED4ext::CName declaredAppearance;
    std::optional<bool> typedHandleMatches;
    std::optional<RED4ext::CName> typedAppearance;
    std::optional<bool> typedAppearanceInCatalogue;
    std::vector<RED4ext::CName> catalogue;
    std::size_t nullAppearances{};
    std::optional<LiveComponentOccurrence> proxy{};
};

/** [Temporary] Authored dependency copied from a live visual controller. */
struct VisualDependency {
    RED4ext::CName component;
    RED4ext::ResourcePath mesh;
    RED4ext::CName appearance;
};

/** [Temporary] Cumulative matches by name, then mesh path, then appearance.
 * Exact indices preserve every matching non-proxy occurrence in the supplied assembly.
 */
struct VisualDependencyMatches {
    std::size_t names{}, paths{}, multiplicity{};
    std::vector<std::size_t> exact;
};

/** [Temporary] Controller references without loading either resource. */
struct VisualControllerObservation {
    LiveComponentOccurrence component;
    RED4ext::ResourcePath meshProxy;
    RED4ext::ResourcePath cookedData;
    bool proxyLoaded;
    std::vector<VisualDependency> dependencies;

    /** [ThreadSafe, Temporary] Compare one row with this controller's rows and the supplied
     * rechecked assembly, excluding the listed proxies. No ownership inference or writes. */
    [[nodiscard]] VisualDependencyMatches
    Compare(const VisualDependency& row, const LiveAssemblySnapshot& assembly,
            const std::vector<LiveMeshResourceObservation>& proxies) const;
};

/** [Temporary] Select the exact classes inspected in the requested slot. */
enum class MeshInspection : std::uint8_t { PlainMeshes, AppearanceProxies };

/** [Temporary] Owned observations from a single rechecked assembly. */
struct LiveMeshResourceInspection {
    LiveAssemblyIdentity identity;
    std::vector<LiveMeshResourceObservation> meshes;
    RED4ext::CName entityAppearance{};
    std::vector<VisualControllerObservation> controllers{};
};

using LiveMeshResourceRead = std::variant<LiveMeshResourceInspection, LiveAssemblyFailure>;

/** [Temporary, VerifiedEngineContext] Inspect plain meshes or proxies and controllers in
 * the selected right-hand slot once. If expected is supplied require identical descriptors. Honor
 * cancellation and recheck identity before delivery. Validate reflected meshResource type, size and
 * bounds before reading. Compare skinned handles with SDK fields. Return owned evidence only.
 * Catalogue membership does not establish effective appearance. No loading, calls to mutation
 * methods or change of admission. */
[[nodiscard]] LiveMeshResourceRead
InspectLiveMeshResources(ItemOwnerContext context, MeshInspection selection,
                         const LifecycleToken& token,
                         const LiveAssemblySnapshot* expected = nullptr);

/** One explicit renderer-facing property per matched mesh occurrence. No raw object writes
 * for enabled state: use the runtime-validated Toggle API. Distinct properties of the same
 * occurrence may be changed in appearance, mask, enabled order. Initial enabled=false is not
 * admitted: re-enabling is restricted to restoring a previously enabled mesh.
 */
// [Temporary] Exact SDK fixed-point local position; never a world-space offset.
using LocalPositionBits = std::array<std::int32_t, 3>;
using ComponentValue =
    std::variant<RED4ext::CName, std::uint64_t, bool, RED4ext::ResourcePath, LocalPositionBits>;

struct ComponentChange {
    std::size_t occurrence;
    ComponentValue desired;

    bool operator==(const ComponentChange&) const = default;
};

/** Value-only native component recipe and restoration baseline. Every repeated
 * type/name/mesh occurrence affected by a change must be explicitly included with agreement.
 */
struct ComponentBatch {
    LiveAssemblySnapshot baseline;
    std::vector<ComponentChange> changes;
    // [Temporary] Explicit opt-in; only one plain rigid resource change is admitted.
    bool rigidResourceTrial = false;
    // [Temporary] Authored correspondence inspection/application only.
    bool allowRigidResources = false;
    // [Temporary] Explicit single rigid leaf position-only trial.
    bool localPositionTrial = false;
};

enum class AssemblyLifetimeStatus : std::uint8_t { Untracked, Alive, Expired };

namespace Detail {
struct AssemblyLifetimeAccess;
}

/** Native-only weak witness of the exact item object captured before component mutation.
 * Does not keep the entity alive. Never send it to the worker or use it as a slot lookup.
 * Resource batches additionally retain the immutable batch, exact component weak witnesses and
 * original mesh/appearance and observed desired mesh handles for each resource occurrence.
 * Move-only; release on the verified engine context.
 */
class AssemblyLifetime {
  public:
    AssemblyLifetime() noexcept;
    ~AssemblyLifetime();
    AssemblyLifetime(AssemblyLifetime&&) noexcept;
    AssemblyLifetime& operator=(AssemblyLifetime&&) noexcept;

    /** [VerifiedEngineContext] Expired means the SDK weak handle cannot be promoted. */
    [[nodiscard]] AssemblyLifetimeStatus Status() const noexcept;

    /** [ContextClosing] Emergency process-exit fallback when native release is unavailable.
     * Abandon native backing, including any resource handles, without engine calls. Returns whether
     * backing was retained.
     */
    bool Abandon() noexcept;

  private:
    friend struct Detail::AssemblyLifetimeAccess;
    struct Backing;
    std::unique_ptr<Backing> backing;
};

struct ResolvedAppearanceReconciliation;

enum class ComponentPlanStatus : std::uint8_t { NoChanges, UnsupportedComparison, InvalidBatch };
using ComponentPlan = std::variant<ComponentBatch, ComponentPlanStatus>;

/** [WorkerThread] Build a value-only batch across explicitly compared groups. Require complete
 * unambiguous pairing and only equal or supported visual property differences; reject missing,
 * structural or unsupported repeated occurrences. An optional second preview-only comparison is
 * peer evidence: match each repeated occurrence independently and require agreement with the
 * selected group. Explicit opt-in permits unique, initially enabled world resource occurrences with
 * supported visual property changes. Never apply unrelated witness differences or request resources
 * here.
 */
[[nodiscard]] ComponentPlan PlanComponentBatch(const ResolvedAppearanceReconciliation& resolved,
                                               bool previewPeerEvidence = false);

/** [Temporary] Read-only disposition of a matched occurrence, not native admission. */
enum class CorrespondencePlanStatus : std::uint8_t {
    Unchanged,
    Proposed,
    UnsupportedFields,
    UnsupportedResourceClass,
    ResourceEvidenceUnavailable,
    AppearanceUnavailable,
    InvalidValues
};

struct CorrespondencePairPlan {
    std::size_t current;
    std::size_t desired;
    bool crossName;
    bool retainedDifferentBindings;
    CorrespondencePlanStatus status;
    bool residual{};
    bool rigidResource{};
};

struct CorrespondenceGroupPlan {
    std::vector<CorrespondencePairPlan> pairs;
    std::vector<std::size_t> unmatchedCurrent;
    std::vector<std::size_t> unmatchedDesired;
    std::vector<std::size_t> ambiguousCurrent;
    std::vector<std::size_t> ambiguousDesired;
};

enum class ProjectionStatus : std::uint8_t { NoChanges, Valid, Invalid, Unavailable, EvidenceOnly };

struct CorrespondencePlanInspection {
    std::vector<CorrespondenceGroupPlan> groups;
    std::vector<ComponentChange> changes;
    ProjectionStatus projectionStatus = ProjectionStatus::Unavailable;
    bool complete = false;
    std::optional<ComponentBatch> admittedBatch{};
    bool admittedNoOp = false;
};

struct CorrespondenceInspection;
struct ResidualGroupEvidence;

enum class CorrespondencePlanningMode : std::uint8_t {
    Inspect,
    ExperimentalPartialBatch,
    PreviewEvidence
};

/** [Temporary, WorkerThread] Inspect exact and supported cross-name pairs using the same
 * property derivation and value-only batch validation as PlanComponentBatch. Cross-name
 * projection retains the observed name and binding, requiring equal local pose and binding
 * metadata; differing reference names are reported, not rewritten. Unsupported pairs and
 * unmatched/ambiguous occurrences stay untouched. Resource proposals require the supported
 * skinned class or plain rigid resource-only pairs with singleton catalogues and
 * observed source/target catalogue evidence. All modes project supported residual
 * evidence from the same inspection. Rigid resource admission is experimental only.
 * PreviewEvidence compares authored inventory targets without validating an executable
 * batch or admitting any writes. EvidenceOnly does not imply complete coverage.
 * ExperimentalPartialBatch returns a value-only batch if
 * inspection is complete, conflict-free and unambiguous and the projection is valid. Only
 * proposed properties are included, even when authored coverage is incomplete. A complete
 * zero-change projection is admitted as a no-op, not an empty batch. Native
 * preflight and renderer verification remain necessary; production admission is unchanged.
 */
[[nodiscard]] CorrespondencePlanInspection InspectCorrespondencePlan(
    const ResolvedAppearanceReconciliation& resolved, const CorrespondenceInspection& inspection,
    CorrespondencePlanningMode mode, std::span<const ResidualGroupEvidence> residual);

/** [Temporary] Owned local-pose evidence for an existing exact or supported cross-name
 * pair, including pairs rejected by the mutation planner. Null comparisons mean unavailable.
 * Scale is a separate MeshComponent visual descriptor, not part of WorldTransform. */
struct AuthoredTransformPairEvidence {
    std::size_t target;
    CorrespondencePairPlan pair;
    RED4ext::CName currentName;
    RED4ext::CName desiredName;
    std::optional<PlacementDescriptor> currentPlacement;
    std::optional<PlacementDescriptor> desiredPlacement;
    std::optional<bool> samePosition;
    std::optional<bool> sameRotation;
    std::optional<bool> sameVisualScale;
    std::optional<bool> sameParent;
    bool sameSkinning;
};

/** [Temporary, WorkerThread] Inspect only already projected pair hypotheses; retain raw
 * fixed-point positions, quaternion values and available visual scales. No rematching,
 * transform writes, native calls or change to batch admission. */
[[nodiscard]] std::vector<AuthoredTransformPairEvidence>
InspectAuthoredTransforms(const ResolvedAppearanceReconciliation& resolved,
                          const CorrespondencePlanInspection& projection);

/** [Temporary] Classification of remaining endpoints, not evidence that an occurrence
 * can be safely suppressed or constructed. */
enum class UnmatchedDisposition : std::uint8_t {
    NoOriginalCandidates,
    AlternativesConsumed,
    UnresolvedAlternatives,
    Ambiguous,
    EvidenceUnavailable
};

enum class UnmatchedComponentKind : std::uint8_t { SkinnedMesh, RigidMesh, OtherMesh, NonMesh };

/** A declared name reference, not a resolved runtime dependency. */
struct UnmatchedNameReference {
    std::size_t occurrence;
    bool parent;
    bool skinning;
    bool outsideGroup;
};

/** [Temporary] Occurrence-level evidence after projection. Current indices are assembly-wide;
 * desired indices are local to the selected authored group. Counts of matching declared names
 * include duplicates; zero does not establish that an engine binding is absent. */
struct UnmatchedComponentEvidence {
    std::size_t target;
    std::size_t occurrence;
    bool desired;
    UnmatchedDisposition disposition;
    UnmatchedComponentKind kind;
    std::optional<ComponentOwnership> ownership;
    bool enabled;
    std::optional<std::uint64_t> chunkMask;
    std::size_t originalCandidates;
    std::size_t remainingCandidates;
    std::size_t nameMatches;
    std::optional<std::size_t> parentTargets;
    std::optional<std::size_t> skinningTargets;
    std::vector<UnmatchedNameReference> referrers;
};

/** [Temporary, WorkerThread] Classify unmatched and ambiguous endpoints using the existing
 * inspection and projection. Current name references cover the entire observed assembly;
 * desired references cover only the selected definition. No new resource loads, native
 * access, suppression, injection, pairing or admission. */
[[nodiscard]] std::vector<UnmatchedComponentEvidence>
InspectUnmatchedComponents(const ResolvedAppearanceReconciliation& resolved,
                           const CorrespondenceInspection& inspection,
                           const CorrespondencePlanInspection& projection);

/** [Temporary] Shape of an unmatched region in the declared name-reference graph,
 * not a runtime dependency or a removal/construction policy. */
enum class ComponentSubtreeShape : std::uint8_t { Singleton, Tree, Complex };

enum class ComponentSubtreeLinkKind : std::uint8_t {
    Internal,
    Matched,
    UnsupportedPair,
    OutsideGroup,
    Unclassified,
    Unrepresented
};

/** Declared link from dependent to binding target. Missing target means the name was not
 * represented in the inspected descriptors. Parent and skinning can share one link. */
struct ComponentSubtreeLink {
    std::size_t dependent;
    std::optional<std::size_t> anchor;
    RED4ext::CName name;
    bool parent;
    bool skinning;
    ComponentSubtreeLinkKind kind;
    bool incoming;
};

struct ComponentSubtreeEvidence {
    std::size_t target;
    bool desired;
    ComponentSubtreeShape shape;
    std::vector<std::size_t> members;
    std::vector<std::size_t> roots;
    std::vector<ComponentSubtreeLink> links;
    std::size_t nonMesh;
    std::size_t uncertain;
};

/** [Temporary, WorkerThread] Partition UCC endpoints into weakly connected regions of
 * declared parent/skinning links. Shared external anchors do not merge regions. Preserve
 * ambiguous links and boundaries (including unsupported pairs and outside-group dependents).
 * Tree describes internal topology only; no native access or executable admission. */
[[nodiscard]] std::vector<ComponentSubtreeEvidence>
InspectComponentSubtrees(const ResolvedAppearanceReconciliation& resolved,
                         const CorrespondencePlanInspection& projection,
                         std::span<const UnmatchedComponentEvidence> unmatched);

/** [Temporary] Requirements represented by an existing correspondence, not new operations. */
enum class CompositionPairKind : std::uint8_t {
    PropertyOnly,
    ResourceBearing,
    Unsupported,
    RetainedBinding
};

struct CompositionPairDelta {
    std::size_t target;
    CorrespondencePairPlan pair;
    CompositionPairKind kind;
    std::size_t steps;
    bool resourceDifference;
    bool placementDifference;
    bool skinningDifference;
};

/** [Temporary] Observed region content; other mesh classes remain auxiliary/opaque.
 * Direction describes authored coverage, not authorization to add or remove anything. */
enum class CompositionRegionKind : std::uint8_t { Visual, Auxiliary, Mixed };

struct CompositionRegionDelta {
    std::size_t region;
    CompositionRegionKind kind;
    std::size_t noOriginal;
    std::size_t consumed;
    std::size_t competing;
    std::size_t uncertain;
    std::size_t incoming;
    std::size_t nonMatchedBoundary;
};

/** [Temporary] Value-only diagnostic joining existing projection and region evidence.
 * Accounted means the reported steps and endpoints are represented, not executable coverage. */
struct AuthoredCompositionDelta {
    bool accounted = false;
    bool complete = false;
    std::size_t unchanged = 0;
    std::vector<CompositionPairDelta> pairs;
    std::vector<CompositionRegionDelta> regions;
};

/** [Temporary, WorkerThread] Classify existing paired requirements and unmatched region content
 * without generating correspondence, suppression, construction or native operations.
 * Keep proposed descriptor steps separate from unsupported fields, retained bindings,
 * unresolved competitors, opaque classes and boundary limitations. */
[[nodiscard]] AuthoredCompositionDelta
InspectAuthoredCompositionDelta(const ResolvedAppearanceReconciliation& resolved,
                                const CorrespondencePlanInspection& projection,
                                std::span<const UnmatchedComponentEvidence> unmatched,
                                std::span<const ComponentSubtreeEvidence> regions);

enum class ComponentWriteStatus : std::uint8_t {
    Verified,
    InvalidBatch,
    Cancelled,
    AssemblyUnavailable,
    ObservationChanged,
    RefreshUnavailable,
    RefreshFailed,
    VerificationFailed,
    UnexpectedException,
    Pending
};

/** Native-local phase of a resource-capable batch. None is used for synchronous batches.
 * Retained descriptor batches also use verification phases. Pending phases must be advanced
 * explicitly; observed descriptor state is not a job fence.
 */
enum class ComponentBatchPhase : std::uint8_t {
    None,
    AwaitApplyResource,
    AwaitDescriptorVerification,
    Applied,
    DescriptorFailure,
    AwaitRestoreResource,
    Restored,
    OriginalResourcesVerified,
    AwaitRestoredAppearanceVerification
};

enum class ComponentProperty : std::uint8_t {
    MeshAppearance,
    ChunkMask,
    Enabled,
    MeshResource,
    LocalPosition
};

struct VerifiedComponentChange {
    std::size_t occurrence;
    ComponentProperty property;
};

/** Effective appearance observation, independent of declared descriptor verification. */
enum class EffectiveAppearanceState : std::uint8_t {
    Exact,
    NativeFallback,
    Unavailable,
    Inconsistent,
    Disabled
};

struct ComponentEffectiveAppearance {
    std::size_t occurrence;
    RED4ext::CName declared;
    RED4ext::CName effective;
    EffectiveAppearanceState state = EffectiveAppearanceState::Unavailable;
};

struct ComponentWriteResult {
    ComponentWriteStatus status;
    std::size_t attempted = 0;
    std::size_t refreshed = 0;
    std::optional<LiveAssemblyFailure> assemblyFailure;
    std::vector<VerifiedComponentChange> verifiedSteps{};
    ComponentBatchPhase phase = ComponentBatchPhase::None;
    std::vector<ComponentEffectiveAppearance> effectiveAppearances{};
};

struct ResolvedLiveAppearance;

/** [Temporary] Indices of two enabled preview meshes sharing one controller dependency.
 * The weapon provider resolves from the root record and the other from an installed part. */
struct DuplicateMeshPair {
    std::size_t weapon;
    std::size_t part;
};

/** [Temporary] Independent barrel and weapon projections for one controller dependency.
 * Missing means an endpoint was not paired. Agreement concerns desired mesh values and
 * enabled state only. It never authorizes retaining or replacing a binding. */
enum class PreviewPeerOutcome : std::uint8_t { Missing, Unsupported, Different, Unchanged, Agreed };

/** [Temporary, WorkerThread] Compare one observed part/weapon pair against the first and
 * second authored targets respectively. Reads only owned values. No batch is created. */
[[nodiscard]] PreviewPeerOutcome
ComparePreviewPeer(const ResolvedAppearanceReconciliation& resolved,
                   const CorrespondencePlanInspection& projection, DuplicateMeshPair pair);

// [Temporary] AXL8b. Group variants cover only controller-matched pairs of the anchored part.
enum class DuplicateMeshSelection : std::uint8_t { Weapon, Part, Both, Group, WeaponGroup, PartGroup };

using DuplicateMeshRead = std::variant<std::vector<DuplicateMeshPair>, LiveAssemblyFailure>;

/** [Temporary, VerifiedEngineContext] Recheck the preview and return unambiguous pairs in
 * controller order. No engine handles escape. Empty means no eligible pairs. */
[[nodiscard]] DuplicateMeshRead InspectDuplicateMeshes(const ResolvedLiveAppearance& live,
                                                       const LifecycleToken& token);

/** [Temporary] Select the anchor pair alone or the DMR3 two-pair control. */
enum class DuplicateFinishScope : std::uint8_t { Anchor, TwoMatchingPairs };

/** [Temporary] Value-only evidence in anchor weapon catalogue order. */
struct DuplicateFinishes {
    RED4ext::CName original;
    std::vector<std::size_t> occurrences;
    std::vector<RED4ext::CName> alternatives;
};

using DuplicateFinishRead = std::variant<DuplicateFinishes, ComponentWriteStatus>;

/** [Temporary, VerifiedEngineContext] Recheck the named preview pair and selected scope.
 * Return unique shared alternatives to the exact loaded finish or a failure status.
 * Empty alternatives indicate a valid selection without a compatible change. No writes. */
[[nodiscard]] DuplicateFinishRead InspectDuplicateFinishes(const ResolvedLiveAppearance& live,
                                                           RED4ext::CName name,
                                                           DuplicateFinishScope scope,
                                                           const LifecycleToken& token);

/** [Temporary] Single-use preview visibility or finish trial. Retain on the verified context from
 * first attempt through restoration or expiry. Never pass to the worker. */
class DuplicateMeshTrial {
  public:
    /** [VerifiedEngineContext] Recheck the named anchor. Disable either or both sides of it, or
     * of all eligible pairs sharing its installed provider and definition.
     * Verify the full assembly. Any attempt requires restoration. */
    [[nodiscard]] ComponentWriteResult Hide(const ResolvedLiveAppearance& live, RED4ext::CName name,
                                            DuplicateMeshSelection selection,
                                            const LifecycleToken& token);

    /** [Temporary, VerifiedEngineContext] Recheck the named selection and apply desired to all
     * peers only if they still share the exact original and support the new finish. Any attempted
     * batch requires restoration. */
    [[nodiscard]] ComponentWriteResult ApplyFinish(const ResolvedLiveAppearance& live,
                                                   RED4ext::CName name, DuplicateFinishScope scope,
                                                   RED4ext::CName original, RED4ext::CName desired,
                                                   const LifecycleToken& token);

    /** [VerifiedEngineContext] Check held state, witnesses and effective finishes. No writes. */
    [[nodiscard]] ComponentWriteResult Verify(const LifecycleToken& token) const;

    /** [VerifiedEngineContext] Restore only the selected original attached components.
     * Retain the trial if the returned status is not Verified. */
    [[nodiscard]] ComponentWriteResult Restore(const LifecycleToken& token);

    /** [VerifiedEngineContext] Return the weak item state without acquiring a new target. */
    [[nodiscard]] AssemblyLifetimeStatus Lifetime() const noexcept
    {
        return lifetime.Status();
    }

    /** [ContextClosing] Abandon native backing when engine access has already ended. */
    void Abandon() noexcept
    {
        static_cast<void>(lifetime.Abandon());
    }

  private:
    ComponentBatch batch{};
    AssemblyLifetime lifetime;
    // Opposite occurrences in batch order. They must stay untouched through restoration.
    std::vector<std::size_t> isolatedPeers;
};

/** [VerifiedEngineContext] Reacquire exact attached owner/weapon and validate the
 * entire baseline and every affected occurrence/method before changing any field.
 * Synchronous batches apply appearance, mask, enabled in order; resource batches
 * submit the first ChangeResource(wait=false) and return Pending. Resource batches require
 * a lifetime witness. Retain the immutable batch and native backing after any attempt.
 * This is not atomic; no record/layout edits.
 */
[[nodiscard]] ComponentWriteResult ApplyComponentBatch(const ComponentBatch& batch,
                                                       const LifecycleToken& token,
                                                       AssemblyLifetime* lifetime = nullptr);

/** [VerifiedEngineContext] Advance a previously admitted resource batch without blocking.
 * Verify each effective resource before submitting the next; apply descriptors after all resources;
 * then verify the complete state in another invocation. Also observes pending restoration. Never
 * replay a submitted resource or an attempted descriptor stage. Explicit appearance changes on
 * replaced components require the requested name on the new mesh and the original name on
 * the original mesh. A missing retained declared name may resolve to a valid native fallback
 * during either resource transition. Retain backing on Pending or failure.
 */
[[nodiscard]] ComponentWriteResult AdvanceComponentBatch(const ComponentBatch& batch,
                                                         const LifecycleToken& token,
                                                         AssemblyLifetime& lifetime);

/** [VerifiedEngineContext] Restore only the same exact attached assembly. Synchronous batches
 * restore in reverse order. Resource batches restore masks, enabled state and unrelated
 * appearances first, then submit original resources in reverse order, one pending submission
 * at a time. AdvanceComponentBatch verifies original resources (including a native fallback
 * for a retained donor-only name) before restoring deferred original appearance names.
 * No restore is submitted while initial resource application is pending. A failed stage is
 * not retirement.
 */
[[nodiscard]] ComponentWriteResult
RestoreComponentBatch(const ComponentBatch& batch, const LifecycleToken& token,
                      const AssemblyLifetime* lifetime = nullptr);

/** [VerifiedEngineContext] Read-only verification of the full applied or restored state.
 * Resource batches must have reached the corresponding terminal phase through Advance;
 * verify never submits or advances. Checks exact identity, copied fields, and effective
 * mesh/appearance handles. On a replacement resource, a missing unchanged declared
 * appearance may resolve to an effective catalogue handle; explicit appearance changes
 * and restoration remain exact. Retained descriptor batches report effective appearance
 * observations independently of declared-state verification. No renderer-readiness or job-fence
 * guarantee.
 */
[[nodiscard]] ComponentWriteResult VerifyComponentBatch(const ComponentBatch& batch, bool restored,
                                                        const LifecycleToken& token,
                                                        const AssemblyLifetime* lifetime = nullptr);

/** Session-owned component batch, with scheduled verification for descriptor-only writes. Keeps the
 * immutable recipe and exact native witnesses independently of a consumer command or target-demand
 * token. The consumer schedules observations; no polling, callbacks or engine work occurs here
 * except on explicit calls. Destroy on the verified engine context, or Abandon on exit.
 */
class ComponentBatchExecution {
  public:
    /** [VerifiedEngineContext] Own a prepared component recipe and its session; no write. */
    ComponentBatchExecution(ComponentBatch batch, LifecycleToken session);

    /** [VerifiedEngineContext] Admit the initial application once. Relevance can cancel
     * admission, but after a write the session owns continuation and restoration. */
    [[nodiscard]] ComponentWriteResult Apply(const LifecycleToken& relevance);

    /** [VerifiedEngineContext] Verify the pending stage and advance at most one stage. */
    [[nodiscard]] ComponentWriteResult Advance();

    /** [VerifiedEngineContext] Request restoration; the adapter rejects incompatible phases. */
    [[nodiscard]] ComponentWriteResult Restore();

    /** [VerifiedEngineContext] Read-only observation of the exact retained assembly.
     * Pending is not terminal success; a subsequent Advance checks the full expected transition.
     */
    [[nodiscard]] ComponentWriteResult Verify() const;

    /** [VerifiedEngineContext] Immutable original recipe, including baseline. */
    [[nodiscard]] const ComponentBatch& Batch() const noexcept
    {
        return batch;
    }

    /** [VerifiedEngineContext] Last observed adapter phase. */
    [[nodiscard]] ComponentBatchPhase Phase() const noexcept
    {
        return phase;
    }

    /** [VerifiedEngineContext] Inspect the original item weak witness independently of
     * slot/target availability. Expired permits retirement, not a claim of restoration. */
    [[nodiscard]] AssemblyLifetimeStatus LifetimeStatus() const noexcept
    {
        return lifetime.Status();
    }

    /** [VerifiedEngineContext] Whether restoration has been submitted. */
    [[nodiscard]] bool Restoring() const noexcept;

    /** [ContextClosing] Abandon native backing when engine release is unavailable. */
    bool Abandon() noexcept
    {
        return lifetime.Abandon();
    }

  private:
    ComponentBatch batch;
    LifecycleToken session;
    AssemblyLifetime lifetime;
    ComponentBatchPhase phase = ComponentBatchPhase::None;
    bool started = false;
};

} // namespace IronFixer
