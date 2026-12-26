# Resolution paths and caching

> **TODO: Align after implementation.** Proposed resolution and optimization policy, not an engine or public API contract.

Resolve only what an operation lacks. Reuse valid knowledge and the engine's naturally assembled composition; reconcile only the differences. Prefer authoritative engine relationships over inferred selectors, baked hashes or maintained weapon registries.

## Shortest viable paths

| Required information | Preferred source |
| --- | --- |
| Actual visible appearance | Naturally assembled entity's provider/definition stamps and component descriptors. |
| Installed logical composition | Owner-scoped `gameItemData` for the exact ItemID, independent of entity lookup. |
| Available appearance candidates | Record appearance alias → unique factory match → `.app` definition headers. |
| Exact authored descriptors | Known `AppearanceDefinitionKey` → cached value data or passive extraction of the requested definition. |
| Reconciliation | Current assembly snapshot + desired descriptors; revalidate before applying compatible differences. |

Use the most direct available entry point; these are not mandatory sequential stages. A live stamp may bypass an unresolved alias (P1). Explicit definition selection does not require resolving a native random selector or spawning a donor. The initial `MakeAppearancePackageRequest` adapter takes the exact key and returns owned component occurrences; it conservatively rejects inherited or unsupported layouts instead of guessing. Do not force extraction of unstamped logical parts solely to account for visual composition (Qc).

Distinguish exact resolved definitions, candidate sets and unresolved results. Missing/ambiguous aliases, unavailable resources and transient failures are not proof that an appearance does not exist. Last-observed selections are observations, not cold selection rules. Preserve installed-part identity, provider provenance and component occurrence multiplicity.

### Initial discovery adapters

- `MakeItemAppearanceRequest`: one record's authored entity/appearance aliases, configured appearance name, tags and variant/part flags. Successful None remains distinct from read failure; no slot traversal or variant inference.
- `MakeWeaponSlotConfigurationRequest`: optional bounded ordered base/preset relationship snapshot, including candidate IDs, nullable item links and raw weights. Checks cancellation between entries; not an installed-part query or time-budgeted scan.
- `MakeFactoryCatalogueRequest`: one complete observed factory table as owned rows (scope, row index, CName alias, path string and ResourcePath). Malformed or oversized input fails rather than silently truncating. No persistent index yet.
- `ResolveFactoryAlias`: worker-only lookup across explicitly supplied appearance or entity tables. Retains matching rows including duplicates; only a unique row of the expected path kind resolves. A negative result is scoped, not proof of an absent resource.

