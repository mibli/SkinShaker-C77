#pragma once

#include <ironfixer/AppearanceReconciliation.hpp>
#include <ironfixer/ComponentApplication.hpp>

#include <memory>

namespace IronFixer {

// [Temporary] Explicit, world-only consumer of the resource-capable reconciliation adapter.
enum class MeshTrialAction : std::uint8_t { Capture, Apply, Verify, Restore, Discard };
enum class MeshTrialOrder : std::uint8_t { MaskBeforeResource, ResourceBeforeMask };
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
    MaskApplied,
    MaskRestored,
    AppliedMaskReset,
    DescriptorWriteFailed,
    MaskFirstApplied,
    MaskOnlyRestored
};

struct MeshTrialResult {
    MeshTrialStatus status;
    RED4ext::ent::EntityID weapon{};
    RED4ext::ResourcePath original{};
    RED4ext::ResourcePath desired{};
    std::optional<ComponentWriteResult> adapter{};
    std::optional<ComponentWriteResult> maskAdapter{};
    std::optional<MeshTrialOrder> order{};
    std::optional<std::uint64_t> originalMask{};
    std::optional<std::uint64_t> observedMask{};
    RED4ext::ResourcePath observedResource{};
    RED4ext::ResourcePath effectiveResource{};
    bool maskReset = false;
};

/** [Temporary] Two value-only adapter batches with explicit intermediate baselines.
 * Resource change is planned by reconciliation; mask zero is a deliberate diagnostic input.
 */
struct MeshTrialPlan {
    MeshTrialOrder order;
    ComponentBatch resource;
    ComponentBatch mask;
};

/** [WorkerThread] Split an isolated resource plan into the two experimental stages.
 * No general mixed batch is admitted by the component adapter yet.
 */
[[nodiscard]] std::optional<MeshTrialPlan> PlanMeshResourceTrial(ComponentBatch resource,
                                                                 MeshTrialOrder order);

using MeshTrialPreparation = std::variant<AppearanceReconciliationRecipe, MeshTrialResult>;

/** [Temporary] Holds a typed observed donor and exact batch only on the native context.
 * The caller explicitly selects target and donor names. The worker projects the mesh path
 * and creates a diagnostic mask stage. No inferred donor correspondence or raw writes.
 */
class MeshResourceTrial {
  public:
    MeshResourceTrial() noexcept;
    ~MeshResourceTrial();

    /** [VerifiedEngineContext] Capture, verify, restore, or discard the trial.
     * Verify may advance an explicitly verified resource stage into the next mask stage.
     */
    [[nodiscard]] MeshTrialResult Execute(MeshTrialAction action, RED4ext::CName component,
                                          const LifecycleToken& session);

    /** [VerifiedEngineContext] Validate donor and target, copy an opt-in resource-only
     * reconciliation recipe for the worker. Does not mutate or retain a target entity.
     */
    [[nodiscard]] MeshTrialPreparation PrepareApply(RED4ext::CName component,
                                                    const LifecycleToken& session);

    /** [VerifiedEngineContext] Accept only the explicit two-stage plan and
     * hand it to the common adapter in the selected order. Retain the recipe before any attempted
     * write.
     */
    [[nodiscard]] MeshTrialResult ApplyPrepared(MeshTrialPlan plan, const LifecycleToken& session,
                                                const LifecycleToken& relevance);

    [[nodiscard]] bool Active() const noexcept;
    [[nodiscard]] bool Outstanding() const noexcept;
    [[nodiscard]] bool SessionExpired() const noexcept;

    /** [SerializedContextOwner] Release the trial on the native context; otherwise abandon
     * only its native backing for process exit. Never imply restoration on shutdown.
     */
    void Close(bool nativeAccess) noexcept;

  private:
    struct Backing;
    std::unique_ptr<Backing> backing;
};

} // namespace IronFixer
