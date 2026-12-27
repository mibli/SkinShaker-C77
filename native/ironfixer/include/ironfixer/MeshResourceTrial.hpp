#pragma once

#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include <functional>
#include <memory>
#include <vector>

namespace IronFixer {

// [Temporary] Explicit, world-only trial. ChangeResource submits Codeware-owned jobs, not
// a synchronous renderer transaction. A later user-triggered observation is not a job fence.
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
    Cancelled
};

/** [Temporary] Ordered, copied bone names of the exact resources before replacement. */
struct MeshBoneObservation {
    std::vector<RED4ext::CName> donor;
    std::vector<RED4ext::CName> original;
};

using MeshBoneObserver = std::function<void(const MeshBoneObservation&)>;

/** [Temporary] Copied signature metadata; no live RTTI pointers cross the boundary. */
struct MeshRttiParameter {
    RED4ext::CName name{};
    RED4ext::CName type{};
    RED4ext::CName computedType{};
    RED4ext::CName innerType{};
    std::uint32_t size = 0;
    std::uint32_t alignment = 0;
    int kind = -1;
    bool optional = false;
    bool out = false;
};

/** [Temporary] One candidate at the nearest declaring class, with its validation outcome. */
struct MeshMethodObservation {
    RED4ext::CName declaringClass{};
    RED4ext::CName fullName{};
    bool isStatic = false;
    bool isNative = false;
    std::vector<MeshRttiParameter> parameters{};
    MeshRttiParameter result{};
    const char* decision = "method missing";
};

using MeshMethodObserver = std::function<void(const MeshMethodObservation&)>;

struct MeshTrialResult {
    MeshTrialStatus status;
    RED4ext::ent::EntityID weapon{};
    RED4ext::ResourcePath original{};
    RED4ext::ResourcePath desired{};
    RED4ext::ResourcePath declared{};
    RED4ext::ResourcePath effective{};
    RED4ext::CName effectiveAppearance{};
    RED4ext::CName componentType{};
};

/** [Temporary] Native-only ownership of one observed donor mesh and one target baseline.
 * No polling, spawning, direct resource-field writes, retained entity strong references
 * or asynchronous plugin callbacks. Only explicit commands can mutate the exact drawn world
 * assembly.
 */
class MeshResourceTrial {
  public:
    MeshResourceTrial() noexcept;
    ~MeshResourceTrial();

    /** [VerifiedEngineContext] Capture/replace/observe/restore the selected exact component.
     * Capture and Apply require explicit component names; Verify and Restore reuse the baseline.
     * Observers receive synchronous, copied diagnostics before a resource change.
     * They are never retained. The session token, not command relevance, owns retained backing.
     */
    [[nodiscard]] MeshTrialResult Execute(MeshTrialAction action, RED4ext::CName component,
                                          const LifecycleToken& session,
                                          const MeshBoneObserver& observeBones,
                                          const MeshMethodObserver& observeMethod);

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
