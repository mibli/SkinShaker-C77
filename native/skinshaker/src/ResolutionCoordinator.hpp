#pragma once

#include "AppearanceQueryReply.hpp"
#include "ExecutionHost.hpp"
#include "LifecycleCoordinator.hpp"

#include <ironfixer/AppearanceReconciliation.hpp>
#include <ironfixer/AppearanceResolution.hpp>
#include <ironfixer/ComponentApplication.hpp>
#include <ironfixer/CompositionInspection.hpp>
#include <ironfixer/EquippedWeaponDiscovery.hpp>
#include <ironfixer/LiveAppearanceResolution.hpp>
#include <ironfixer/MeshResourceTrial.hpp>
#include <ironfixer/WorldCosmetic.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace spdlog {
class logger;
}

namespace SkinShaker {

/** One immutable publication: logical/live evidence and its no-selection reconciliation.
 * The baseline preserves all occurrences; it makes no compatibility or readiness claim.
 */
struct ResolvedTargetAppearance {
    IronFixer::ResolvedLiveAppearance observed;
    IronFixer::AppearanceReconciliation baseline;
};

/** Consumer-owned resolution work and explicit world material application.
 * No timer, native observer, resource residency cache or disk-persisted appearance intent.
 */
class ResolutionCoordinator {
  public:
    /** [PluginLoad] Compose reusable pipelines from the existing execution boundaries. */
    ResolutionCoordinator(const IronFixer::NativeFlightRegistry::RequestFactory& factory,
                          const IronFixer::PostNativeTask& native,
                          std::shared_ptr<spdlog::logger> logger);

    /** [VerifiedEngineContext] Reconcile request demand after an accepted notification batch.
     * Live reads require a visual hint or an initial seed; authored candidates need only
     * an open preview and a logical selection. No automatic retry of unavailable reads.
     */
    void Synchronize(const LifecycleCoordinator& lifecycle, ExecutionHost& host);

    /** [VerifiedEngineContext] Advance the inventory UI and a single fitted finish request.
     * The changed flag requests a tab update after the current notification batch. */
    void UpdatePalette(const LifecycleCoordinator& lifecycle, bool changed);

    /** [SerializedContextOwner] Cancel work and discard current results; no wait for retirement.
     * nativeAccess must only be true on the verified engine context. */
    void Close(bool nativeAccess) noexcept;

    /** [VerifiedEngineContext] Current owned live/installed evidence and preserve-only baseline,
     * if delivered and relevant. A later explicit cosmetic selection supplies desired targets.
     */
    [[nodiscard]] std::shared_ptr<const ResolvedTargetAppearance>
    Live(TargetContext context) const noexcept;

    /** [VerifiedEngineContext] Authored candidates for the current preview demand if delivered. */
    [[nodiscard]] std::shared_ptr<const IronFixer::ResolvedAppearanceCatalogue>
    Catalogue() const noexcept;

    /** [VerifiedEngineContext] Request one equipment slot's logical composition and authored
     * candidates. The one-based consumer slot is translated to the native index. No mount needed.
     */
    void QueryEquipped(std::int32_t slot, const LifecycleCoordinator& lifecycle,
                       ExecutionHost& host, const std::shared_ptr<AppearanceQueryReply>& reply);

    /** [VerifiedEngineContext] Explicit world selection by equipment and logical part slot.
     * Resolve the equipment identity again, require a current matching live observation and
     * a unique associated provider group. Invalid partSlot denotes the root. Application is
     * opt-in; only one explicit world batch may be outstanding. Automatic mode stores one
     * session-scoped installed-part choice and reconciles each relevant live delivery.
     * [Temporary] resourcePlan enables authored resource comparison and value-only planning,
     * read-only unless the explicit applyCorrespondence experiment is requested. CDA admits
     * valid resource or descriptor projections on the current world assembly; a complete
     * no-op never creates a mutation batch.
     */
    void SelectEquipped(std::int32_t slot, RED4ext::TweakDBID partSlot, RED4ext::CName definition,
                        const LifecycleCoordinator& lifecycle, ExecutionHost& host,
                        const std::shared_ptr<AppearanceQueryReply>& reply, bool apply = false,
                        bool automatic = false, bool visibilityProbe = false,
                        RED4ext::CName probeComponent = {}, RED4ext::CName probeAppearance = {},
                        bool resourcePlan = false, bool applyCorrespondence = false);

