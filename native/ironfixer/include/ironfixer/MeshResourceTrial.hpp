#pragma once

#include <ironfixer/AppearanceReconciliation.hpp>
#include <ironfixer/ComponentApplication.hpp>

#include <memory>

namespace IronFixer {

// [Temporary] Explicit, world-only consumer of the resource-capable reconciliation adapter.
enum class MeshTrialAction : std::uint8_t { Capture, Apply, Verify, Restore, Discard };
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
    PlanRejected
};

struct MeshTrialResult {
    MeshTrialStatus status;
    RED4ext::ent::EntityID weapon{};
    RED4ext::ResourcePath original{};
    RED4ext::ResourcePath desired{};
    std::optional<ComponentWriteResult> adapter{};
};

using MeshTrialPreparation = std::variant<AppearanceReconciliationRecipe, MeshTrialResult>;

/** [Temporary] Holds a typed observed donor and exact batch only on the native context.
 * The caller explicitly selects target and donor names. Only the mesh path is projected
 * onto the target name; no inferred donor correspondence or engine method invocation here.
 */
class MeshResourceTrial {
  public:
    MeshResourceTrial() noexcept;
    ~MeshResourceTrial();

    /** [VerifiedEngineContext] Capture, verify, restore, or discard the trial. */
    [[nodiscard]] MeshTrialResult Execute(MeshTrialAction action, RED4ext::CName component,
                                          const LifecycleToken& session);

    /** [VerifiedEngineContext] Validate donor and target, copy an opt-in resource-only
     * reconciliation recipe for the worker. Does not mutate or retain a target entity.
     */
    [[nodiscard]] MeshTrialPreparation PrepareApply(RED4ext::CName component,
                                                    const LifecycleToken& session);

    /** [VerifiedEngineContext] Accept only the explicit prepared resource batch and
     * hand it to the common adapter. Retain the recipe before any attempted write.
     */
    [[nodiscard]] MeshTrialResult ApplyPrepared(ComponentBatch batch, const LifecycleToken& session,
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
