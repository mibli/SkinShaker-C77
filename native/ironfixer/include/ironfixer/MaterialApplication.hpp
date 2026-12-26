#pragma once

#include <ironfixer/LiveAssemblyDiscovery.hpp>

#include <memory>

namespace IronFixer {

/** Explicit material-only change to one occurrence of an immutable observation.
 * The caller supplies the donor-derived desired value; never propagates by mesh key alone.
 */
struct MaterialChange {
    std::size_t occurrence;
    RED4ext::CName desired;
};

/** Value-only native material recipe and restoration baseline. Every repeated
 * type/name/mesh occurrence affected by a change must be explicitly included with agreement.
 */
struct MaterialBatch {
    LiveAssemblySnapshot baseline;
    std::vector<MaterialChange> changes;
};

enum class AssemblyLifetimeStatus : std::uint8_t { Untracked, Alive, Expired };

namespace Detail {
struct AssemblyLifetimeAccess;
}

/** Native-only weak witness of the exact item object captured before material mutation.
 * Does not keep the entity alive. Never send it to the worker or use it as a slot lookup.
 * Move-only; release on the verified engine context, before that context closes.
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
     * Abandon only the weak backing, without engine calls. Returns whether backing was retained.
     */
    bool Abandon() noexcept;

  private:
    friend struct Detail::AssemblyLifetimeAccess;
    struct Backing;
    std::unique_ptr<Backing> backing;
};

struct ResolvedAppearanceReconciliation;

enum class MaterialPlanStatus : std::uint8_t { NoChanges, UnsupportedComparison, InvalidBatch };
using MaterialPlan = std::variant<MaterialBatch, MaterialPlanStatus>;

/** [WorkerThread] Build a value-only batch for one explicitly compared group. Require complete
 * unambiguous pairing and only equal/material-only differences; reject missing, structural or
 * unsupported repeated occurrences. An optional second preview-only comparison is peer
 * evidence: match each repeated occurrence independently and require agreement with the
 * selected group. Never apply unrelated witness differences or request resources here.
 */
[[nodiscard]] MaterialPlan PlanMaterialBatch(const ResolvedAppearanceReconciliation& resolved,
                                             bool previewPeerEvidence = false);

enum class MaterialWriteStatus : std::uint8_t {
    Verified,
    InvalidBatch,
    Cancelled,
    AssemblyUnavailable,
    ObservationChanged,
    RefreshUnavailable,
    RefreshFailed,
    VerificationFailed,
    UnexpectedException
};

struct MaterialWriteResult {
    MaterialWriteStatus status;
    std::size_t attempted = 0;
    std::size_t refreshed = 0;
    std::optional<LiveAssemblyFailure> assemblyFailure;
};

/** [VerifiedEngineContext] Reacquire exact attached owner/weapon and validate the
 * entire baseline and every affected occurrence/method before changing any field. Refresh via
 * the runtime-checked Codeware LoadAppearance(Bool)->Bool interface. Verify copied descriptors
 * after each write. No record/resource/layout edits. Caller retains batch before invoking and
 * must attempt guarded restoration even on failure after an attempted write. This is not atomic. An
 * optional lifetime witness binds before mutation; a previously bound witness must match the
 * reacquired item.
 */
[[nodiscard]] MaterialWriteResult ApplyMaterialBatch(const MaterialBatch& batch,
                                                     const LifecycleToken& token,
                                                     AssemblyLifetime* lifetime = nullptr);

/** [VerifiedEngineContext] Restore only the same exact attached assembly, accepting
 * original or requested values for each selected material, with all other captured fields equal.
 * Does not act on a replacement, a detached component, or an unexpected third value. No strong
 * engine handles retained between calls; a failed restore is explicit and must not be interpreted
 * as successful cleanup. A supplied weak witness must match the reacquired object. Repeated
 * invocation on an already restored assembly is safe.
 */
[[nodiscard]] MaterialWriteResult RestoreMaterialBatch(const MaterialBatch& batch,
                                                       const LifecycleToken& token,
                                                       const AssemblyLifetime* lifetime = nullptr);

/** [VerifiedEngineContext] Read-only verification after renderer time has elapsed.
 * Compare exact identity, order, provenance, all copied fields and requested material values
 * (or original values if restored). No renderer-readiness guarantee.
 */
[[nodiscard]] MaterialWriteResult VerifyMaterialBatch(const MaterialBatch& batch, bool restored,
                                                      const LifecycleToken& token,
                                                      const AssemblyLifetime* lifetime = nullptr);

} // namespace IronFixer