    /** [VerifiedEngineContext] Cancel session intent and restore only matching live assemblies.
     * Detached baselines are retained until their exact assembly is observed or session ends. */
    void ClearIntent(ExecutionHost& host, const std::shared_ptr<AppearanceQueryReply>& reply);

    /** [VerifiedEngineContext] Restore the session-owned batch only against its exact assembly,
     * independently of the original selection or observation lifetime. */
    void RestoreMaterials(const LifecycleCoordinator& lifecycle,
                          const std::shared_ptr<AppearanceQueryReply>& reply);

    /** [Temporary, VerifiedEngineContext] Execute one explicit world mesh trial command. */
    struct MeshProbeInput {
        RED4ext::CName action;
        RED4ext::CName component;
    };

    void ProbeMeshResource(MeshProbeInput input, const LifecycleCoordinator& lifecycle,
                           ExecutionHost& host, const std::shared_ptr<AppearanceQueryReply>& reply);

    /** [Temporary, VerifiedEngineContext] Block competing commands while a preview trial
     * is outstanding. Only DMR status and restoration may proceed. */
    [[nodiscard]] bool DuplicateMeshOutstanding() const noexcept
    {
        return duplicateMesh.has_value();
    }

    /** [VerifiedEngineContext] Advance at most one due automatic mesh trial step after
     * lifecycle ingress. Suspended work is reconsidered only on lifecycle or world
     * observation delivery; idle calls do no engine reads. */
    void ProgressMeshTrial(const LifecycleCoordinator& lifecycle);

    /** [VerifiedEngineContext] Current selected read-only comparison and its immutable inputs. */
    [[nodiscard]] std::shared_ptr<const IronFixer::ResolvedAppearanceReconciliation>
    Reconciliation(TargetContext context) const noexcept;

  private:
    // The worker only owns this publication slot, not the coordinator or engine objects.
    template <class Value> struct Publication {
        std::atomic<std::shared_ptr<const Value>> result;
    };

    struct RequestStamp {
        std::uint64_t id;
        std::int32_t epoch;
    };

    template <class Value> struct Request {
        Request(TargetSelection target, std::stop_token demand, RequestStamp stamp)
            : target(std::move(target)), demand(std::move(demand)), stamp(stamp)
        {
        }

        ~Request()
        {
            Cancel();
        }

        // Stable in its optional; cancellation callbacks must never outlive the handle.
        Request(const Request&) = delete;
        Request& operator=(const Request&) = delete;

        void Cancel() noexcept
        {
            relevance.request_stop();

            if (reply) {
                reply->Cancel();
            }

            if (operation) {
                operation->Cancel();
            }
        }

        void Link()
        {
            targetStop.emplace(target.token, [this] { Cancel(); });
            demandStop.emplace(demand, [this] { Cancel(); });

            if (reply) {
                replyStop.emplace(reply->Token(), [this] { Cancel(); });
            }
        }

        [[nodiscard]] bool Matches(const TargetSelection& selection,
                                   const std::stop_token& scope) const noexcept
        {
            return target.token == selection.token && demand == scope &&
                   !relevance.stop_requested();
        }

        [[nodiscard]] std::shared_ptr<const Value> Result() const noexcept
        {
            return relevance.stop_requested() ? nullptr : publication->result.load();
        }

        TargetSelection target;
        std::stop_token demand;
        RequestStamp stamp;
        std::stop_source relevance;
        std::shared_ptr<Publication<Value>> publication = std::make_shared<Publication<Value>>();
        std::optional<IronFixer::OperationHandle> operation;
        std::shared_ptr<AppearanceQueryReply> reply;
        std::optional<std::stop_callback<std::function<void()>>> replyStop;
        std::optional<std::stop_callback<std::function<void()>>> targetStop;
        std::optional<std::stop_callback<std::function<void()>>> demandStop;
    };