These adapters compose with `Await` independently; callers choose only the missing prerequisites. [DF](ai/weapon-appearance-evidence.md#native-df) confirmed the scoped discovery joins, configured relationships and typed failures on the sampled Grad/scope records, plus direct composition with AP.

- `MakeAppearanceCatalogueRequest`: one provider's ordered definition headers (name, parent, visual and inherited tags), plus provider type/preset names. No package extraction or explicit child resource requests.
- `FindAppearanceDefinition`: exact name lookup in an owned catalogue; unique identity yields `AppearanceDefinitionKey`, not a guarantee of extraction support. None, missing and ambiguous names remain distinct. The initial bound is 128 definitions and 128 names per tag list; oversized or malformed resources fail rather than truncating. Enumeration is not variant selection; the caller can bypass it when the exact key is already known.

[AD](ai/weapon-appearance-evidence.md#native-ad) confirmed both Grad/scope catalogues, exact-name distinction and typed invalid-provider/wrong-class outcomes on Running.

### Authored resolution pipeline

`MakeAppearanceResolutionPipeline(factory, poster)` composes the prior adapters. Start with an empty operation payload and one typed recipe:

| Recipe entry | Result | Native requests |
| --- | --- | --- |
| `RecordAppearanceSource` (record ID, explicit appearance table scopes) | Catalogue + record/factory provenance | Record, each requested table, unique provider catalogue |
| `ResourcePath` | Catalogue, no invented record provenance | Provider catalogue |
| `AppearanceDefinitionKey` | Authored package descriptors | One dependent package flight |

Record None aliases fail immediately with the observed record, missing/ambiguous factory joins retain the scoped lookup and preceding values, and adapter failures retain accumulated payload. No automatic variant selection, cache, entity/slot traversal or lifecycle predicate. Successful results do not retain factory table rows beyond the unique match. [AR](ai/weapon-appearance-evidence.md#native-ar) confirmed all three entry points, expected native post counts and typed partial failures for the sampled Grad/None-alias controls.

### Live assembly discovery

`MakeLiveAssemblyRequest(poster, context)` reads the explicit world/player or inventory-puppet right weapon slot through the verified context. Returns owner/weapon IDs, exact ItemID, template/appearance names and ordered checked component occurrences (ordinal, CRUID, observed ownership and shared component descriptor). Zero stamps and non-mesh components remain observations, not missing parts. A retained preview does not imply an open menu; attached does not imply populated. Recheck slot/identity and counts before delivery, not an atomic engine snapshot. Unavailable owners/slots and malformed/oversized data have typed outcomes rather than a partial successful snapshot.

No logical installed-part traversal, provider discovery, package extraction or mutation needed for this read. The passive and live readers share the value descriptor and checked field capture; passive extraction still requires ownerless components. [LA](ai/weapon-appearance-evidence.md#native-la) confirmed both explicit context paths, typed unavailable outcomes, owner-matched occurrences and context-dependent multiplicity. Neither matched record/seed nor repeated mesh/CRUID keys establish cross-context assembly identity or readiness.

### Installed item composition

`MakeInstalledCompositionRequest(poster, OwnedItemIdentity)` accepts explicit owner context, expected owner entity ID and exact ItemID (all fields). Uses the same checked owner lookup as LA, then owner-scoped transaction `GetItemData`, verifies the returned item-data identity and copies the established RTTI-owned `GetItemParts(out)` array using checked InnerItemData getters. Retains ordered occupied slot/child ItemID occurrences, including nonvisual and synthetic preview parts; empty is successful, invalid/oversized lists fail instead of truncating (64 occurrence bound). Rechecks retained owner and item-data identity before delivery, not an atomic membership fence.

No mounted weapon lookup, inventory catalogue scan, configured slot traversal, resource request, selection, cache or mutation. IC describes logical composition, not visual presence or provider ownership. The temporary probe uses LA only to discover exact test identities; re-reads the first world item's composition after a different item is observed in the world slot. Preview pairing is diagnostic only (record, seed, counter, structure), never normalization of contextual ItemID flags. [IC](ai/weapon-appearance-evidence.md#native-ic) confirmed both contexts, exact previous-item composition after replacement, the synthetic Receiver substitution, and invalid-item/wrong-owner rejection.

### Live appearance resolution (LR)

`MakeLiveAppearanceResolutionPipeline(factory, poster)` accepts an owner context, optional expected exact assembly identity, and detail level. ObservedOnly groups all LA component occurrences by native provider/name (including zero/incomplete stamps), one native post. LogicalAssociations additionally reads exact IC, one record per distinct TweakDBID using successive Await continuations, and both scoped appearance tables only if a successful record has a non-None alias. Rechecks the exact IC multiset and LA identity/template before joining the latest assembly snapshot; the reads remain time-separated, not an atomic or readiness fence.

The result retains LA/IC values, root/installed occurrence indices, record read/alias outcomes, and group candidate indices for unique factory path correspondence. Multiple logical candidates, unmatched groups, known providers without a group, and missing/ambiguous aliases remain distinct; no component ownership, variant selection or visual absence inference. A failed native/table read or changed identity/membership returns partial payload. No automatic .app extraction, catalogue of definitions, entity spawn, mutation or persistent cache; complete live stamps independently yield exact AR keys for an explicitly requested authored extraction later.

[LR](ai/weapon-appearance-evidence.md#native-lr) confirmed both paths in two world/preview pairs: preview root and synthetic Receiver share a group, and Liberty ELO retains its exact observed key and occurrences despite a scoped factory miss. Both runs completed with ordinary drained exit.

### Read-only reconciliation (RC)

`ReconcileAppearance(current, targets)` compares owned LR values on the worker. Each explicit target specifies a complete current provider/definition key, a desired key and optional desired descriptor values (authored or observed; caller chooses provenance). Unrequested/blocked groups and incomplete stamps are preserved. Missing descriptor values return exact needed keys without submitting requests; a supplied empty list is distinct. An observed provider does not require a logical alias match.

Initial comparisons are same-provider only. Candidate matching uses type, non-None component name and mesh presence/path within the selected group; pair only when unique on both sides, never by ordinal or CRUID. The result partitions both lists into equal captured values, meshAppearance-only differences (all other captured fields equal, excluding source stamps), other differences, unmatched and ambiguous occurrences. Multiple logical candidates remain LR evidence, not ownership. Missing source, invalid/incomplete keys or observation, conflicting requests, different provider and non-owner-matched groups are blocked, not applied. Result indices address the immutable input snapshots and target lists, not native objects or a later assembly.

No removal/injection, geometry substitution, material operation, readiness check, additional resource request or automatic overlapping-provider coordination is inferred. A material-only difference is comparison evidence, not validated compatibility. Later application must establish compatibility and coordinate affected overlapping occurrences (E35–E36), revalidate the exact assembly and desired operation, and verify postconditions. [RC](ai/weapon-appearance-evidence.md#native-rc) confirmed self-comparison, common world/preview groups, scoped missing descriptors, multiplicity, and copied-value differences on Liberty/ELO, with zero additional native posts. Host tests use the shared SDK-independent comparison implementation and descriptor layout; the SDK-facing wrapper retains the exact assembly identity.

The temporary RD probe compares two user-selected naturally instantiated specimens (Military target, Neon donor), separately in world and preview. Require two matching mesh-bearing descriptor/ownership observations and recheck the associated LR observation; this is sampled stability, not readiness. Select only complete uniquely shared provider groups, with the donor's actual definition and copied descriptors. Other providers remain outside scope. Report real material/other/unmatched/ambiguous differences and repeated mesh candidate keys across distinct providers, including whether uniquely paired donor appearances agree; repeated keys do not prove rendered overlap or authorize propagation. No attachment coupling policy, package extraction or mutation. [RD](ai/weapon-appearance-evidence.md#native-rd) confirmed Neon world/preview material-only correspondence and four independently agreeing repeated preview keys. Panam has a different provider topology (no shared stamped world provider); its lone preview material pair has an unpaired peer. Same root provider is not sufficient for topology compatibility. MA uses the two explicitly named RD Grad test records as diagnostic specimen guards and experimentally applies only material-only Base/Barrel pairs and their independently matched preview peers (consumer-selected slot, dynamically resolved provider). No propagation to unmatched peers, scope/other attachment coupling or structural edits.

The material application adapter uses `MaterialBatch` (owned exact baseline + explicit occurrence/material values), `ApplyMaterialBatch`, `RestoreMaterialBatch` and `VerifyMaterialBatch`. Worker builds the batch from LR/RC; verified Running update retains the baseline before invoking the narrow native adapter, so restoration is not dependent on worker continuation delivery. Reacquire the attached slot and check the whole captured observation, token, every peer, enabled owner-matched component and Codeware `LoadAppearance(Bool)->Bool` signature before writing. Refresh sequentially, reacquire and verify after each write; no native handles escape a callback. Hold for 15 seconds, verify again, restore same exact assembly (permit only baseline/requested material values) and verify restoration. Stop on failure or changed assembly, never refresh a detached/replacement component or write on teardown. No atomic renderer transaction, visual readiness, mesh resource availability beyond observed donor evidence, or guaranteed recovery after replacement/early exit. [MA](ai/weapon-appearance-evidence.md#native-ma) confirmed both stable-context Base/Barrel batches and restoration in two fresh launches, including four coordinated preview occurrences, negative controls and no observed flicker. This supports larger explicitly selected material batches; no new native mechanism is implied.

Temporary MB expands only the consumer scope to Barrel, Magazine and MagazineEmpty, requiring distinct shared providers and independently agreeing root peers in preview. Non-material and other provider occurrences remain untouched; uses the same validated apply/restore adapter, with the same controls and timed inspection. [MB](ai/weapon-appearance-evidence.md#native-mb) confirmed four world/eight preview material writes and restoration through the unchanged adapter, zero writes in negative controls and no observed flicker. Stable attachment only; normal gameplay lifecycle remains unverified.

Temporary MC keeps the MB selection and captures independent world/preview baselines, applies one verified world batch, then observes both slot contexts through timed holster, redraw, reload, inventory and weapon-switch action windows. No preview mutation or reapplication. Compare selected occurrences by unique provider/type/name/mesh and report original/desired/other, missing/ambiguous, exact identity and full ordered layout excluding selected material fields. Prompts are test instructions, not engine-confirmed events; retained preview is not visibility. Guarded restoration targets only the original attached observation; replacement observations do not authorize writes. Unverified restoration is explicit, including after reconstruction or early exit. [MC](ai/weapon-appearance-evidence.md#native-mc) confirmed four desired world values surviving two observed weapon-switch round trips with no reapplication, original observed identity/layout and verified restoration. Read-only Military previews repeatedly acquired new weapon IDs with all eight authored values; a Neon preview was observed at 11 then 58 components. User confirmed the world appearance visually persisted until restore. Timed prompts do not isolate reload/holster causality. Prefer consumer-triggered reconciliation that checks actual readiness and skips already-correct state; notifications and script-facing service boundaries remain undecided.

Temporary MD reverses MC's mutation context: independently capture authored world/preview baselines, apply a single coordinated Military preview batch after stable observed capture, and observe both contexts during close/reopen and Neon/Military selection round trips. World and donors read-only; no reload-specific monitoring, reapplication or replacement/detached writes. Timed instructions do not establish visibility or engine events. Report the last sampled authored replacement independently of guarded restoration of the original preview; replacement baseline does not prove original destruction or cleanup. [MD](ai/weapon-appearance-evidence.md#native-md) confirmed eight coordinated preview writes, no world propagation (243 and 221 matching world samples), retained modified preview and authored replacement in two runs. Both original restoration attempts safely rejected changed identities without writes; restoration of the original remains unverified. Actual menu transitions are not established by timed prompts; defer re-verification until event-correlated observations.

## Local prerequisites, not global lifecycle policy

| Operation | Necessary condition |
| --- | --- |
| Record / factory discovery | Relevant engine data or valid cached values available. |
| Native extraction | Verified resource access, execution context and dependent job ownership. |
| Installed composition | Valid owner and exact ItemID. |
| Reconciliation / application | Suitable, owner-matched and populated assembly; current operation validity. |
| Pure-data comparison | Appropriate value data; no engine access. |
| Native retirement | Dependent completion and verified release affinity. |

IronFixer does not require a universal main-menu, inventory or gameplay state. Each native boundary checks its actual prerequisites and reports unavailable/deferred work as appropriate. Qc's menu-quiet gate was a diagnostic policy, not a universal extraction prerequisite; asynchronous native submission safety remains unresolved.

## Initial optimization policy

| Mechanism | Starting approach |
| --- | --- |
| Factory index | Lazily index relevant game-owned catalogue tables by scoped alias, preserving ambiguities. F inspected 436 rows across four tables; avoid scanning the whole weapon catalogue. Retain values, release native resources. |
| Record metadata | Read on demand; introduce a TweakDBID-keyed value cache if repeated reads justify it. |
| Authored descriptors | Reuse completed value sets keyed by `(ResourcePath, definition CName)`. Start without persistent caching if sufficient; add a bounded session-scoped cache when useful. |
| In-flight coalescing | Add when overlapping requests justify it. Shared work remains valid while needed by any consumer; cancellation never bypasses safe retirement. |
| Native residency | Retain only required flight backing initially; reuse within a provider flight as appropriate. Defer warm resource-token retention. |
| Prefetch | Defer; allow explicit advance requests later based on consumer needs. |
| Live assembly state | Reconcile relevant instantiated assemblies; do not introduce a fixed three-equipment-slot appearance cache. |

Caches are optional stage-internal optimizations, not pipeline contracts. Keep cached knowledge separate from current assembly identity and consumer generation; scope values to valid game/resource data. Resource/data invalidation, bounds and eviction policies must be established before retaining knowledge beyond that scope. A superseded operation does not invalidate already complete, still-valid descriptor knowledge. Do not cache transient failures as permanent misses or retain engine handles in value caches.

Measure the working end-to-end implementation before adding complexity: resolution latency, repeated native requests/extractions, cache memory and engine-thread workload. Keep diagnostics bounded and use the smallest useful optimization.

Related: [threads](threads.md), [pipeline](pipeline.md), [weapon record relations](refs/weapon-record-relations.md), [appearance provider relations](refs/appearance-provider-relations.md), [entity assembly lifecycle](refs/entity-assembly-lifecycle.md).
