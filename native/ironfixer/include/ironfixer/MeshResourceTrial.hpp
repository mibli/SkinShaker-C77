#pragma once

#include <ironfixer/AppearanceReconciliation.hpp>
#include <ironfixer/ComponentApplication.hpp>
#include <ironfixer/MeshResourceEvidence.hpp>

#include <memory>

namespace IronFixer {

// [Temporary] Explicit, world-only consumer of the resource-capable reconciliation adapter.
enum class MeshTrialAction : std::uint8_t {
    Capture,
    Apply,
    Verify,
    Restore,
    Discard,
    Advance,
    CaptureMore,
    Map,
    List,
    Compare,
    ApplyCompatible,
    ApplyFallback,
    ApplyFallbackMask,
    ApplyResourceFirst,
    ApplyResourceFirstMask,
    ApplyAsymmetric,
    ApplyAsymmetricMask,
    ApplyMultiResource,
    CaptureRigid,
    ApplyRigid,
    CaptureLocalPosition,
    ApplyLocalPosition
};
enum class MeshTrialStatus : std::uint8_t {
    DonorCaptured,
    ApplySubmitted,
    AppliedObserved,
    RestoreSubmitted,
    RestoredObserved,
    Discarded,
    InvalidPhase,
    AssemblyUnavailable,
    ComponentUnavailable,
    IncompatibleDonor,
    BindingMismatch,
    AppearanceMismatch,
    SignatureMismatch,
    ObservationChanged,
    EffectiveResourceNotObserved,
    InvocationUnconfirmed,
    Cancelled,
    PlanRejected,
    Pending,
    DescriptorVerificationPending,
    RestoredAwaitingFinalCheck,
    DonorTargetMapped,
    ComponentsListed,
    ComparisonObserved,
    InspectionLimitExceeded,
    SharedAppearanceSubmitted,
    OriginalResourceObserved,
    OriginalAppearanceSubmitted,
    DeferredAppearanceSubmitted,
    OriginalResourceFallbackObserved
};

/** [Temporary] Read-only handle/catalogue evidence. A valid resource handle does not establish
 * rendered visibility or a completed appearance job.
 */
struct MeshFallbackEvidence {
    bool meshPresent = false;
    bool appearancePresent = false;
    bool declaredInEffectiveCatalogue = false;
    bool effectiveInCatalogue = false;
    bool effectiveCatalogueHandle = false;
};

struct MeshTrialComponentEvidence {
    std::size_t occurrence;
    RED4ext::CName name;
    RED4ext::ResourcePath provider;
    RED4ext::ResourcePath originalResource;
    RED4ext::ResourcePath observedResource;
    RED4ext::ResourcePath effectiveResource;
    RED4ext::CName originalAppearance;
    RED4ext::CName observedAppearance;
    RED4ext::CName effectiveAppearance;
    std::uint64_t originalMask;
    std::uint64_t observedMask;
    bool originalEnabled;
    bool observedEnabled;
    RED4ext::CName type;
    RED4ext::CName definition;
    std::optional<RED4ext::CName> visibilityAnimationParam{};
    std::optional<RED4ext::CName> renderingPlaneAnimationParam{};
    std::optional<RED4ext::CName> parentBinding{};
    std::optional<RED4ext::CName> skinBinding{};
    std::optional<MeshFallbackEvidence> catalogue{};
};

/** [Temporary] Component state and resource metadata. Names are ordered as stored by the
 * engine; a chunk material entry or animation parameter is not a visibility evaluation.
 */
struct MeshComponentInspection {
    RED4ext::ent::EntityID weapon;
    RED4ext::ResourcePath entityTemplate;
    std::size_t occurrence;
    ComponentDescriptor descriptor;
    RED4ext::ResourcePath effectiveResource;
    RED4ext::CName effectiveAppearance;
    RED4ext::CName visibilityAnimationParam;
    RED4ext::CName renderingPlaneAnimationParam;
    std::vector<RED4ext::CName> bones{};
    std::size_t boneRigMatrixCount{};
    std::vector<RED4ext::CName> floatTracks{};
    std::vector<RED4ext::CName> materialNames{};
    std::vector<MeshAppearanceInspection> appearances{};
    std::size_t nullAppearances{};
};

/** [Temporary] Both explicitly selected occurrences, copied without requesting resources
 * or deciding whether a differing descriptor authorizes a transplant.
 */
struct MeshCompatibilityEvidence {
    MeshComponentInspection donor;
    MeshComponentInspection target;
    bool sameAssembly;
};

/** [Temporary] Shared-appearance round trip, separate from the generalized adapter phase. */
enum class MeshBridgeStage : std::uint8_t {
    AwaitSharedAppearance,
    Resource,
    OriginalResource,
    AwaitOriginalAppearance
};

struct MeshTrialResult {
    MeshTrialStatus status;
    RED4ext::ent::EntityID weapon{};
    RED4ext::ResourcePath original{};
    RED4ext::ResourcePath desired{};
    std::optional<ComponentWriteResult> adapter{};
    std::optional<std::uint64_t> originalMask{};
    std::optional<std::uint64_t> observedMask{};
    RED4ext::ResourcePath observedResource{};
    RED4ext::ResourcePath effectiveResource{};
    std::vector<MeshTrialComponentEvidence> components{};
    std::optional<MeshCompatibilityEvidence> comparison{};
    std::optional<MeshBridgeStage> bridgeStage{};
    std::optional<MeshFallbackEvidence> fallback{};
    bool resourceFirst = false;
    bool asymmetric = false;
    bool multiResource = false;
    bool authored = false;
    bool rigid = false;
    bool localPosition = false;