    using LiveRequest = Request<ResolvedTargetAppearance>;
    using CatalogueRequest = Request<IronFixer::ResolvedAppearanceCatalogue>;
    using SelectionRequest = Request<IronFixer::ResolvedAppearanceReconciliation>;

    struct EquipmentRequest {
        explicit EquipmentRequest(std::shared_ptr<AppearanceQueryReply> reply)
            : reply(std::move(reply))
        {
        }

        ~EquipmentRequest()
        {
            reply->Cancel();
        }

        EquipmentRequest(const EquipmentRequest&) = delete;
        EquipmentRequest& operator=(const EquipmentRequest&) = delete;

        std::shared_ptr<AppearanceQueryReply> reply;
        std::optional<IronFixer::OperationHandle> operation;
        std::optional<std::stop_callback<std::function<void()>>> sessionStop;
        std::optional<std::stop_callback<std::function<void()>>> replyStop;
    };

    // Verified context only. A posted task retains this value state, not the coordinator.
    // Restoration is independent of cosmetic command relevance once a write was attempted.
    struct MaterialState {
        struct Retained {
            IronFixer::ComponentBatch batch;
            std::stop_token session;
            std::uint64_t request;
        };

        std::optional<Retained> active;

        void Apply(IronFixer::ComponentBatch batch, std::int32_t slot,
                   const std::stop_token& relevance, const std::stop_token& session,
                   spdlog::logger& logger, AppearanceQueryReply& reply, std::uint64_t request);
        void Restore(const std::stop_token& session, spdlog::logger& logger,
                     AppearanceQueryReply& reply);
        void DiscardExpired(spdlog::logger& logger);
    };

    // One session-only user choice; restoration belongs to the exact mutated assembly,
    // not to the choice or observation. Detached baselines are bounded, never evicted silently.
    // [Temporary] Synthetic desired descriptor variants for independently exercising the
    // normal component comparison/application path on the chosen installed mesh group.
    enum class VisibilityProbe : std::uint8_t { None, ChunkMask, Disable, MaskDisable, Combined };

    struct AppearanceIntent {
        IronFixer::OwnedItemIdentity item;
        IronFixer::InstalledPart part;
        IronFixer::AppearanceDefinitionKey desired;
        std::int32_t slot;
        std::uint64_t id;
        std::stop_token session;
        VisibilityProbe visibility = VisibilityProbe::None;
        RED4ext::CName probeComponent;
        RED4ext::CName probeAppearance;
    };

    struct IntentBatch {
        IronFixer::ComponentBatch batch;
        std::uint64_t intent;
        std::stop_token session;
        IronFixer::AssemblyLifetime lifetime;
    };

    void ReconcileIntent(TargetContext context, ExecutionHost& host);
    void ApplyIntentBatch(IronFixer::ComponentBatch batch, std::uint64_t intentId,
                          const std::stop_token& relevance);
    void RetireExpiredIntentBatches();
    void ExpireIntent(bool closing);

    // Resolve the observation ID entirely inside the consumer.
    [[nodiscard]] bool Select(TargetContext context, std::uint64_t observationId,
                              std::size_t groupIndex, RED4ext::CName definition,
                              ExecutionHost& host, const std::stop_token& session,
                              const std::shared_ptr<AppearanceQueryReply>& reply, bool apply,
                              std::int32_t slot, bool resourcePlan, bool applyCorrespondence);

    // [Temporary] DMR is bound to the session, preview demand and selected item.
    struct PreviewMeshTrial {
        std::stop_token session;
        std::stop_token demand;
        std::stop_token target;
        IronFixer::DuplicateMeshTrial trial{};
        bool cleanupAttempted = false;
    };

    std::optional<PreviewMeshTrial> duplicateMesh;
    bool ProbeDuplicateMesh(MeshProbeInput input, const LifecycleCoordinator& lifecycle,
                            const std::shared_ptr<AppearanceQueryReply>& reply);
    void RetireDuplicateMesh(bool closing, bool nativeAccess);

