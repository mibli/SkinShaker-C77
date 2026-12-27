# Responsibilities and thread distribution

> **TODO: Align after implementation.** Proposed architecture, not an engine or public API contract.

## Responsibilities

| SkinShaker — consumer | IronFixer — library |
| --- | --- |
| Player preferences, persistent cosmetic intent, UI and icon presentation | Authoritative appearance discovery, resource and descriptor resolution |
| Appearance selection and weapon/attachment coupling policies | Assembly observation, reconciliation, application, reconstruction and restoration |
| Request priorities and consumer generation/relevance | Operation lifecycle tokens, cancellation, pending native jobs and safe retirement |
| Plugin and worker lifetime | Actual assembly state, original appearance restoration data and authored descriptor knowledge |

SkinShaker decides what appearance is desired; IronFixer determines how to achieve it. IronFixer must not depend on SkinShaker or its UI, preference or selection policies.

## Execution contexts

| Context | Responsibilities |
| --- | --- |
| Verified engine context | Read live records/entities, capture value snapshots, submit native operations where verified, revalidate and apply changes, retire engine-owned objects with the required affinity. |
| Dedicated domain worker | Advance operations, resolve and compare value data, plan reconciliation, coordinate cancellation and retirement. Sleep on an interruptible condition when idle; wake for requests, completions or retirement work. |
| Engine job system | Execute native resource I/O, deferred copies and package jobs. Completion notifications wake the operation without blocking the engine. |
| Asynchronous logging sink | Write diagnostics independently of operation and engine execution. |

Start with one domain worker hosted by the SkinShaker plugin; IronFixer owns its operation logic and lifecycle state. Cross-context messages carry value data, requests or completion signals, not borrowed engine objects.

## Execution host

`SkinShaker::ExecutionHost` owns the dedicated `std::jthread`, worker execution queue, and plugin-wide stop source. The plugin starts it on the first verified Running update after component validation succeeds and joins it before destroying diagnostics. The serialized lifecycle owner submits typed operations through `Submit(pipeline, recipe, payload, completion)`; individual consumers retain their own operation handles and receive typed outcomes on the worker. Consumer relevance and delivery to other contexts remain consumer policy.

Before draining notifications, `IronFixer::CheckComponentCalls()` checks `LoadAppearance`, `RefreshAppearance` and `Toggle` on both mesh classes. Trailing optional inputs are accepted and logged at debug level. An incompatible signature closes notification ingress, flight admission and native execution for the session. The redscript wrappers stay installed. Live calls repeat the check on the concrete component.

`RequestShutdown()` rejects new recipes and invalidates the parent scope without joining. Accepted value operations continue to deliver terminal outcomes; an admission hold and one count per accepted operation keep the queue open until both admission and all operations are retired. `Join()` drains the worker without requesting premature thread stop. This is safe only while stages and completion callbacks can finish without engine progress; it is not a native-job or DLL-unload fence.

## Native value execution boundary

The host owns an `IronFixer::NativeExecutionBoundary`; IronFixer receives its thread-safe poster, not game-state callbacks. SkinShaker activates it from RED4ext Running entry and pumps at most one queued request per Running update on the matching entry thread (E01/A2/Qc evidence). A different thread cannot execute native work. This count budget is not a native-call time limit. There is no menu/player predicate in the gate; each operation checks its own prerequisites.

`MakeNativeRequest(poster, work)` adapts a copyable, value-only callable `work(token)` to `StageContext::Await<NativeResult<Value>>`. Validate the operation token immediately before execution; context rejection and C++ exceptions are typed outcomes. Native reads, copies to owned values and SDK object destruction occur within the authorized callback. Completion queues a worker continuation, not a blocking wait.

Running exit closes admission and rejects queued requests without native access. Unload requests host cancellation, closes the native boundary, then joins the value worker. Activation, pumping and closing require serialized context-owner callbacks; the boundary cannot interrupt an executing native call or prove safety of simultaneous callbacks/hot-unload. Native jobs use the separate flight ownership boundary below.

