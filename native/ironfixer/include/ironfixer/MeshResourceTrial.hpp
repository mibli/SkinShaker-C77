#pragma once

#include <ironfixer/AppearanceReconciliation.hpp>
#include <ironfixer/ComponentApplication.hpp>

#include <memory>

namespace IronFixer {

// [Temporary] Explicit, world-only consumer of the resource-capable reconciliation adapter.
enum class MeshTrialAction : std::uint8_t { Capture, Apply, Verify, Restore, Discard, Advance };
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
    RestoredAwaitingFinalCheck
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
};

using MeshTrialPreparation = std::variant<AppearanceReconciliationRecipe, MeshTrialResult>;

/** [Temporary] Holds a typed observed donor and exact batch only on the native context.
 * The caller explicitly selects donor and target names. The recipe requests one donor path
 * and a diagnostic mask on the target. Staging and phase validation belong to the adapter.
 */
class MeshResourceTrial {
  public:
    MeshResourceTrial() noexcept;
    ~MeshResourceTrial();

    /** [VerifiedEngineContext] Capture, advance, verify, restore, or discard the trial.
     * Verify is read-only and releases backing only after confirmed restoration.
     */
    [[nodiscard]] MeshTrialResult Execute(MeshTrialAction action, RED4ext::CName component,
                                          const LifecycleToken& session);

    /** [VerifiedEngineContext] Validate donor and target, copy an opt-in resource-and-mask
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
