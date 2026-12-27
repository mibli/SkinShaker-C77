#pragma once

#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include <cstdint>
#include <memory>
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

/** One explicit renderer-facing property per matched mesh occurrence. No raw object writes
 * for enabled state: use the runtime-validated Toggle API. Distinct properties of the same
 * occurrence may be changed in appearance, mask, enabled order. Initial enabled=false is not
 * admitted: re-enabling is restricted to restoring a previously enabled mesh.
 */
using ComponentValue = std::variant<RED4ext::CName, std::uint64_t, bool, RED4ext::ResourcePath>;

struct ComponentChange {
    std::size_t occurrence;
    ComponentValue desired;
};

/** Value-only native component recipe and restoration baseline. Every repeated
 * type/name/mesh occurrence affected by a change must be explicitly included with agreement.
 */
struct ComponentBatch {
    LiveAssemblySnapshot baseline;
    std::vector<ComponentChange> changes;
};

enum class AssemblyLifetimeStatus : std::uint8_t { Untracked, Alive, Expired };

namespace Detail {
struct AssemblyLifetimeAccess;
}

/** Native-only weak witness of the exact item object captured before component mutation.
 * Does not keep the entity alive. Never send it to the worker or use it as a slot lookup.
 * Resource-only batches additionally retain the exact component weak witness and original/
 * observed desired mesh handles. Move-only; release on the verified engine context.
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

/** [WorkerThread] Build a value-only batch for one explicitly compared group. Require complete
 * unambiguous pairing and only equal or supported visual property differences; reject missing,
 * structural or unsupported repeated occurrences. An optional second preview-only comparison is
 * peer evidence: match each repeated occurrence independently and require agreement with the
 * selected group. Explicit opt-in permits one world resource-only change, not mixed batches.
 * Never apply unrelated witness differences or request resources here.
 */
[[nodiscard]] ComponentPlan PlanComponentBatch(const ResolvedAppearanceReconciliation& resolved,
                                               bool previewPeerEvidence = false);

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

enum class ComponentProperty : std::uint8_t { MeshAppearance, ChunkMask, Enabled, MeshResource };

struct VerifiedComponentChange {
    std::size_t occurrence;
    ComponentProperty property;
};

struct ComponentWriteResult {
    ComponentWriteStatus status;
    std::size_t attempted = 0;
    std::size_t refreshed = 0;
    std::optional<LiveAssemblyFailure> assemblyFailure;
    std::vector<VerifiedComponentChange> verifiedSteps{};
};

/** [VerifiedEngineContext] Reacquire exact attached owner/weapon and validate the
 * entire baseline and every affected occurrence/method before changing any field. Use
 * runtime-checked LoadAppearance(Bool)->Bool, RefreshAppearance()->Bool or Toggle(Bool)->Void.
 * Apply appearance, then mask, then enabled changes; restore in reverse. Verify copied
 * descriptors after each write. No record/layout edits. A single explicitly planned world
 * resource change instead submits ChangeResource(wait=false), returns Pending, and requires a
 * lifetime witness. Caller retains batch before invoking and must retain it after attempted
 * writes. Do not submit restoration of a pending resource change before applied verification.
 * This is not atomic. An optional lifetime witness binds before mutation; a previously bound
 * witness must match the reacquired item.
 */
[[nodiscard]] ComponentWriteResult ApplyComponentBatch(const ComponentBatch& batch,
                                                       const LifecycleToken& token,
                                                       AssemblyLifetime* lifetime = nullptr);

/** [VerifiedEngineContext] Restore only the same exact attached assembly, accepting
 * original or requested values for each selected property, with all other captured fields equal.
 * Does not act on a replacement, detached component or unexpected third value. Resource-only
 * batches reuse retained resource handles and return Pending after submission; a failed restore
 * is explicit and must not be interpreted as successful cleanup. A supplied weak witness must match
 * the reacquired object. Repeated invocation on an already restored assembly is safe.
 */
[[nodiscard]] ComponentWriteResult
RestoreComponentBatch(const ComponentBatch& batch, const LifecycleToken& token,
                      const AssemblyLifetime* lifetime = nullptr);

/** [VerifiedEngineContext] Read-only verification after renderer time has elapsed.
 * Compare exact identity, order, provenance, all copied fields and requested component values
 * (or original values if restored). Resource verification also checks effective mesh/appearance
 * handles and advances the retained resource phase. No renderer-readiness or job-fence guarantee.
 */
[[nodiscard]] ComponentWriteResult VerifyComponentBatch(const ComponentBatch& batch, bool restored,
                                                        const LifecycleToken& token,
                                                        const AssemblyLifetime* lifetime = nullptr);

} // namespace IronFixer