Runtime smoke (2026-12-25, fresh main menu): Running entry and update on thread 316; the read returned `Preset_Grad_Default` on thread 316 and completed on worker 388, 61 ms after activation (not a native-call duration). Running exit and normal shutdown logged. This verifies the single read-only value round trip and idle shutdown, not native flights or re-entry. No extraction or streaming was requested.

## Native flight ownership and retirement

`NativeFlightRegistry` is a context-owned, type-erased collection of non-movable backing. Its weak `RequestFactory` can be copied into worker stages without retaining any SDK object. `MakeFlightRequest<Backing>(poster, submit, poll, capture)` uses the ordinary `Await<NativeResult<Value>>` contract.

| Phase | Contract |
| --- | --- |
| Admission | Construct and register backing on the verified context **before** calling the nonthrowing submit function. Submission records what actually began; construction must not dispatch jobs. |
| Pending | Poll with a round-robin count budget on the bound context, even for cancelled operations. Permit no new dependent submission when admission closes or the token is invalid; revalidate before a native call. |
| Completion | The concrete poll function reports readiness only after verified completion of **every** outstanding dependency. A failed or ambiguous submission is not proof that no job was started; no timeout or token release is a completion fence. |
| Retirement | Capture owned values only if still relevant, then destroy backing on the verified context in dependency-safe order. Remove the flight before publishing the value or failure to the worker. |

`CloseAdmission()` stops new flights and dependent submissions but leaves existing backing alive. `IsDrained()` describes backing ownership only; the engine's completion callbacks need their own unload fence. The generic registry requires explicit drainage before destruction (violating that invariant fails fast rather than silently destroying live backing). It is not a DLL-unload or process-exit strategy.