    /** [Temporary, VerifiedEngineContext] Report fresh puppet and player attachment evidence
     * under the caller's stage label. Returns a CET summary without retaining a snapshot. */
    [[nodiscard]] std::string InspectAttachments(RED4ext::CName stage,
                                                 const IronFixer::LifecycleToken& token);

    /** [Temporary, VerifiedEngineContext] Compare a requested definition independently on
     * the preview barrel and weapon providers. Publish the evidence without a write. */
    void InspectPreviewGeometry(RED4ext::CName definition, const LifecycleCoordinator& lifecycle,
                                ExecutionHost& host,
                                const std::shared_ptr<AppearanceQueryReply>& reply);

    // [Temporary, VerifiedEngineContext] Inspect one settled slot without changing trial state.
    void InspectComposition(const LifecycleCoordinator& lifecycle, ExecutionHost& host,
                            const std::shared_ptr<AppearanceQueryReply>& reply);

    void SubmitLive(TargetContext context, LiveRequest& request, ExecutionHost& host);
    void SubmitCatalogue(CatalogueRequest& request, ExecutionHost& host);

    std::shared_ptr<spdlog::logger> logger;
    IronFixer::PostNativeTask native;
    IronFixer::EquippedWeaponAppearancePipeline equipmentPipeline;
    std::optional<EquipmentRequest> equipment;
    IronFixer::LiveAppearanceResolutionPipeline livePipeline;
    IronFixer::AppearanceResolutionPipeline authoredPipeline;
    IronFixer::AppearanceReconciliationPipeline reconciliationPipeline;
    IronFixer::CompositionInspectionPipeline compositionPipeline;
    std::optional<Request<IronFixer::CompositionInspection>> compositionRequest;

    /** [VerifiedEngineContext] Read the current slot identity from the accepted lifecycle notifications. */
    static RED4ext::ItemID MountedItem(const LifecycleCoordinator& lifecycle, TargetContext context);

    // [Temporary] GUI3. Choices wake on slot changes even with the inventory closed.
    bool hasSkinSelections = false;
    std::chrono::steady_clock::time_point paletteUpdate{};
    bool paletteOpen = false;
    bool palettePending = false;
    bool paletteWatch = false;
    // [Temporary] GUI8b. Each owner can finish a reset after the menu changes.
    std::array<bool, 2> paletteActive{};

    // [Temporary] W2b. Session-scoped values only, never share IDs between owners.
    struct WardrobeSample {
        std::stop_token session;
        IronFixer::OwnedItemIdentity identity;
    };

    std::optional<WardrobeSample> wardrobeSample;
    std::uint64_t wardrobeRead = 0;
    // [Temporary] W2l arms once per session, including before the first puppet is ready.
    std::stop_token selectionSession;

    struct CosmeticTrial;

    // [Temporary] [MainThread] Log one owner's slot values and transaction lookups.
    std::string InspectWardrobe(IronFixer::ItemOwnerContext context, const std::stop_token& session,
                                bool remember, bool foreground,
                                const CosmeticTrial* follow = nullptr);

    // [Temporary] W2d. Only manual world requests advance this session-local trial.
    struct CosmeticTrial {
        enum class Stage {
            Donor,
            Target,
            SelfSent,
            SelfChecked,
            DonorSent,
            DonorChecked,
            RestoreSent,
            Following,
            PreviewSelection,
            Closed
        };
        Stage stage = Stage::Donor;
        std::stop_token session;
        std::stop_token target;
        RED4ext::CName donorFinish;
        RED4ext::CName targetFinish;
        IronFixer::WorldCosmetic donor;
        std::optional<IronFixer::WorldCosmetic> baseline;
        std::optional<IronFixer::WorldCosmetic> checked;

