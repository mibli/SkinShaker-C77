#pragma once

#include <ironfixer/LiveAssemblyDiscovery.hpp>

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
 * must attempt guarded restoration even on failure after an attempted write. This is not atomic.
 */
[[nodiscard]] MaterialWriteResult ApplyMaterialBatch(const MaterialBatch& batch,
                                                     const LifecycleToken& token);

/** [VerifiedEngineContext] Restore only the same exact attached assembly, accepting
 * original or requested values for each selected material, with all other captured fields equal.
 * Does not act on a replacement, a detached component, or an unexpected third value. No engine
 * handles retained between calls; a failed restore is explicit and must not be interpreted as
 * successful cleanup. Repeated invocation on an already restored assembly is safe.
 */
[[nodiscard]] MaterialWriteResult RestoreMaterialBatch(const MaterialBatch& batch,
                                                       const LifecycleToken& token);

/** [VerifiedEngineContext] Read-only verification after renderer time has elapsed.
 * Compare exact identity, order, provenance, all copied fields and requested material values
 * (or original values if restored). No renderer-readiness guarantee.
 */
[[nodiscard]] MaterialWriteResult VerifyMaterialBatch(const MaterialBatch& batch, bool restored,
                                                      const LifecycleToken& token);

} // namespace IronFixer