The concrete provider backing must retain .app token/handle, private copy/layout and package loader/results in the H/I/Qc release order: package/results → copy/layout → provider. Multiple dependent native operations may be managed by one backing object; the worker never owns that object. The SDK-specific `ResourceFlight` adapter now owns one `ResourceToken<>`, submits with default SDK flags, polls `IsFinished()`/loaded/failed, and validates path/class before a borrowed resource is read. It does not use SDK completion callbacks or submit dependent jobs. The completed [Temporary] RF probe admitted one flight at a time on Running: discover Grad alias and catalogue path, cancel the first app request after a token is returned but before polling, independently load and read the app, then request one depot-confirmed absent control. A hot token may be terminal at submission; cancellation is not a test of interruption of engine I/O. Unit tests use controlled value leases and fences. [RF0–3](ai/weapon-appearance-evidence.md#native-rf) confirmed the SDK adapter on Running: worker cancellation at submission, token still pending at the next update, terminal retirement on a later update, independent successful request, typed missing-resource failure, and drained ordinary exit.

Running exit cancels the probe and closes admission. Until a real exit-drain protocol is established, an unexpected early unload with pending probe backing intentionally retains that one registry until process exit (no SDK callbacks registered); never block or destroy it on an unverified thread. This is diagnostic containment, not production shutdown or hot-unload support. The RF4–6 diagnostic extension also verified copy/package dependency fences and cancelling before progression or capture. Its callbacks own only atomic signals, and the diagnostic DLL is pinned before dispatch. Neither registry drainage nor a signaled dependency establishes DLL hot-unload safety. The reusable `AppearancePackage` adapter now encapsulates the dependent backing and passive descriptor capture in IronFixer; SkinShaker polls the registry independently of its temporary adapter smoke test. The adapter takes an exact provider/definition key and has no menu, item selection, cache or consumer lifecycle policy. [AP](ai/weapon-appearance-evidence.md#native-ap) confirmed the reusable extraction/value delivery path and drained ordinary exit; pending-flight shutdown remains open.

Record and catalogue discovery use the same verified context: item selectors and optional configured slot/candidate values are copied via ordinary native requests; one catalogue snapshot uses a registered resource flight. Alias matching happens on the worker over owned rows. A bounded slot/candidate traversal remains one native callback, so keep it opt-in and measure before broader use. No engine handles escape or persistent catalogue cache is introduced by these adapters. [DF](ai/weapon-appearance-evidence.md#native-df) confirmed the record/slot and four-table flight path, worker joins and dependent AP extraction on Running; ordinary exit was drained. [AD](ai/weapon-appearance-evidence.md#native-ad) confirmed the same resource-only flight boundary for passive definition headers and worker exact-name checks.

The temporary AR smoke test submits sequential invocations on the lifecycle owner using a worker-published value handoff; no worker-side host submission. [AR](ai/weapon-appearance-evidence.md#native-ar) confirmed the sequential handoff and conditional paths. Its separate WM_CLOSE diagnostic reached drained Running exit but the process did not finish (user had to stop it). Automatic close removed; complete unload/worker join and pending-flight shutdown remain open.

LA uses ordinary `MakeNativeRequest`: obtain and release system/owner/weapon handles inside one checked Running callback, copy bounded ordered component values and revalidate the owner-scoped slot. The worker observes values only. The temporary probe alternates explicit owners with throttled native reads, compares two successive sampled signatures and bounds logging; it has no SDK jobs or automated quit. [LA](ai/weapon-appearance-evidence.md#native-la) confirmed both context paths and ordinary drained exit with all four snapshots copied to the worker; pending-flight shutdown remains open.

IC uses the ordinary native value boundary and shares LA's checked owner lookup. Transaction item-data handles and RTTI-owned opaque part arrays are created/read/released in one bounded callback, with cancellation checked between entries. Workers receive only exact owner/item/slot values or a typed failure; the GetItemParts call itself is not interruptible. The temporary IC probe uses LA to select specimens then reads IC independently, including an item no longer observed in the right slot. [IC](ai/weapon-appearance-evidence.md#native-ic) confirmed world/preview/previous/replacement reads and typed negative controls, with normal drained exit.

LR composes LA and IC value requests and optionally sequential record/table requests on the existing worker. Each record read resumes the same stage and yields before the next native dispatch. Workers group and join only copied values; the only resource flights are the two scoped appearance CSVs when needed (no package jobs). Rechecking exact IC membership and LA identity bounds stale observations without asserting atomicity/readiness. [LR](ai/weapon-appearance-evidence.md#native-lr) confirmed both detail levels, early invalid/stale recipe rejection, distinct record reads, scoped miss and shared-provider cases on two world/preview pairs; both ordinary exits drained.

RC adds a synchronous pure-value worker comparison over LR observations and explicitly supplied target descriptor sets. No engine poster, resource registry, lifecycle predicate or side effect belongs to that function. Missing descriptor keys can become separate resolution requests in a later stage; result indices refer only to its immutable inputs, and a subsequent native application must revalidate rather than trusting old indices. [RC](ai/weapon-appearance-evidence.md#native-rc) confirmed zero reconciliation posts on both contexts and normal drained exit. The pure comparison rules are shared with host unit tests; the SDK-facing wrapper retains contextual identity.

## Scoped notification ingress

SkinShaker's REDscript notification service registers Codeware session callbacks and owner-scoped right-weapon-slot listeners (player and inventory puppet), plus a player inventory removal listener and a successful player-scoped `ItemModificationSystem.InstallItemPart` post-hook. Attach/Ready and inventory open/late equip events trigger one verified-context binding attempt, with a single initial right-slot sample when a listener is newly bound. No global entity observer, menu blackboard, inventory enumeration, or periodic assembly reads. Closing the inventory changes demand, not the retained preview lifetime.

`EngineNotificationBridge` queues only exact identity values and drains on Running before queued native requests. `LifecycleCoordinator` owns the session and separate target relevance tokens; epoch and listener binding identity reject late events even when item/entity IDs are reused. The initial slot sample is logical only; visual equip is a scheduling hint, not an assembly/renderer fence. Exact part notifications identify changed item composition even for an unmounted item; matching live target relevance is conservatively invalidated, not equated across contexts. The install hook captures the current registration before calling the original and emits only on success. A short mutex protects bounded value copies; the drain never holds it across native calls or logging. Overflow or invalid protocol closes the coordinator until restart; normal contention is not loss.

The lifecycle checkpoint alone did not submit pipelines or apply appearances; the resolution slice below links relevance to operation handles and validates returned identities. Native RTTI ingress is pinned for process lifetime pending a proven unload fence. [EN](ai/weapon-appearance-evidence.md#native-en) supports the observed callback choices; the scoped [EN follow-up](ai/weapon-appearance-evidence.md#native-en-scoped) confirmed attachment/removal correlation, listener rebinding on reload and normal shutdown without ingress loss. The production relay drops the unobserved PartAdded listener and SwapItemPart probe; it does not claim coverage of every possible engine or other-mod installation path.

## Event-triggered resolution

`ResolutionCoordinator` is the SkinShaker consumer of the existing LR/AR pipelines. After accepted notifications drain, it reconciles demand against the latest coordinator targets. Pending batches delay new submissions; unchanged state schedules nothing. A separate inventory demand stop source cancels preview work on close without ending the retained puppet selection.

- World and visible inventory preview: one LR ObservedOnly request per relevant visual selection, or one provisional read of a newly seeded existing selection. A subsequent visual notification supersedes the seed. Compare returned context, owner and every ItemID field with the requested logical selection before publishing.
- Open inventory: one authored record-to-catalogue AR request in WeaponAppearances scope per relevant preview selection. It can start before visual equip; no live snapshot dependency and no exact package extraction.
- Keep only current-request owned results. Stop callbacks cancel accepted operations when target or demand tokens expire; superseded outcomes are discarded rather than published to a newer request. Completion runs on the worker, does not capture coordinator pointers, and reports typed failures without dumping payloads. No polling, retry loop, cache/prefetch policy, application or UI delivery yet. Existing resource flight retirement remains independent of request relevance.

[Event-driven resolution stress run](ai/weapon-appearance-evidence.md#native-event-resolution) confirmed 94 terminal outcomes in two gameplay sessions, preview demand gating, attachment-triggered re-reads and normal drained exit. Seven identity mismatches were safely discarded; visual hints and mesh counts remain insufficient readiness evidence. In-flight cancellation in this integrated path remains unobserved.

## Associated live resolution and reconciliation

The next consumer slice selects LR LogicalAssociations for the same event-driven world/preview demand. The recipe accepts either an exact owner/item or a complete observed assembly identity; check the initial LA observation against that expectation before releasing any IC/record/table work. LR still rechecks the exact installed-part multiset and assembly identity before joining, and preserves missing/shared provider associations as evidence. This route intentionally costs more native posts than ObservedOnly; measure cancellation and latency before caching or narrowing demand.

On worker completion, the coordinator publishes one immutable `ResolvedTargetAppearance` (joined live/installed evidence and RC result) under the original relevance scope. With no cosmetic intent selected, pass an empty target list to RC, preserving every observed occurrence. A future selection supplies explicit desired targets; no synthetic donor, package load, renderer-readiness claim or material application in this iteration. No additional native posts for RC; preview AR stays independent.

[Associated resolution stress run](ai/weapon-appearance-evidence.md#native-associated-resolution) confirmed 112 terminal outcomes, 29 superseded deliveries, 38 preserve-only baselines, and drained ordinary exit. Four strict identity mismatches localized to notified vs mounted structure. Part-edit notifications can occur without preview slot rebuild events; no forced refresh or polling is planned.

## Explicit selection and identity lookup

A notified ItemID is an owner-scoped query when explicitly requested. Exact equality with the first mounted LA is the fast path. On mismatch within the same owner/context/record, resolve the query via checked transaction GetItemData/GetID; accept only if the returned full identity exactly equals the mounted item. Preserve query provenance and recheck the full assembly; no structure/flags normalization. A failed lookup or disagreement remains a discard.

An explicit selected provider group and desired definition are bound to an immutable current observation/request ID. RC first compares the selected keys and identifies missing descriptors; a sequential pipeline obtains only those exact packages, then recomputes comparison. Results own the observation and target descriptor inputs; all work is read-only and selection relevance is subordinate to the live request. No inferred mapping from root definition to attachments or forced preview invalidation. The temporary RTTI console commands inspect the current snapshot and select one explicit group, enqueueing values only; remove the diagnostic bridge when a real consumer is connected.

[Identity/selection run](ai/weapon-appearance-evidence.md#native-explicit-selection) confirmed the authoritative Liberty lookup, all 23 live and 14 catalogue outcomes, and CET command ingress. All 17 selection calls rejected stale/invalid input; no positive explicit comparison yet. Replace manual observation IDs with equipment-slot queries for the next consumer iteration.

## Equipped weapon query

The explicit consumer query maps equipment slots 1–3 to the engine Weapon area indices 0–2. Checked ScriptableSystemsContainer.Get(EquipmentSystem), GetPlayerData and GetItemInEquipSlot calls supply the owner-scoped transaction query, followed by canonical GetID. This does not require a drawn or preview weapon. The one-shot IronFixer pipeline reads exact IC, distinct item records, the two scoped appearance tables and one metadata catalogue per uniquely joined provider. It rechecks exact composition and slot identity before delivery. Empty slots are successful; missing aliases/catalogues remain explicit. No scans beyond the requested slot's authored relationships, stored resource tokens or automatic polling.

The temporary CET mailbox returns a string snapshot directly, with latest-command-wins cancellation under session relevance. It resolves CName text on the verified context. Selection by equipment slot and exact installed logical part slot freshly resolves canonical equipment identity, requires the current world LR observation and a unique associated provider group, then reuses explicit RC. No preview selection, implicit group propagation, persistent cosmetic intent or application yet. Stale/ambiguous/unmounted targets are rejected without retries. The diagnostic string is not the final scriptable API or a live subscription.

The first equipment-query test reached CET ingress and direct string delivery, but all six slot queries and both selection attempts failed at stage 0: InstalledCompositionError::SignatureMismatch, GetData. Three world LR, two preview LR and two preview AR requests still resolved; normal exit drained. The follow-up ran five explicit route comparisons (drawn, holstered, inventory): GetData was not reflected; the registered container and GetPlayerData returned the expected player-data handle in all five. SDK short-name lookup selected GetItemInEquipSlot;Int32Int32, rejected by the signature guard; the expected GetItemInEquipSlot;gamedataEquipmentAreaInt32 was present but not invoked. Selection failed at the same slot getter. Both runs drained on ordinary shutdown. Drop GetData and select the public enum overload by exact full name; retain signature validation. [Correct-overload run](ai/weapon-appearance-evidence.md#native-equipped-query) verified four complete equipment queries without a mount requirement, exact canonical identity, one positive material-only explicit comparison, and appropriate rejection of unobserved and integrated part targets. Remove the route probe; keep the CET query/selection mailbox until a real consumer is connected. No changes to notification policy.

## Explicit material application

The CET selection remains read-only. An explicit apply command uses the same slot/part/definition recipe and reconciliation pipeline; IronFixer plans a value-only batch for one fully paired, unambiguous group with equal or meshAppearance-only differences. No automatic peer propagation, geometry changes or preview writes. Worker posts the plan to the verified context; recheck the requested equipment identity and all live baseline fields before applying. One outstanding batch per session; retain its original snapshot before any attempted write. Pass the actual gameplay session token through selection to the retained batch; never substitute observation demand or command relevance. Guarded rollback on failed/cancelled partial apply uses that session token. Holstering invalidates the observation but does not discard the batch. Explicit restore verifies the held values and restores only the same exact attached assembly. Unverified restore retains the batch for retry in the same session; session/context loss logs unverified restoration, discards owned values and never writes to a replacement. No timed polling, persistence, or automatic reapplication. The [explicit material runs](ai/weapon-appearance-evidence.md#native-explicit-material) verified authored application, restoration both before and after holstering, structural-change rejection, and no writes to a replacement entity. Outstanding-batch blocking is a deliberate experimental restriction, not a final consumer policy.

## Event-driven appearance intent

One session-only CET choice identifies the exact player item, installed part, provider and desired definition. Live observation delivery via the native queue triggers reconciliation independently for world and open preview; no engine polling or resource cache. Preview correspondence is deliberately narrow: observed world/preview flags 0/1, other root fields equal, canonical player equipment slot still matches, and exact installed child matches. No global ItemID normalization. A repeated preview mesh requires a unique independently reconciled authored root peer with the same requested material; other root differences are untouched. Retain at most 12 value-only restoration baselines for actual mutated assemblies, never silently evict detached batches. Clear cancels intent and restores only matching live assemblies; deferred baselines are retried on exact observation or explicitly discarded as unverified at session end. A new assembly is free to resolve its own batch. No persistence, geometry changes, forced preview rebuild or multiple simultaneous choices in this iteration. The [automatic intent run](ai/weapon-appearance-evidence.md#native-event-intent) verified seven applications, six zero-write held verifications, and world plus returning-preview restoration. Replaced preview baselines accumulated. Each automatic native batch now captures a non-owning SDK weak item handle before its first write. Native verification, reapplication and restoration require that exact object as well as the existing snapshot checks. Accepted events and native deliveries retire expired weak witnesses; detached but promotable objects remain tracked. The bound remains a safety limit. No frame polling or strong residency; session end still discards unrestored live baselines. If the verified context closes unexpectedly, retain only unreleased weak backing until process exit rather than invoking SDK destruction off-context. [Lifetime stress run](ai/weapon-appearance-evidence.md#native-assembly-lifetime): 33 applied, 30 retired by expiry, 3 restored, peak 2, zero at shutdown; stale world comparison after restoration until fresh observation remains a known limitation.

## Component-level reconciliation

`ComponentApplication` generalizes the material adapter to a value-only `ComponentBatch`: distinct typed properties (CName mesh appearance, Uint64 chunk mask, Bool enabled) per uniquely paired mesh occurrence, with independently matched preview peers. Preserve exact owner/item weak witness and full baseline checks, preflight all methods, re-read after each action and restore only known original/requested values. Chunk mask uses the SDK field plus [Codeware RefreshAppearance()](https://github.com/psiberx/cp2077-codeware/blob/main/scripts/Entity/IComponent.reds); enabled uses [IComponent.Toggle(Bool)](https://edgemodders.github.io/REDnode/game/t/entIComponent.html), not an enabled-field write. Initial admission requires enabled meshes; restoring Toggle(true) is permitted for our own verified baseline. Combined changes execute appearance→mask→enabled, with independently verified reverse restoration and peer agreement per property. Initially disabled component activation and binding/resource/layout changes remain unsupported. Temporary explicit visibility probe derives one named component's desired mask=0 or enabled=false from immutable observed descriptors; root peers are evidence only. No injected components, new callbacks or engine polling. [Visibility run](ai/weapon-appearance-evidence.md#native-component-visibility) verified both paths (10 changes, 6 restoring writes, 2 expired preview batches, no outstanding entries). [Combined run](ai/weapon-appearance-evidence.md#native-combined-properties) verified 21 application/15 restoration writes, including recreated preview and held world verification; all five exact-assembly batches accounted for. Existing stale-observation limitation remains.

## Proposed operation flow

```mermaid
sequenceDiagram
    participant S as SkinShaker
    participant W as Domain worker / IronFixer
    participant E as Verified engine context
    S->>W: Request appearance operation
    W->>E: Request assembly snapshot
    E-->>W: Value snapshot
    W->>W: Resolve appearance and plan reconciliation
    Note over W,E: Additional native reads/jobs as needed
    W->>E: Request application
    E->>E: Revalidate assembly and operation, then apply
    E-->>W: Typed outcome
    W-->>S: Completion result
    S->>S: Check consumer relevance before publishing
```

A superseded consumer generation invalidates its operation token. Stop advancing invalid operations, but retain in-flight backing until dependent native work completes. The worker may coordinate retirement during idle time; actual engine-object release must respect verified thread affinity.

## Constraints and open questions

- Never block an engine thread waiting for worker progress or hold internal locks across engine calls or consumer callbacks.
- Native asynchronous submission may itself block (suspected Qb boundary); worker-thread submission and destruction safety must be verified per API, not assumed from an asynchronous name.
- Shutdown must invalidate requests, drain native work and prevent callbacks after unload without joining a worker that still depends on engine progress. Exact shutdown protocol remains open.
- Proposed [pipeline interfaces](pipeline.md) are documented separately; cache policies and resolution strategies are intentionally deferred.

Evidence: [entity assembly lifecycle](refs/entity-assembly-lifecycle.md), [appearance provider relations](refs/appearance-provider-relations.md).