        // [Temporary] W2k captures IDs and snapshots only, never puppet handles.
        enum class PreviewStep {
            Baseline,
            Prepared,
            Verified,
            Removed,
            Vacant,
            SelfSent,
            Reused,
            SelfVerified,
            DonorSent,
            Halted
        };
        enum class PreviewAttempt { Self, UncachedSelf, Donor };
        PreviewAttempt attempt = PreviewAttempt::Self;
        bool uncached = false;
        std::stop_token inventory;
        PreviewStep previewStep = PreviewStep::Baseline;
        std::optional<IronFixer::OwnedItemIdentity> previewDonor;
        std::optional<IronFixer::WorldCosmetic> previewBaseline;
        RED4ext::ent::EntityID selfEntity{};
    };

    std::optional<CosmeticTrial> cosmeticTrial;

    // [Temporary] [VerifiedEngineContext] Observe a control or issue one preview slot operation.
    std::string ProbePreviewSlot(RED4ext::CName step, const LifecycleCoordinator& lifecycle,
                                 const std::stop_token& command);

    // [Temporary] [VerifiedEngineContext] Run a W2d or W2k step.
    std::string ProbeWorldCosmetic(MeshProbeInput input, const LifecycleCoordinator& lifecycle,
                                   const std::stop_token& command);

    IronFixer::MeshResourceTrial meshTrial;
    std::optional<IronFixer::OperationHandle> meshOperation;

    // Consumer scheduling and relevance; native recipe/lifetime belong to IronFixer.
    // Diagnostic hold inhibits progression until interruption or an explicit resume request.
    enum class BatchProgressState : std::uint8_t { Running, Held, Suspended };

    struct AutomaticMeshTrial {
        std::stop_token session;
        std::stop_token target;
        std::shared_ptr<AppearanceQueryReply> reply;
        std::chrono::steady_clock::time_point next;
        std::chrono::steady_clock::time_point deadline;
        bool restoring;
        bool finalCheck = false;
        std::size_t advances = 0;
        std::size_t mutations = 0;
        BatchProgressState state = BatchProgressState::Running;
        bool resumeOnLifecycle = false;
        std::optional<std::stop_token> checkedResumeTarget;
        bool authored = false;
        bool rigid = false;
        bool localPosition = false;
    };

    /** [VerifiedEngineContext] Read-only exact assembly admission for an existing continuation.
     * Automatic attempts are event-driven and require a delivered current world observation. */
    void ResumeMeshTrial(const LifecycleCoordinator& lifecycle, bool automatic);

    /** [VerifiedEngineContext] Retire a common-adapter trial only on expired native witness.
     * Cancels obsolete continuation and releases backing; never restores another assembly. */
    std::optional<IronFixer::MeshTrialLifetimeEvidence>
    ReconcileMeshTrialLifetime(const char* source);

    /** [VerifiedEngineContext] Start the existing automatic scheduler after admitted submission. */
    void StartAutomaticMeshTrial(const IronFixer::MeshTrialResult& result,
                                 const std::stop_token& session, const std::stop_token& target,
                                 const std::shared_ptr<AppearanceQueryReply>& reply, bool restoring,
                                 bool held);
    /** [Temporary, VerifiedEngineContext] Recheck world context and competing batches before
     * moving the explicitly admitted authored batch into the shared mesh trial owner. */
    void StartAuthoredBatch(IronFixer::ComponentBatch batch, const std::stop_token& session,
                            const std::stop_token& target, const std::stop_token& relevance,
                            const std::shared_ptr<AppearanceQueryReply>& reply);

    bool worldMutationAllowed = false;

    std::optional<AutomaticMeshTrial> automaticMeshTrial;
    bool meshResumeOpportunity = false;
    std::shared_ptr<MaterialState> material = std::make_shared<MaterialState>();
    std::array<std::optional<LiveRequest>, 2> live;
    std::array<std::optional<SelectionRequest>, 2> selections;
    std::array<std::optional<SelectionRequest>, 2> intentRequests;
    std::optional<AppearanceIntent> intent;
    std::vector<IntentBatch> intentBatches;
    std::optional<CatalogueRequest> catalogue;
    std::uint64_t nextRequestId = 0;
};

} // namespace SkinShaker