    struct PositionEvidence {
        LocalPositionBits original;
        LocalPositionBits desired;
        LocalPositionBits observed;
        LocalPositionBits world;
    };

    std::optional<PositionEvidence> position{};
};

using MeshTrialPreparation = std::variant<AppearanceReconciliationRecipe, MeshTrialResult>;

/** [Temporary] Value-only evidence of the common adapter's original assembly lifetime. */
struct MeshTrialLifetimeEvidence {
    AssemblyLifetimeStatus status;
    LiveAssemblyIdentity identity;
    ComponentBatchPhase phase;
};

/** [Temporary] Holds a typed observed donor and exact batch only on the native context.
 * The caller explicitly selects one or more donor and target names. The recipe requests
 * donor paths, masks and diagnostic companion visual changes. Staging and phase validation belong
 * to the adapter.
 */
class MeshResourceTrial {
  public:
    MeshResourceTrial() noexcept;
    ~MeshResourceTrial();

    /** [VerifiedEngineContext] Capture, compare, list, advance, verify, restore, or discard the
     * trial. Compare uses the last captured donor and explicitly named live target; no mutation.
     * ApplyCompatible stages one explicit same-template resource exchange using a shared mesh
     * appearance and preserving target placement/skinning. Advance and restore use separate
     * immutable adapter batches; no new observation is adopted as a restoration baseline.
     * ApplyFallback intentionally submits a single resource with an unsupported declared mesh
     * appearance through the common adapter. ApplyFallbackMask also requests a zero chunk mask.
     * Verify/advance/restore follow the ordinary adapter phases.
     * ApplyResourceFirst uses a single reusable resource/appearance batch with a shared
     * explicit name. ApplyResourceFirstMask additionally hides the selected component.
     * ApplyAsymmetric uses the same common mixed batch with a donor-only explicit
     * appearance. ApplyAsymmetricMask also requests a zero chunk mask. These modes
     * exercise native return-resource fallback before deferred appearance restoration.
     * ApplyMultiResource takes two captured donors, explicitly mapped to distinct target
     * occurrences, and applies their mesh paths and differing observed appearance names.
     * List observes mesh states and available skinned animation parameters. Verify is read-only and
     * releases backing only after confirmed restoration.
     */
    [[nodiscard]] MeshTrialResult Execute(MeshTrialAction action, RED4ext::CName component,
                                          const LifecycleToken& session);

    /** [VerifiedEngineContext] Validate donor and target, copy an opt-in mixed-property
     * reconciliation recipe for the worker. Does not mutate or retain a target entity.
     */
    [[nodiscard]] MeshTrialPreparation PrepareApply(RED4ext::CName component,
                                                    const LifecycleToken& session);

    /** [VerifiedEngineContext] Retain the single mixed batch, submit it to the common adapter.
     * The trial never creates or mutates intermediate baselines.
     */
    [[nodiscard]] MeshTrialResult ApplyPrepared(ComponentBatch batch, const LifecycleToken& session,
                                                const LifecycleToken& relevance);

    [[nodiscard]] bool Active() const noexcept;
    [[nodiscard]] bool Outstanding() const noexcept;

    /** [Temporary, VerifiedEngineContext] Admit the explicitly planned authored component
     * projection without captured donors. Common native preflight checks the exact baseline.
     * Retain backing after any attempted submission, including uncertain outcomes. */
    [[nodiscard]] MeshTrialResult ApplyAuthored(ComponentBatch batch, const LifecycleToken& session,
                                                const LifecycleToken& relevance);

    /** [VerifiedEngineContext] Whether the common batch permits automatic progression. */
    [[nodiscard]] bool AutomaticBatch() const noexcept;

    /** [VerifiedEngineContext] Read-only exact assembly check before resuming the MRB
     * continuation. Does not advance or release backing, even if restoration is verified. */
    [[nodiscard]] ComponentWriteResult CheckResume(const LifecycleToken& session) const;
    /** [VerifiedEngineContext] Inspect the common adapter's weak item witness. Only Expired
     * retires the trial and releases backing, without any component write or restoration claim.
     * No evidence for a donor-only capture or the isolated compatibility bridge. */
    [[nodiscard]] std::optional<MeshTrialLifetimeEvidence> ReconcileAssemblyLifetime() noexcept;

    [[nodiscard]] bool SessionExpired() const noexcept;

    /** [SerializedContextOwner] Release the trial on the native context; otherwise abandon
     * only its native backing for process exit. Never imply restoration on shutdown.
     */
    void Close(bool nativeAccess) noexcept;

  private:
    [[nodiscard]] MeshTrialResult BeginCompatible(RED4ext::CName component,
                                                  const LifecycleToken& session);
    [[nodiscard]] MeshTrialResult ContinueCompatible(MeshTrialAction action,
                                                     const LifecycleToken& session);
    [[nodiscard]] MeshTrialResult BeginFallback(RED4ext::CName component,
                                                const LifecycleToken& session, bool changeMask);
    [[nodiscard]] MeshTrialResult BeginResourceAppearance(RED4ext::CName component,
                                                          const LifecycleToken& session,
                                                          MeshTrialAction action);
    [[nodiscard]] MeshTrialResult BeginMultiResource(RED4ext::CName component,
                                                     const LifecycleToken& session);
    [[nodiscard]] MeshTrialResult ExecuteRigid(MeshTrialAction action, RED4ext::CName component,
                                               const LifecycleToken& session);
    struct Backing;
    std::unique_ptr<Backing> backing;
};

} // namespace IronFixer
