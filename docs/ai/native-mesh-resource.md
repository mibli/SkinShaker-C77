# Native mesh resource replacement

**Isolated mesh resource replacement (MR1–3), 2026-12-27.** World-only Military Grad barrel decal `w_rifle_sniper__techtronika_grad__base1_01_decal_d01_default3123` (mesh 2352381362644171245), Panam donor `w_rifle_sniper__techtronika_grad__base1_01_decal_d01_panam5230` (mesh 4574579374953086221). Both use the same observed skinned component type, placement/skinning, mesh appearance default and mask. Donor captured read-only with strong mesh handle, not a retained entity.

- MR1 rejected unequal ordered bone names before any write. MR2 made that comparison diagnostic; donor bones barrel/back_aim, original additionally chamber_opener. MR2 reached but rejected the reflected ChangeResource signature, with no outstanding write. Compile-time REDscript contract succeeded.
- MR3 resolved inherited native instance `entIComponent::ChangeResource` with actual parameters: path `redResourceReferenceScriptToken` (SDK ResRef, class, size/alignment 8), optional wait Bool (size/alignment 1), Bool return. The computed names carry script_ref prefixes; the actual reflected types, not a guessed raRef registration, are used for ExecuteFunction. Explicit wait=false submitted without blocking; no raw mesh field writes or REDscript invocation bridge.
- Two fresh launches: world entities 10116642 and 10116639 respectively, same Military item record/seed; donor swapped away before application. Apply submitted at 328/153 us, later both declared and effective mesh matched donor, same appearance and ordered descriptor baseline except resource; verification 56/60 us. Restore submitted at 109/104 us. These are native call costs, not asynchronous load times. User confirmed visually that the sticker disappeared on restoration; no final verify command was issued in either run (restorationUnverified=true). Both sessions closed normally with drained resource flights. Second run first attempted capture on Military: absent component rejected with no retained backing or write.
- Confirms isolated in-place resource replacement across this intra-family pair despite unequal bone arrays, and visual restoration. Does not establish arbitrary skeletal compatibility, cross-family replacement, combined resource/property changes, preview-peer behavior, or programmatic restoration completion. Keep exact identity and provenance; use observed effective resource plus copied descriptor verification before delivering a completed operation. Do not equate submission with retirement or renderer readiness.

**Resource reconciliation integration (MRI), 2026-12-27.** Same donor/target mesh paths. A value-only opt-in recipe passed through the worker reconciliation pipeline (thread 392, one resource pair/change); native adapter on thread 352 submitted and verified the resource operation instead of trial-specific writes.

- Apply: adapter Pending (9), attempted=1, retained=true, outstanding=true; explicit verify later returned Verified (0), one verified MeshResource step (occurrence 26), with effective mesh and full copied descriptor observed.
- Between apply verification and restore, target was unequipped/re-equipped: same weapon entity 10116637, same exact item identity and successful fresh live resolution. Retained exact item/component witnesses remained valid. This is not evidence that a destroyed/recreated entity is restorable.
- Restore: Pending (9), attempted=1; explicit final verify returned Verified (0), original effective resource and descriptor observed, one verified step, retained=false, outstanding=false. Session closed normally; resource flights drained=true.
- Confirms the single-world-resource batch, non-blocking submission, explicit observation and verified retention/release round trip. Verification remains an observation, not an engine job fence. No mixed descriptor operations or preview peers yet; no automatic resource reapplication.
- Checkpoint rebased onto the newer startup RTTI contract validation; the ChangeResource contract is now also checked before worker startup and on the concrete instance. Startup behavior awaits the next game run.

**Mixed resource and descriptor changes (MRX), 2026-12-27.** Same Military target occurrence 26 and Panam donor. Two explicit orders, mask 18446744073709551615 -> 0; worker thread 740, native thread 352; startup RTTI contract validation passed. Both worker plans had one resource pair and two changes.

- A (mask first): mask changed and verified with original mesh effective. Weapon unequipped/re-equipped between mask and resource submission; same entity 10116639 and successful fresh live resolution. Resource submitted (Pending); declared path already donor, effective handle still original. Subsequent verify observed effective donor and mask 0, maskReset=false. Reverse restore submitted original resource with mask 0, verified original effective mesh, restored full original mask, final verify released backing (retained=false, outstanding=false).
- B (resource first): submitted donor resource with original mask; declared path donor but effective mesh still original. Later verified donor resource, then applied mask 0; subsequent verification confirmed both, maskReset=false. Shutdown occurred without a restore command (restorationUnverified=true); resource flights drained=true. No B restoration evidence.
- Extra invalid-phase verify before apply was rejected without write, donor retained. No evidence that unchanged assembly identity survives reconstruction; no job-fence or renderer-readiness guarantee.
- Both staged orderings worked for this single world decal and chunk mask. Prefer resource-first on apply, verify effective mesh before descriptor changes, restore descriptors before returning the original mesh, then verify the complete original state. Do not generalize to different materials, disabled meshes, multiple resource occurrences or preview peers until tested.

**Mixed batch adapter integration (MXI), 2026-12-27.** Same donor/target decal; native thread 352, worker 740, startup component calls validated. One worker plan, one mixed resource pair and two changes on occurrence 26.
- Apply submitted once (phase 1, attempted=1); declared donor path changed while effective mesh was still original. Read-only verify later observed the donor effective with original full mask, but remained Pending (phase 1, attempted=0, refreshed=0). Advance verified the resource and applied mask 0 (phase 2, attempted=1, refreshed=1, verifiedSteps=2).
- Restore requested directly from phase 2 (no phase 3 advance in this run). Original full mask restored and original mesh submitted (phase 5, attempted=2, refreshed=1). Duplicate restore and read-only verify while pending both attempted=0; original resource and mask were already observable, but neither command advanced the phase.
- Advance verified original resource and mask (phase 6, verifiedSteps=2); final read-only verify released backing (retained=false, outstanding=false). User observed sticker disappear and return. Session closed normally; flights drained=true.
- Confirms staged resource-first mixed application and reverse restoration, no replay while pending, restoration from a verified intermediate observation, and exact-assembly lifetime cleanup. Separate terminal applied phase 3 remains unobserved in MXI. No engine job fence, generalized multi-resource or preview evidence established.

**Generalized mixed batch (MGB, test 1), 2026-12-27.** Panam donor 10117138, Military target 10117135, native thread 348, worker 736; startup component contracts validated. One resource pair, four changes across three live provider groups:
- Occurrence 26, Barrel provider 6100488538727095390: decal resource 2352381362644171245 -> 4574579374953086221, mask 18446744073709551615 -> 0.
- Occurrence 14, Magazine provider 9763434339350600801: unchanged resource 13837501900999825004, declared and effective mesh appearance 16982411286042166782 -> 1921555029838719157.
- Occurrence 17, MagazineEmpty provider 3059543384581851843: unchanged resource 8246980792415099692, enabled true -> false.
- Apply submitted once (phase 1, attempted=1). First advance confirmed effective decal and applied the three descriptor changes (phase 2, attempted=3, refreshed=3, verifiedSteps=4). Second advance verified terminal applied phase 3 with zero writes. Restore ran descriptors in reverse property order then submitted original resource (phase 5, attempted=4, refreshed=3, verifiedSteps=3); next advance reached phase 6, all four steps verified. Final verify released native backing (retained=false, outstanding=false, attempted=0). User saw the decal disappear/reappear; other visible differences were subtle (empty magazine and material on standard magazine). Session closed normally, resource flights drained=true.
- Confirms one batch spanning multiple provider groups, all four property kinds, original and desired effective decal, effective magazine appearance and exact descriptor/lifetime restoration. Does not establish multiple resource submissions, resource plus material on the same occurrence, arbitrary donor bindings, or renderer visibility of disabled components. Lists identified Panam silencer occurrence 27 (10960403972074090369, default) versus Military muzzle brake occurrence 27 (2464220224391066944, Military). Different selected appearances alone do not establish incompatibility; compare actual mesh catalogues and binding evidence before changing the trial admission rules.
- Earlier E-D119–129 in [independent preview experiments](independent-preview-experiments.md) found visibleWithScope on Liberty/Dex geometry and user-confirmed native rail visibility controlled by ScopeData.hasScope without resource/mask mutation. This is a lead for the reported persistent Nue rail, not proof of the same mechanism on Nue.

**Mesh compatibility and visibility (MCV), 2026-12-27.** Read-only, no writes. Panam Grad donor 10117623 and Military target 10117620, native thread 352; donor self-comparison all equal, cross-comparison admitted, discarded cleanly. Donor silencer 10960403972074090369 (provider 18409553461461911675, panam) and target muzzle brake 2464220224391066944 (provider 6100488538727095390, military1), occurrence 27 each. Same template, exact skinned class, enabled/full mask, identity local pose, one ordered chamber_opener bone/matrix count, no float tracks or visibility/rendering-plane parameters; parent and skinning names Barrel vs root. Complete catalogues: donor only default, target nine (default, pimp1/2, military1/2, neon1/2, buck, scav). Shared default; donor lacks original military1, target supports donor selection. Resource-only comparison cannot establish fallback or binding compatibility; experiment with shared appearance before substitution, preserving target binding and restoring original resource before original appearance.
- Nue (record 103941575327) unscoped 43 components/19 meshes, scoped 59/27; all 19 common listed mesh descriptors unchanged in reported fields, eight scope meshes added. Rails rail_01 (355091955461035132), rail_8304 (11655047743242604449). Tamayura (125164720269) unscoped 33/10, scoped 42/17; all ten common mesh entries unchanged, seven scope meshes added. Rails rail_01 (3404987128944153542), rail_1657 (7414007932766515975). Both families' two rails use provider 15941921528764718620, parent/skin Barrel, visibleWithScope (17553478427678961435), no rendering plane parameter, enabled/full mask and same effective resource/appearance with or without scope. Distinct world entities after scope installation. This supports E-D129's animation-driven rail mechanism but does not measure evaluated visibility or prove the prior persistent rail's cause.
- Named visibility parameters also showMagazine, showMagazineReload, visibleWhenAiming and invisibleWhenAiming. Preserve native conditional visibility rather than deriving it from enabled/mask. Session closed normally; flights drained.

**Shared-appearance round trip (MGB, test 2), 2026-12-27.** Panam donor 10117620, Military target 10117617, occurrence 27, native thread 352; donor resource 10960403972074090369, original 2464220224391066944. Two separately retained immutable adapter batches: original appearance military1 -> shared default, then resource-only replacement with default as baseline. No companion changes.
- Shared appearance applied/verified (attempted=1, refreshed=1); declared and effective default, original mesh intact. Resource submitted once (phase 1), declared donor/effective original; next advance verified both donor paths and default (phase 3, attempted=0). User saw the silencer with no visual oddity.
- Restore submitted once (phase 5), original resource already effective at submission readback, still default. Advance verified original resource/shared appearance (phase 6); next advance restored military1 (attempted=1, refreshed=1). Final verify original declared/effective resource and appearance, backing released; retained=false, outstanding=false. Four attempted mutations total, no failed or repeated submissions; session closed and flights drained.
- Original provider 6100488538727095390, authored definition military1, full mask, enabled=true, parent/skin root, visibility/rendering-plane None preserved at every observation. Same exact target item/component witnesses throughout. Establishes that equal donor binding is unnecessary for this intra-family pair and that an explicit shared appearance permits a reversible resource swap. Does not establish automatic fallback, arbitrary bindings or renderer job completion. Next isolate a resource-only substitution with intentionally unsupported original appearance.

**Native appearance fallback (MGB, test 3), 2026-12-27.** Panam Grad donor 10117621 (silencer 10960403972074090369), Military 10117618 and Neon 10117620 targets (muzzle brake 2464220224391066944), occurrence 27, native thread 348. Two complete resource-only exchanges with no explicit appearance mutation or recovery. Exact target identity, provider 6100488538727095390, full mask, enabled=true and original placement/skinning retained.
- Military: direct ChangeResource accepted; declared military1 (14517425909308050981) remained unchanged while both paths matched the donor, effective default (16982411286042166782). Two delayed checks confirmed this state. Neon: immediate declared donor/effective original and neon2 (1921555029838719157); delayed check confirmed both donor paths and effective default, declared neon2 unchanged. Both had meshPresent=true, appearancePresent=true, declaredInCatalogue=false, effectiveInCatalogue=true, effectiveCatalogueHandle=true, originalAppearanceHandle=false on verified donor state.
- Both original resource submissions accepted once. Military restored immediately at submission readback; Neon remained transitional until delayed verify. Both restored original declared/effective path and appearance, originalAppearanceHandle=true, all catalogue checks true, retained=false, outstanding=false. Two resource submissions per round trip, no appearance setter or LoadAppearance recovery. Extra advance/restore after Neon release rejected with no write. Session closed normally, flights drained.
- User confirmed visible silencer without obvious anomalies on both, slight muzzle colour/possible overlap difference in Neon. Visual tags or preserved placement are hypotheses, not established causes. The effective handle belongs to the new mesh catalogue rather than the old appearance object. Native fallback is therefore supported for this intra-family pair; a declared/effective mismatch alone is not failure. Keep the original declared name and require exact restoration; do not infer general compatibility or renderer readiness from this result.

**Fallback-aware adapter integration (MFI), 2026-12-27.** Three verified common-adapter round trips, native thread 348, occurrence 27, provider 6100488538727095390, original muzzle 2464220224391066944 -> Panam silencer 10960403972074090369. Military target 10118092 and Neon 10118093. Original declared appearance retained throughout: military1 or neon2. No manual appearance mutations.
- Resource-only runs: phase 1 submit (attempted=1), phase 3 advance/verify (attempted=0, verifiedSteps=1), phase 5 restore (attempted=1), phase 6 advance/final verify (attempted=0). Military immediate readback already had both donor resource paths but an old military1 handle absent from the donor catalogue; later verified default with effectiveCatalogueHandle=true. Neon immediate effective original resource/appearance, later donor/default. Both final states original resource and appearance, full mask, enabled=true, catalogue membership true; retained=false, outstanding=false. Repeat apply without donor rejected, no write.
- Resource plus mask on Neon: phase 1 submit once, phase 2 first advance verified resource then applied mask 18446744073709551615 -> 0 (attempted=1, refreshed=1, verifiedSteps=2); phase 3 next advance confirmed both with zero writes. Fallback effective default remained valid throughout. Restore phase 5 restored mask then submitted original resource (attempted=2, refreshed=1); phase 6 advance/final verify confirmed exact original appearance neon2, paths and mask, verifiedSteps=2, retained=false, outstanding=false. User confirmed muzzle disappeared at first advance, stayed invisible, became visible at restore. Four intended mutations, no repeats. Clean session end, resource flights drained.
- User subsequently identified the previously suspected Neon muzzle clipping as the vanilla finish's texture; no observed transplant-specific visual anomaly. MFI establishes common-adapter native fallback, including same-occurrence mask refresh and reverse restoration. Original resource and declared/effective original appearance remain exact. Explicit new appearance mutations on a replaced component still require both names on the donor for descriptor-first restoration; resource-first experiment is next. No production selection-admission or preview resource support changed.

**Resource-first restoration (RFR), 2026-12-27.** Verified Neon Grad round trip on the established muzzle pair (weapon 10118610, occurrence 27, provider 6100488538727095390, native thread 348). Four forward adapter operations derived from the same original snapshot: (original muzzle 2464220224391066944, neon2 1921555029838719157) -> (donor silencer 10960403972074090369, declared neon2/effective default 16982411286042166782) -> (donor, explicit default) -> (original, default) -> (original, neon2). Each resource submission accepted once and each explicit appearance mutation attempted/refreshed once. Delayed observations verified every stage. On return-resource submission both resource paths already matched the original but the effective appearance handle did not yet belong to its catalogue; delayed verification confirmed actual catalogue membership before restoring neon2. Final observation verified original resource, declared/effective neon2, original appearance handle, full mask, enabled state and exact retained component witness; backing released, outstanding=false, clean session end and resource flights drained. User observed no application anomalies and a temporary colour difference during restoration until the final appearance step, consistent with the shared default state. This validates resource-first appearance restoration for a shared explicit name, not arbitrary absent names on the return mesh. Next integrate the ordering in the reusable mixed-batch adapter, restoring masks/enabled state before resource replacement and deferring affected appearance names until original resources are verified. No production selection-admission or preview resource support changed.

**Resource-first integration (RFI), 2026-12-27.** Two verified common-adapter round trips (Neon Grad 10118613, occurrence 27, provider 6100488538727095390, native thread 348). Original muzzle 2464220224391066944 -> Panam silencer 10960403972074090369. A single immutable retained batch replaces RFR’s four separately orchestrated operations. Resource + explicit appearance and resource + explicit appearance + zero mask both followed phases 1 -> 2 -> 3 -> 5 -> 7 -> 8 -> 6 -> final verify/release.
- Both resource submissions began with transitional readback. First advance verified donor resource and applied explicit default 16982411286042166782 (and zero mask in test 2); second advance verified the complete desired state. Test 1 attempted/refreshed one descriptor, test 2 two. No repeated writes.
- Restore submitted original resource with explicit default retained; test 2 first restored full mask 18446744073709551615 (attempted=2, refreshed=1). Both original resource paths already matched in test 2 at phase 5 while effectiveCatalogueHandle=false despite declaredInCatalogue=true and effectiveInCatalogue=true. Phase 7 verified the original mesh and actual catalogue handle with default, then phase 8 restored neon2 1921555029838719157 (attempted=1, refreshed=1). Phase 6 and final verify confirmed original paths, declared/effective neon2, full mask, enabled=true and exact assembly/descriptor witnesses, verifiedSteps=2/3, retained=false, outstanding=false. Four and six intended mutations respectively. Clean session end, resource flights drained.
- User confirmed the silencer became invisible after the first advance of test 2; original default muzzle reappeared at restore and Neon finish returned after second restoration advance. RFI confirms resource-first restoration of same-occurrence shared explicit names in the reusable adapter, with masks restored first and no early release. Explicit new names are currently required on both meshes; an explicit donor-only name carried through return-resource fallback is the next experiment. No production selection-admission, preview resource support or rendering completion fence established.

**Asymmetric appearance compatibility (AAC), 2026-12-27.** Verified reverse Grad pair on Panam target 10119104 (Neon donor 10119102, occurrence 27, provider 18409553461461911675, native thread 348). MCV confirmed complete catalogues: donor muzzle 2464220224391066944 supports default and neon2; original silencer 10960403972074090369 supports only default. Four forward adapter operations derived before any write: (silencer, default 16982411286042166782) -> (muzzle, default) -> (muzzle, neon2 1921555029838719157) -> (silencer, declared neon2/effective fallback default) -> (silencer, default). Each resource submission attempted once and each explicit appearance mutation attempted/refreshed once; four intended writes, no repeats. At return-resource submission (stage 4) both resource paths already matched original, but declaredInCatalogue=false, effectiveInCatalogue=false, effectiveCatalogueHandle=false: the old neon2 handle persisted. Stage 5 verified both original paths, declared neon2 retained, effective default, declaredInCatalogue=false, effectiveInCatalogue=true, effectiveCatalogueHandle=true. Stage 6 explicitly restored default; final verify confirmed both original paths/names, exact retained item/component and mesh witnesses, full mask, enabled=true and unchanged other descriptors, retained=false, outstanding=false. User confirmed visual restoration, clean session end and resource flights drained. AAC establishes native return-resource fallback for donor-only explicit names; combined with RFI, it supports directional fallback without requiring a shared name bridge. Next integrate the return observation in the common mixed adapter, retaining exact terminal appearance and separate resource/descriptor verification. Mutually exclusive selected names in a single round trip, production world/preview admission and renderer fences remain untested.

**Asymmetric compatibility integration (ACI), 2026-12-27.** Use one immutable common-adapter batch for either verified direction. The selected name must exist on its intended mesh and the original name on its original mesh; no cross-catalogue requirement. On return, phase 5/7 may accept native fallback only for the exact deferred appearance change on an already-returned occurrence, with declared name absent, different effective name, actual catalogue handle and exact retained original resource/component. Phase 7 is separate from original appearance submission (8) and exact terminal verification (6); unchanged original names and final restoration never admit return fallback. Maintain existing early mask/enabled-state restoration and read-only final release. Replace AAC orchestration with apply_asymmetric and apply_asymmetric_mask on the common adapter; probe admission isolates the verified reverse Grad pair. RFI actions remain available. No production admission or preview resource support changed; mutually absent original/donor names in one batch remain unverified.

- Two verified round trips, Neon muzzle donor 2464220224391066944 -> Panam silencer 10960403972074090369, target weapon 10119103, occurrence 27, native thread 348. Resource + explicit neon2 and resource + neon2 + zero mask respectively; phases 1/2/3/5/7/8/6. Four/six attempted mutations, two/three verified properties. Duplicate advance at phase 3 made no writes. Return observation confirmed declared neon2 absent, effective default and actual original catalogue handle before explicit default restoration. Final verify confirmed exact original descriptor, both resource paths and names, full mask, enabled=true, retained=false, outstanding=false. Clean session end, resource flights drained.
- Visual caveat ("ghost effect"): with zero mask, a faint silencer-like shader effect remained until restoration, despite donor resource/appearance and mask 0 verified repeatedly; enabled stayed true. Unresolved whether another component, an independent rendering pass, or renderer interaction with an invisible mesh/appearance state. Descriptor verification is not rendered visibility; no compatibility restriction or shader workaround inferred. Both restorations were visually successful.
- Next: multiple resource occurrences in one immutable batch, serialized resource submission/verification and reverse restoration with independently deferred appearance names.

**Multi-resource batches (MRB), 2026-12-27.** Capture two meshes from one donor assembly and map them to distinct named target occurrences on another instance of the same template. The probe requires one unchanged declared mesh appearance and one differing explicit donor name, both supported on their intended meshes. No chunk mask or enabled changes. Use the existing immutable adapter batch, not a series of independent trials: submit in ascending occurrence order, wait for the first resource before submitting the second, apply the explicit descriptor only after both resources are verified, restore resources in reverse order, then restore the deferred original name and verify the whole baseline before release. Log each occurrence's effective paths, names and actual catalogue handle. Test Panam decal/silencer against Military decal/muzzle, then reverse to exercise asymmetric return fallback in the presence of a second resource. No production admission changes.

- Two verified world round trips, Military target 10119104 (provider 6100488538727095390), Panam target 10119107 (provider 18409553461461911675), native thread 348. Occurrence 26 decal (2352381362644171245 / 4574579374953086221, default both), occurrence 27 muzzle (2464220224391066944 / 10960403972074090369, military1 / default). Both followed phases 1/1/2/3/5/5/7/8/6; six attempted mutations, three terminal verified properties, two observed occurrences. Advance verified each earlier resource before submitting the next; restoration reversed occurrence order and deferred the explicit appearance until both original resources were verified. Full mask and enabled=true preserved. Final verification released backing (retained=false, outstanding=false); clean session end and resource flights drained.
- Military apply observed native default fallback on the donor silencer before explicit default. Reverse apply observed both resource paths and names matching target but effectiveCatalogueHandle=false at the first advance; the next advance confirmed handle membership before explicit military1. Reverse restoration verified declared military1 absent / effective default with actual catalogue handle on returned silencer while decal restoration was still pending, then verified both original resources before explicit default. No replay or premature release.
- User confirmed visual swaps and restoration. First run reported immediate silencer appearance, decal noticed by second advance; native submission/readback shows decal first and original muzzle untouched until first advance. Reverse run followed visual submission order (decal first; silencer restored first). Renderer timing remains distinct from native descriptor/handle observations. No additional compatibility guard inferred.
- Next: bounded automatic progression on the verified native context using the same immutable batch and phase adapter, with explicit apply/restore intent and no always-on observation.

**Automatic batch progression (ABP), 2026-12-27.** `apply_multi_auto` and `restore_auto` use the existing MRB trial and immutable common adapter, with a temporary consumer continuation in ResolutionCoordinator. After lifecycle ingress, the verified Running update checks at most one due step, no engine reads when idle. Observe pending work at 100 ms cadence, with a 15 s per-command deadline (neither is a completion fence). Each due step calls the existing Advance, stops on non-Pending/non-Verified errors without replay, and automatically performs a separate read-only final Verify after verified restoration. Session/target token or inventory-demand changes stop continuation, retaining outstanding backing until exact manual recovery or session end. Superseding a CET reply does not invalidate already-admitted native writes; competing mesh commands are rejected while progressing; auto_status can attach a new mailbox. Log attempted writes, phase transitions, verification evidence and terminal outcome; suppress unchanged pending polls. No worker, timer thread, new native API, production selection admission or preview resource support. Manual MRB actions remain available for recovery.

- Both MRB directions completed automatically (Military target 10119101, Panam target 10119104, native thread 348). Apply took 333 ms in each run, three advances and three attempted mutations; restore took 533/550 ms, five scheduled observations including final read-only verification and three attempted mutations. All three properties verified, phases 1/1/2/3 and 5/5/7/8/6/6, retained backing released only after final verification; no repeat writes or deadline failures. Reverse restore verified declared military1 absent / effective default with actual catalogue handle before explicit default. Both sessions of the test ended in a single clean gameplay session close, resource flights drained. User confirmed the visible sequential progression and restoration.
- Incorrect muzzle component name (missing underscore) rejected without mutation or loss of the first captured donor; corrected capture succeeded. Interruption, overlap rejection and controlled resume not yet tested. Next: session-owned resource batch execution, explicit suspended continuation recovery against exact retained witnesses, and deterministic interruption probes.

**Automatic batch lifecycle (ABL), 2026-12-27.** Extract the session-owned immutable recipe, resource/assembly lifetime and phase into IronFixer::ResourceBatchExecution; the normal mesh trial delegates Apply/Advance/Restore/Verify to it. Initial relevance only admits an operation; subsequent checks use the owning session. Preserve the existing adapter and its exact expected-transition verification. SkinShaker owns scheduling, target/preview demand, reply delivery and suspend/resume policy. Target/preview invalidation or readiness deadline suspends the continuation without releasing backing; a failed/uncertain adapter call stops automatic progression without replay. Explicit resume first checks the same session and reacquires the exact original assembly and component witnesses via read-only Verify (pending is not terminal success); subsequent Advance independently checks all expected fields before submission. A wrong target or destroyed assembly cannot adopt the baseline. Fresh target token and bounded observation deadline only after admission. Duplicate/overlapping mesh commands rejected without writing while running, held or suspended. Temporary apply_multi_hold/restore_hold inhibit advancement immediately after the first native submission to make lifecycle changes deterministic; resume_auto continues from the retained phase, not a new apply/restore request. Test held apply, competing restore rejection, weapon swap, wrong-weapon resume rejection, original-weapon resume, held restoration, inventory open/close, then resume and exact final release. Normal automatic actions remain available; no production intent or preview resource admission change.

- Human-confirmed interrupted world round trip, Military target 10119102, donor 10119105, native thread 364. Held apply phase 1 remained at one mutation/zero advances for over 36 s; overlapping restore refused. Unequip suspended at unchanged counts. Wrong-weapon resume status 4, phase 1, attempted=0; original target reobserved with identical entity, read-only status 9 and attempted=0, then apply completed in 333 ms from resume (3 advances, 3 mutations, 3 verified properties, outstanding=true). No replay.
- Held restoration phase 5 submitted one mutation; inventory open suspended at zero advances. Preview represented the same logical item but distinct entity 10119223 (57 components vs world 39); resume from inventory rejected before native verification. Inventory close permitted exact world resume (status 9, phase 5, attempted=0). Restoration completed in 553 ms (5 advances including final read-only verify, 3 mutations, 3 properties); exact original decal/muzzle paths, military1/default names, full masks and enabled state observed; retained=false, outstanding=false. Clean session end, resource flights drained. Temporary unavailability proven, not assembly destruction or outstanding session-end recovery.
- Next: use accepted lifecycle transitions to resume only when the exact original assembly is observed again, without polling suspended work or refreshing the mutation recipe.

**Automatic batch resumption (ABR), 2026-12-27.** SkinShaker coalesces accepted lifecycle ingress and relevant world-resolution delivery into a native resume opportunity. Reconsider only lifecycle-suspended continuations, once per eligible visual target token; clear the candidate on loss of readiness or inventory open. Wait for the existing current world observation, not an idle native poll. Reuse ABL's exact retained witness check (read-only, attempted=0); only then update relevance and the bounded observation deadline and continue the saved phase. Wrong targets remain suspended without replay or release. Inventory blocks world admission even with a matching logical item. Deadline suspension remains explicit-only; uncertain adapter failure still stops rather than retries. Diagnostic holds remain held until a lifecycle interruption (or explicit resume); no production intent or preview mutation admission changes. Test held application, wrong-weapon rejection without a CET resume command, original-weapon automatic continuation, held restoration, inventory open/close and automatic verification/release.

- Human-confirmed interrupted world round trip, Military target 10119101 (39 components), Panam donor 10119104 (41), native thread 352. Held apply suspended at one mutation/zero advances. Wrong weapon resolved then one event-sourced resume check status 4, phase 1, attempted=0; no further checks during roughly 25 s on that target. Return to original target: visual event 19:55:24.577, resolved .810, event resume .844 (status 9, attempted=0), completed 19:55:25.177 (600 ms from visual, 333 ms from resume, three advances/mutations/verified properties). User observed complete customization before draw animation finished.
- Held restoration suspended at one mutation/zero advances during inventory open; preview entity 10119216 (57 components) was not admitted. Inventory closed 19:56:36.075; event-sourced exact resume in same timestamp, final completion .625 (550 ms, five advances including final verify, three mutations/verified properties, retained=false, outstanding=false). No resume_auto issued, no replay, no idle retry; exact original resources and descriptors verified; clean session end and resource flights drained. Deadline suspension and actual destruction/unverified session end remain separate experiments.
- Next: use the existing native AssemblyLifetime weak item witness to retire a resource batch only when its original assembly has authoritatively expired, and distinguish this from a session termination with restoration not verified.

**Assembly lifetime expiration (ALE), 2026-12-27.** Expose the common resource executor's existing AssemblyLifetime::Status through LifetimeStatus. MeshResourceTrial::ReconcileAssemblyLifetime returns value-only original identity, phase and weak status; only Expired retires the whole trial (including donors) on the verified engine context. No restoration write or success claim. Alive (including unequipped) and Untracked never retire. SkinShaker reconciles lifetime on coalesced accepted lifecycle/ready world delivery events and explicit mesh commands, before resumption; also when an applied batch has no active automatic continuation. Expiration cancels the obsolete scheduler and worker handle, logs original entity/phase and outstanding=false, and makes new donor admission possible. The temporary lifetime_status action exposes the same weak check without component writes. Session end takes precedence: cancel continuation and release native backing with restorationUnverified=true if outstanding; context-closing without native access still abandons handles until process exit as before. No polling, timeout-based destruction inference or change to the isolated compatibility bridge/production selection.

- Human-confirmed held application, epoch 2, original Military assembly 10119102, Panam donor 10119105, native thread 376. Held phase 1, one mutation, zero advances; unequip and different target retained weak status 1 (alive), wrong-target resume status 4, attempted=0. Inventory open still alive; inventory close 20:34:12.907 observed status 2 (expired) and automatically retired the original exact batch; phase 1, advances=0, mutations=1, restorationPerformed=false, attempted=0, retained=false, outstanding=false. No subsequent write.
- Fresh session epoch 3 admitted donors and new Military assembly 10119103, held phase 1 with one mutation. Session/End 20:37:31.444 terminated continuation (advances=0, mutations=1), restorationUnverified=true, attempted=0, retained=false, outstanding=false. Main menu epoch 4 and newly loaded epoch 5 reported no tracked assembly. Final shutdown clean, resource flights drained. New donor admission after retirement was observed in a fresh session rather than the same session; applied-without-continuation expiration not directly tested.
- Next: read-only authored resource-aware reconciliation and mixed batch planning; no captured donor or mutation required.

**Authored resource reconciliation (ARR), 2026-12-27.** Temporary read-only `SkinShakerPlanWeaponAppearance(slot, partSlot, definition)` follows the existing exact logical group selection (invalid part slot selects root), resolves authored descriptors and opts into same-name resource-aware comparison. The worker calls the existing value-only batch planner; never submits that batch. Native display resolves CName text on Running, logs paired/unmatched/ambiguous and preserved mesh descriptors with provenance, placement/skinning equality and property counts. Existing intent/application admission unchanged; no donor capture, mesh loads for mutation or preview writes.

- Human-confirmed world observations (worker 760). Military Grad assembly 10119104, Barrel provider 6100488538727095390: military1 self-control 11 pairs, no changes; neon1 11 pairs, two appearance changes (body and muzzle), no unmatched; panam 8 pairs, one material-only, 3 current/4 desired unmatched, no ambiguity. The unmatched current default decal, muzzle brake and Mesh2246 correspond plausibly to Panam decal, silencer and Mesh2816; the last pair is supported by the respective named parent relationships. Additional Panam silencer decal has no established counterpart. Only the first two replacements already have manual runtime evidence (MR3/MGB/MRB). Planner rejected complete batch, no same-name resource pairs.
- Panam assembly 10119107, overall provider 18409553461461911675, military1 root comparison: 17 pairs, one material-only, one other-field (AppearanceProxyMesh parent MagazineReload vs root), 13 current/3 desired unmatched, no ambiguity. Includes integrated Scope animated component, six scope meshes and two WorldWidgets, plus four Panam-specific meshes; 11 preserved outside root. Never interpret all unmatched components as eligible to remove or add.
- Nue root selection rejected both before and after fitting scope (no unique observed root group). Scoped world 10119245 has 47 components; Scope default to neon3 (provider 9219498060280857075), nine pairs, one appearance change, 38 preserved including both Nue rail meshes. Barrel default to tamayura_2077 (provider 15941921528764718620): five unchanged pairs, 9 current/6 desired unmatched, both rail meshes on each side, all masks full, enabled, parent/skin Barrel. Nue rail resources 355091955461035132 and 11655047743242604449; Tamayura 3404987128944153542 and 7414007932766515975. Confirms provider ownership, not evaluated animation visibility or cause of historical residual rail. Scoped comparison only; unscoped Barrel comparison not performed.
- All five comparisons attempted=0; zero ambiguous correspondences, zero resource pairs (exact name requirement), no write submitted; normal context close with flights drained. Next: read-only cross-name candidate correspondence, including relational evidence, competing candidates and unmatched residues. Do not equate name similarity or a structural match with compatibility or execution authorization.

**Cross-name component correspondence (CCC), 2026-12-27.** `InspectCrossNameCandidates` is a temporary worker-only diagnostic over unmatched (not ambiguous or exact-paired) occurrences of each successfully compared provider. Enumerate unequal component names with equal class and mesh presence; skip a group if its raw unmatched cross product exceeds 256. Record reciprocal competition, exact resource/appearance/mask/enabled/pose equality, binding metadata excluding name, group-local uniquely resolved parent/skinning reference relations (exact pair vs candidate pair vs raw same name, different, ambiguous, absent), and uniquely named child counts. Lexical token overlap is displayed on native Running only, never a match criterion. No ranking, pairing, mutation, extra native mesh loads or change to ARR admission.

- Human-confirmed seven completed world comparisons (worker 748): Military to Neon 0 candidates (ARR two material changes), Military to Panam 7/6 competing, Panam to Military 19/18 competing, Nue to Tamayura 2077 unscoped and scoped 41/40 each, Tamayura default to Nue default 41/40, Masamune default to Nowaki 2077 104/104. Total 253 edges; all local poses and masks equal, 252 different resources, no group skipped, accepted=0 attempted=0 throughout, flights drained. Wrong definition spelling and not-drawn retries rejected. Scoped vs unscoped Nue edges and complete reported evidence identical; reverse Tamayura variant edges identical in reverse (different selected finish).
- Grad: Mesh2246/Mesh2816 unique reciprocal same-class edge with corresponding tentative parent link, same pose and binding metadata. Their respective muzzle brake/silencer candidates have one child each, unlike both decal alternatives (zero children); direct parent and skinning references differ. Body decal and silencer decal both share decal token and equivalent binding/pose; do not resolve by token count. Reverse root comparison has three no-candidate components: animated Scope and WorldWidget0202/3231. Unmatched scope meshes still compete for generic same-class edges, not evidence they should be reused.
- Nue: Mesh8863/Mesh8427 likewise reciprocal singleton with tentative parent link; their respective body meshes each have one child and exact paired Barrel binding. All 40 skinned alternatives share paired parent/skinning, pose and mask; both rails compete with both desired rails, even with scope attached. No new proof of evaluated rail visibility.
- Nowaki overall provider 5437248042497827469: Mesh1475/Mesh4323 share resource 14829740499593439011, same material/pose/mask and exact-paired magazine parent, despite two alternatives per side. ARR independently discovered same-name magazine w_rifle_assault__arasaka_masamune__mag_std_012165 resource 8809459262205727146 to 2287628391649116893 with default to old appearance (difference 8); whole batch still rejected. AppearanceProxyMesh parent MagazineReload vs Barrel is other-field difference. WorldWidget5783 has no candidate; two body meshes per side each have a child, so child count alone cannot identify parents. No interchangeability claim.
- Next: staged structural refinement of hypotheses, starting with distinct strong resource/anchored and reciprocal singleton evidence, then propagation through uniquely resolved parent/child links. Retain conflicts, ties and residual occurrences; no mutation admission.

**Structural correspondence refinement (SCR), 2026-12-28.** Temporary worker-only refinement of the CCC graph: mutually unique same-resource/paired-parent anchors first, original reciprocal singletons second, then mutually unique parent/child proposals supported by earlier hypotheses. No promotion by elimination alone; competing proposals retain their endpoints, residuals and inconsistent links remain explicit. No mesh loads, mutation or change to planner admission.

- Human-confirmed eight completed comparisons (worker 760; Military-to-Panam repeated, both identical). Military-to-Neon control 0/0/0 (CCC edges/supported/residual); Military-to-Panam 7/2/2 (unresolved current/desired 1/2), reverse Panam root-to-Military 19/2/8 (11/1); Nue-to-Tamayura 41/2/28 (7/4), reverse 41/2/28 (4/7); Masamune-to-Nowaki 104/1/101 (12/11), reverse 104/1/101 (11/12). All proposal/link conflicts zero, accepted=0 attempted=0.
- Grad: Mesh2246 <-> Mesh2816 reciprocal singleton (round 1), muzzle brake <-> Panam silencer parent-of-hypothesis (round 2), same witness relation in reverse. Forward residual default decal competes with both Panam decals; reverse eight skinned candidates compete for one decal, with three current occurrences lacking candidates. Do not select by elimination or treat unmatched scope components as removable.
- Nue: Mesh8863 <-> Mesh8427 singleton and its body parent nue__base1_018463 <-> tamayura__base1_013348 propagated in both directions. Remaining complete 7x4 graph is structurally indistinguishable by this strategy. No new rail visibility evidence; scoped comparison not repeated in SCR.
- Masamune/Nowaki: Mesh1475 <-> Mesh4323 same resource and exact paired magazine parent, round 0 anchor in both directions despite two original alternatives each. No additional inference from consuming its endpoints; one no-candidate occurrence on the Masamune side. ARR retained its same-name resource pair and other-field difference. Structural symmetry is evidence, not proof of transplant compatibility.
- Next: bounded, deduplicated resource metadata capture for candidate pairs, including previously supported hypotheses as controls. Compare owned values on worker; treat differences as evidence rather than incompatibility or acceptance.

**Resource correspondence evidence (RCE), 2026-12-28.** Optional authored reconciliation inspection computes CCC/SCR once, collects distinct mesh paths for all candidate edges (including eliminated controls) and differing-resource exact-name pairs, reads up to 64 per operation with four outstanding async submissions through NativeFlightRegistry. The MCV trial and resource flights share bounded native mesh capture. Worker compares owned bone, float-track, material, appearance, selected chunk material and resource-local bounds observations; failures remain per path, no renderer decoding/mutation/admission. Diagnostic snapshots are not retained in the published selection.

- Human-confirmed eight world comparisons (worker 764): Grad-to-Neon 0 paths/0 pairs, Grad-to-Panam 7/7, Panam-to-Grad 13/19, unscoped and scoped Nue-to-Tamayura 15/41 each, Tamayura-to-Nue 15/41, Masamune-to-Nowaki and reverse 23/105 each (including one differing-resource exact-name magazine pair). 111 path reads across operations, all successful; 359/359 comparisons, no limit or request failure, accepted=0 attempted=0, no null appearance entries, no float tracks, native flights drained on shutdown. Scoped/unscoped evidence identical apart from occurrence ordinals.
- Grad decal: original barrel/chamber_opener/back_aim; Panam body decal barrel/back_aim (2 shared), silencer decal chamber_opener (1 shared). Body decal also closer in resource-local bounds (Euclidean six-coordinate difference ~0.283 vs ~0.883). Reverse scope mesh candidates share zero decal bones. MR3 independently validated body decal replacement; silencer and its decal share identical single-bone lists, so equality cannot alone resolve muzzle correspondence. Muzzle/silencer catalogue asymmetry matches MGB3; structurally supported Mesh2246/Mesh2816 share only one of ten/one bones.
- Nue/Tamayura: paired body and rigid mesh hypotheses share four of five/four bones, not equal. Each variant's two rail resources have identical bounds, bones and material entry counts within the variant. Nue rail_01 / Tamayura rail_01 each selected default chunk list has two distinct entries (regular and TPP); Nue rail_8304 / Tamayura rail_1657 have one TPP entry each. Same pattern with or without scope, resource-local bounds nearer corresponding rails than other competing components; named visibleWithScope still not evaluated visibility.
- Masamune/Nowaki: only base1_011315/base1_02 and Mesh7370/Mesh1876 share 11 of 12/11 bones, with the same bone list and bounds in the respective parent/child resources within each variant. Both strongly corroborated and symmetric; CCC linked the child hypothesis to its parent. Resource anchor Mesh1475/Mesh4323 identical path and metadata; same-name magazine pair shares one bone but differs in materials, catalogue and bounds.
- 13/359 comparisons had nonzero shared material names; exact bounds and material entry equality only for the same-resource anchor (both directions). These are not universal compatibility requirements. Next: combine independently corroborating bone overlap, relative bounds and selected chunk material pattern with existing structural refinement, preserve ambiguous alternatives. No application admission yet.

**Combined correspondence refinement (CCR), 2026-12-28.** One worker refinement algorithm retains the structural tiers and uses existing RCE observations for reciprocal bone-overlap/bounds dominance or a genuine nearest-bounds tie resolved by selected chunk material repetition pattern. Compare against all original incident alternatives, including consumed endpoints; require complete comparable bounds and equal local pose. Re-propagate links, retain conflicts and unresolved alternatives. No additional resource flight, naming rule, weighted score or executable admission.

- Human-confirmed nine world comparisons (worker 756), including extra scoped Tamayura-to-Nue: Grad-to-Neon control 0/0/0 (SCR supported/CCR supported/residual); Grad-to-Panam 2/3/0 (unresolved current/desired 0/1), reverse Panam root-to-Military 2/3/0 (10/0); Nue-to-Tamayura unscoped and scoped 2/4/10 each (5/2), reverse unscoped and scoped 2/4/10 each (2/5); Masamune-to-Nowaki and reverse 1/3/81 each (10/9 and 9/10). All 14 baseline hypotheses retained, six bone+bounds and eight chunk-tie hypotheses added. 126/126 path reads and 400/400 resource comparisons; no limits, request failures or proposal/link conflicts. accepted=0 attempted=0 throughout, normal shutdown and flights drained.
- Grad: rediscovered the manually validated decal and muzzle pair (MR3/MRB) plus the structural Mesh2246/Mesh2816 pair. Body decal was dominant on bone overlap and bounds in both directions. Remaining desired-only silencer_panam_decal4038 has no remaining candidate; on reverse root comparison it and nine scope-related components remain unmatched. Additional iconic authored geometry is plausible, not evidence for automatic injection/removal.
- Nue/Tamayura: rail_01/rail_01 and rail_8304/rail_1657 supported by chunk pattern ([0,1] vs [0]) at identical cross-rail squared bounds distance 0.00150027403422 and equal shared bone counts. Same correspondence and evidence in both directions, scoped and unscoped. Body/child hypotheses retained. Remaining 5x2 (reverse 2x5) graph unresolved. No evaluated visibility or transplant compatibility proof.
- Masamune/Nowaki: same-resource Mesh1475/Mesh4323 anchor retained, base1_011315/base1_02 and Mesh7370/Mesh1876 supported by bone overlap and bounds in both directions. Residual 9x9 graph plus unmatched WorldWidget5783 on Masamune side. All eight predicted outcomes reproduced; extra scoped reverse rail test confirmed symmetry.
- Next: read-only correspondence-aware reconciliation planning; distinguish unsupported property/binding differences from unresolved correspondence, retain unmatched and unrelated occurrences, and reuse the existing property planner without altering application admission.

**Correspondence-aware reconciliation planning (CRP), 2026-12-28.** Worker-only projection combines exact pairs and CCR hypotheses through the existing property derivation and batch value validation. For cross-name pairs preserve original identity, placement and bindings; require equal local pose and compatible binding metadata, report retained differing references. Resource changes require the supported plain skinned class and observed unique original/desired catalogue names. Report unmatched/ambiguous, unsupported pairs and complete vs valid partial projection separately; no executable admission.

- Human-confirmed ten world projections (worker 728), all valid. Grad-to-Neon complete (11 exact/0 cross, two appearance changes); Grad-to-Panam partial (8/3, two resource and two appearance changes, one unsupported rigid child, unmatched 0/1); reverse Panam-to-Military (17/3, two resource and two appearance, rigid child and AppearanceProxyMesh binding unsupported, unmatched 10/0). Nue-to-Tamayura unscoped twice and scoped once (5/4, three resource and one appearance, one rigid child unsupported, unmatched 5/2); reverse unscoped and scoped (5/4, three resource, one rigid child unsupported, unmatched 2/5). Masamune-to-Nowaki and reverse (16/3, two resource and two appearance, rigid child and proxy binding unsupported, unmatched 10/9 and 9/10). All expected counts matched. 93 exact + 32 cross, 86 unchanged/27 proposed/12 unsupported (nine rigid replacements, three proxy binding differences); 36 proposed steps (23 resource, 13 appearance), 11 retained differing bindings, zero ambiguous, accepted=0 attempted=0. 141/141 path reads, 441/441 comparisons, no limit or request failure. Cancelled and wrong-slot commands did not deliver a selection; repeated unscoped projection stable, scope installation added nine preserved outside occurrences each direction. Session closed normally, flights drained.
- Grad forward proposed body appearance panam (occurrence 20), decal 4574579374953086221 (26), silencer 10960403972074090369 and explicit default (27). Reverse body/muzzle military1, original decal and muzzle paths. Rediscovers manually validated MRB resource pair plus body material. Extra Panam silencer decal remains untouched. Nue/Tamayura proposals include body and both independently corroborated rail resources; scope remains outside group. Masamune/Nowaki proposals include same-name magazine and cross-name body, each with selected appearance. No authored mask/enabled changes exercised; earlier manual adapter evidence remains separate.
- Next: explicitly admit the valid partial authored projection as one retained world batch, reuse native preflight, automatic progression and exact-witness restoration; test Grad first, without a donor/mapping or production intent/preview change.

**Correspondence-driven batch application (CBA), 2026-12-28.** Temporary `SkinShakerApplyCorrespondence(slot, partSlot, definition)` opts into the validated partial resource-bearing projection. Worker admission requires complete resource evidence, unambiguous groups and conflict-free refinement, not complete authored coverage. The native context rechecks relevance, world readiness, original baseline and exclusive mutation ownership; the immutable authored recipe enters the existing ResourceBatchExecution and ABR scheduler without donor capture or manually named mappings. Unsupported/unmatched occurrences and different bindings remain untouched. Existing read-only planning and production appearance intents remain unchanged.

- Human-confirmed all three tests. Material-only Military Grad barrel → neon1: request 3, complete projection, two appearance changes, zero resources; admitted=false, attempted=0, no write. Military → Panam request 4 and Panam root → military1 request 6: each valid partial projection, two resource and two appearance changes, no ambiguity. Forward 8 exact/3 cross, unmatched 0/1, one unsupported pair; reverse 17/3, unmatched 10/0, two unsupported pairs. Worker 752, native 360.
- Forward target 10119103 and reverse 10119106: two resource changes (decal 2352381362644171245 ↔ 4574579374953086221, muzzle 2464220224391066944 ↔ 10960403972074090369), body and muzzle appearances. Both apply 4 mutations/4 verified steps, three automatic advances (316/333 ms). Both restore 4 mutations/4 verified steps, five advances (533/566 ms, including final backing release). Forward restored original resource/shared appearance; reverse restored original resource/native fallback before explicit original appearance. Exact original resources and descriptors read back; retained=false, outstanding=false. 16 mutations total; no manual advances, no donor/mapping commands, no replay. User confirmed appearance applies. Normal shutdown, resource flights drained, no warning/error entries.
- Next: admit descriptor-only projections and distinguish a complete no-op from unsupported zero-change coverage. Reuse existing descriptor adapter and retained batch lifecycle, preserving asynchronous resource sequencing and explicit final verification; no production intent changes yet.

**Correspondence-driven descriptor application (CDA), 2026-12-28.** Extend the opt-in authored batch admission to descriptor-only changes and complete no-op projections (not incomplete zero-change plans). Rename the retained executor ComponentBatchExecution; descriptor-only writes reuse the synchronous descriptor adapter, capture exact weak item/component witnesses before writing, and schedule separate read-only applied/restored verification plus final backing release. Resource-bearing sequence and production selection stay unchanged.

- Human-confirmed five tests, worker 728/native 360. Military Grad barrel military1 request 3: complete 11 exact pairs, zero changes, admitted=false/noOp=true/attempted=0. Neon1 request 4: two appearances, no resource; both applied/restored exactly, one apply and two restore advances (115/233 ms). Scope neon3 request 26: one appearance, nine exact pairs, 38 outside; one/two advances (116/216 ms), restoration and backing release. Three earlier scope requests (5/11/17) failed at package definition lookup (DefinitionMissing) before admission; different providers. Panam request 33: four changes, valid partial projection, three/five advances (349/550 ms), exact CBA regression. Neon2 read-only request 34 and applied request 35: complete eleven exact pairs, two appearance changes and one authored mask, one/two advances (116/233 ms). All four applied/restored batches 20 mutations total, all verified descriptor steps, retained=false/outstanding=false after each restore, no warnings/errors; clean shutdown, flights drained.
- Neon2 occurrence 22 w_rifle_sniper__techtronika_grad__base1_6836 retained resource 16728943073573419778, default appearance and enabled=true; mask 18446744073709551615 → 18446744073709551613 (bit 1 cleared), exact full mask restored. Body/muzzle effective neon2, then military1. First authored mask through the common correspondence application without synthetic overrides.
- Short scope w_att__scope_short_06_01 occurrence 42 (provider 9219498060280857075, resource 121931447557850563): applied declared neon3 (1921553930327090946), effective default (16982411286042166782); declaredInCatalogue=false/effectiveCatalogueHandle=true at both initial and scheduled observations. Restore declared/effective default, catalogue handle valid. Descriptor success is not effective requested appearance success; native fallback can occur without a resource transition. Next: classify effective descriptor readback (exact, catalogue fallback, unavailable/inconsistent) in the retained executor and report separately from declared state, retaining existing mutation and restoration semantics.

**Descriptor fallback integration (DFI), 2026-12-28.** Report effective appearance observations independently of verified descriptor state in retained descriptor-only and resource-bearing batches. Count each changed occurrence once; exact requires the effective mesh path and catalogue member to match the declared name, native fallback requires that the declared name is absent and the effective handle belongs to the current mesh catalogue. Distinguish missing/unsupported evidence, inconsistent observations and disabled components. No new mutation, forced appearance, admission change or renderer-fence assumption.

- Human-confirmed three apply/restore controls, all through automatic progression (native thread 360). Military Grad barrel neon2: three exact observations each direction, three mutations/verified steps each (116/216 ms). Scope short_06 neon3: one verified descriptor mutation with native fallback (117 ms); occurrence 42 declared neon3/effective default, then restored declared/effective default (233 ms). Grad barrel panam: four mutations/verified steps over three exact occurrences each direction (332/550 ms). All six terminal results had zero unavailable, inconsistent or disabled observations; all three restores released backing, outstanding=false. 16 verified mutations total. User reported no visual inconsistencies; scope finish was difficult to distinguish, consistent with fallback. Clean shutdown, resource flights drained.
- Next: cross-name application validation (CAV) on Nue/Tamayura in both directions, with and without a scope. Compare projected supported changes, retained bindings and unmatched occurrences against verified application/restoration and visible geometry; do not force uncertain pairs or introduce a new executor.

**Cross-name application validation (CAV), 2026-12-28.** No new execution mechanism: exercise the DFI checkpoint on authored Nue/Tamayura barrel appearances, unscoped and scoped, with read-only live component lists.

- Human-confirmed four partial projections, requests 11/15/25/27 (worker 668/native 276). Each 5 exact/4 cross-name pairs, 3 proposed, 1 unsupported rigid child with retained differing binding, no ambiguity. Nue default → tamayura_2077: 4 mutations (3 resources, 1 appearance), unmatched 5/2, outside 24/33; reverse: 3 resources, unmatched 2/5, outside 22/31. Scope presence did not change the selected projection. Apply/restore durations 416/683, 317/433, 450/684, 333/450 ms. All eight results verified, 28 mutations total, 24 exact effective observations, no fallback/unavailable/inconsistent/disabled; all restores released backing. Clean shutdown, flights drained. Wrong-slot request rejected before mutation.
- Nue occurrences 33 and 35 (rail_01 and rail_8304) paired with Tamayura rail_01 and rail_1657 by bounds-tie-chunk-pattern (CCR); both resource substitutions and their reverse verified while leaving original names/bindings/visibleWithScope intact. User confirmed the old rail artifact was gone. Partial geometry remains: glow sights unchanged. Final CRP residual Nue current 28/29/31 (diode_back/front and sight), 36/37 (decals), desired 4/5 (7630 and diode_front). Reverse residual mirrored. The Tamayura front diode bounds distance squared to Nue rear/front diode/sight is 0.0532270/0.0207809/0.000367728 respectively, but ordered bones, rig count and selected materials differ. No new match justified by a name or distance alone.
- Next: residual correspondence evidence (RSE), including component decomposition and geometry/role evidence for remaining candidates, with no change to admission or execution.

**Residual correspondence evidence (RSE), 2026-12-28.** Read-only inspection of CCR residual graph on the worker, using existing resource comparisons: equal local pose bounds distance, center/extent distance, nondegenerate AABB intersection/union, original and remaining incident competition (options/comparable/nearer/tied), connected regions and isolated endpoints. No new resource request, correspondence or admission.

- Human-confirmed all seven controls (requests 3/4/6/23/25/34/37, worker 760). Grad barrel neon1 no residual; Grad barrel panam isolated desired 11 (silencer decal); Panam root military1 ten isolated current. Nue barrel default → tamayura_2077 and Tamayura → default: respectively 5×2 and 2×5 regions, all ten edges comparable, two reciprocal original and residual edges each direction, no isolated endpoints. Masamune root → nowaki_2077 and reverse: one 9×9 region, all 81 comparable, two reciprocal original and three reciprocal residual each; one isolated current/desired WorldWidget5783 respectively. Total 182 residual comparisons, no acceptance/write; existing CRP unchanged.
- Nue candidate 17 (sight → Tamayura diode_front) distance² 0.000367727859574, IoU 0.463930990324, shared bones 1/1/3; candidate 32 (decal_n012154 → Tamayura base1_7630, a decal) distance² 0.000969591579082, IoU 0.606219811016, bones 3/3/4. Both reciprocal against complete original competitors, matching chunk repetition, reverse mirrored. Different rigs/materials, so proximity is not equivalence. Masamune candidate 5 magazine distance² 0.000109663022444, IoU 0.726606383137, same ordered bone and rig counts, matching chunk repetition; candidate 55 diode_02 → base1_7170 reciprocal but IoU 0, differing bindings and chunk pattern; candidate 93 decals only reciprocal after elimination, IoU 0.257142347482. Do not promote the latter two on proximity alone.

**Offline template provenance investigation (2026-12-28).** User supplied WolvenKit 9.1.1 CR2W JSON exports (reported GameVersion 2310), not runtime extraction. Both Nue and Tamayura base1_01.ent came from content/basegame_4_gamedata.archive, Nue overall .app from content/basegame_3_nightcity.archive. Templates have 14/13 components; compiled chunks after entity header preserve authored name/type/CRUID order. All eight Nue definitions retain 12/14 exact name/type/CRUID template entries with equal mesh references, both Tamayura definitions retain 11/13. Only the two external components are absent in each; template Component external → Barrel and External2238 → Receiver. In the flattened .app the surviving skinned meshes already have parent and skinning redirected from Component to Barrel. Relative retained barrel order preserved despite different whole-appearance block order (Nue barrel then magazines, Tamayura magazines then barrel). Both original front diodes occupy index 7, whereas RSE favors Nue sight → Tamayura front diode: order and proximity are not authoritative semantic equivalence. Nue decals at .app indices 23/24 absent from its original barrel .ent; Tamayura decal base1_7630 is present in its template. Duplicate CRUID 1817209772483579904 shared by Magazine/MagazineReload. All ten .app authored and compiled type/name/id sequences match; baseEntity path zero, root preset Items.Preset_Nue_Default, all partsValues/Masks/Overrides empty and parentAppearance None.
- Two distinct C2dArray resources: base/weapons/weapon_parts.csv is a 14-row single parts-column role vocabulary, no paths; base/gameplay/factories/items/weapons/weapon_parts.csv is the previously sampled 41-row name/path/preload table (predominantly melee, no Nue/Tamayura part templates). No evidence of expansion-order behavior, nor authoritative runtime references to original firearm templates. Do not infer direct entityTemplatePath flats, reconstruct authoring history, hardcode paths or add a new catalogue for vocabulary. Defer native TPE absent authoritative template references; continue using the flattened .app, existing resolved graph and bindings.
- Next: RCR read-only provisional tier, using original reciprocal uniqueness, positive AABB overlap, equal local pose, corroborated parent/skinning relationships, shared bones and matching selected chunk repetition. Retain all CCR hypotheses and original incident competition; do not promote elimination-only matches, force surplus pairing or change execution admission. Geometric evidence is provisional, not semantic proof.

**Residual correspondence refinement (RCR), 2026-12-28.** Provisional support requires original and residual reciprocal uniqueness, positive AABB overlap at equal local pose, corroborated parent/skinning links, shared bones and matching selected chunk repetition. Retains CCR and its competition; no new resource flights, projection changes or executable admission.

- Human-confirmed eight distinct world cases plus a repeated Masamune forward comparison (requests 3/4/6/12/18/30/33/35/38, worker 768). Grad neon1 0 residual support, remaining 0/0; Grad panam 0, 0/1; Panam military1 root 0, 10/0. Nue → Tamayura two supported, remaining 3/0; reverse two, 0/3. Masamune → Nowaki one, 9/8 (repeat identical); reverse one, 8/9. All CCR retained; CRP unchanged, accepted=0 throughout, no warnings/errors, clean shutdown and flights drained.
- Nue sight ↔ Tamayura diode_front (IoU 0.463930990324) and Nue decal_n012154 ↔ Tamayura base1_7630 (0.606219811016) supported in both directions. Masamune mag_stdr_010606 ↔ Nowaki mag_stdr_034 (0.726606383137), default ↔ old, both bound to MagazineReload. Reciprocal diode_02/base1_7170 rejected by overlap, binding and chunk gates (one candidate, three failed gates); elimination-only decal candidate remains unsupported. These geometric/binding hypotheses are not visual equivalence proofs.
- Extra Achilles default → xmod2 root, request 38: complete projection 32 exact/0 cross, 30 unchanged, two appearance-only steps (receiver rcv1_011171 and barrel base1_010215), 11 outside; no residuals. Wrong slot rejected, cancelled Masamune command resubmitted. No iconic/expansion exception needed.
- Next: RCP read-only projection of supported disjoint residual pairs using the same property planner; preserve existing executable admission until projected changes are verified. No forced surplus pairing, suppression or injection.

**Residual correspondence planning (RCP), 2026-12-28.** One worker residual inspection feeds the existing property planner for read-only projection; exact/CCR pairs retained, only supported disjoint residual edges added. Log pair provenance and keep ExperimentalPartialBatch on the CCR-only path pending application validation. No new resource flights, matching rules, component creation or suppression.

- Human-confirmed eight valid projections across two sessions (requests 5/6/8/17/19 on worker 728; 12/14/16 on worker 752). Grad neon1 11 exact/0 cross, two appearance steps, complete; Grad panam 8/3, four steps, unmatched 0/1; Panam military1 root 17/3, four steps, unmatched 10/0. Nue → Tamayura 5/6 (two residual), five resource and one appearance step, unmatched 3/0; reverse 5/6 (two residual), five resources, unmatched 0/3. Masamune → Nowaki and reverse 16/4 (one residual), three resources and three appearances each, unmatched 9/8 and 8/9. Achilles xmod2 32/0, two appearances, complete. All predictions matched; 35 projected steps (20 resource, 15 appearance), zero ambiguity, zero new retained differing bindings, accepted=0 attempted=0. No warnings/errors; both sessions closed with resource flights drained. Wrong-slot/unresolved request rejected before projection.
- Nue occurrences 31 and 36 target paths 1873362287731342721 (diode_front) and 15560205341666656701 (base1_7630); reverse 26 and 27 target 9309095804160366923 (decal) and 4190274355834999465 (sight). Masamune occurrence 17 targets 15192357690640665461 and old (1877909893089886326); reverse occurrence 27 targets 16037336796813549826 and default (16982411286042166782). All six residual pairs proposed with retainedDifferentBindings=false; no mask/enabled changes. Existing unsupported pairs and surplus occurrences retained. Geometry/visual equivalence still untested.
- Next: RCA admits the same validated residual projection into the existing ExperimentalPartialBatch path, preserving catalogue, ambiguity, conflict, identity and lifecycle checks; verify automatic application/restoration and DFI effective observations. No additional executor or production intent change.

**Residual correspondence application (RCA), 2026-12-28.** Both planning and experimental admission consume the same RCP projection. Require residual group evidence and reject malformed/overlapping correspondence indices; all existing catalogue, conflict, identity and lifecycle checks remain. No executor, binding or production intent change.

- Human-confirmed all seven applied batches (requests 11/13/23/25/37/38/45, worker 728). Nue → Tamayura 6 steps/5 effective exact each direction; reverse 5 steps/5 exact applied, original assembly expired before explicit restore (ALE weak-expired, no write, backing released). Masamune ↔ Nowaki 6 steps/3 exact each direction. Grad neon1 2/2; Grad panam 4/3; Achilles xmod2 2/2. Total 31 applied + 26 restored verified mutations; 41 exact terminal observations, no fallback/unavailable/inconsistent/disabled. All six explicit restores released backing; outstanding batch correctly blocked a conflicting selection; invalid definition rejected. No warnings/errors, clean shutdown and flights drained.
- Visual observation: Nue retains a diode when changed to Tamayura; reverse misses a Nue diode. The projection preserves Nue diode_back, diode_front and decal_d012730 (or does not create them in reverse). The supported sight ↔ Tamayura diode_front swap itself verifies. Original hologram-like sights remain in Masamune/Nowaki both directions; unresolved diode/light, rigid child and WorldWidget5783 structures are evidence of potential composition differences, not proof of their renderer roles. Do not equate exact descriptor readback with visual equivalence.
- Next: UCC read-only classification of post-projection unmatched/ambiguous occurrences, distinguish original candidates from remaining alternatives, record descriptor class/ownership/visibility and declared name-link dependencies including outside the selected group. No inferred suppression, injection, new pair or execution admission.

**Unmatched component classification (UCC), 2026-12-28.** Temporary read-only classification of post-RCP unmatched/ambiguous occurrences, separating absent original candidates, consumed alternatives and unresolved competition. Record descriptor class, ownership, enabled/mask and declared name references across the observed current assembly or selected desired definition. No new resource loads, pairs, admission or writes.

- Human-confirmed all eight comparisons across two sessions (workers 740/744). Grad neon1 and Achilles xmod2: no unmatched. Grad panam: one desired consumed skinned leaf. Panam military1 root: three current non-mesh no-candidate occurrences and seven consumed skinned meshes. Nue → Tamayura: three consumed current skinned leaves, reverse three desired. Masamune → Nowaki: one current non-mesh no-candidate and eight unresolved skinned on each side, reverse mirrored. Total 51 directional endpoints: five no-original, 14 consumed, 32 unresolved; 46 skinned, five non-mesh; no ambiguous/unavailable or outside referrers. Seven referenced endpoints and 12 declared reference records. All 35 RCP projected steps unchanged; no writes, warnings/errors, both shutdowns drained.
- Panam unmatched Scope animated component has six skinned descendants by declared parent/skinning name, two of which have WorldWidget children; separate silencer decal is a leaf. Nue's three unmatched meshes (diode_back, diode_front, decal_d012730) share Barrel but have no declared referrers. Masamune WorldWidget5783 refers to unmatched base1_1666; Nowaki skinned base1_7170 refers to unmatched base1_6208. Different child classes, not proof of correspondence. Name reference evidence is not verified runtime dependency or authority to remove/create a component.
- Next: CSC read-only classification of connected unmatched regions and declared subtrees, retaining attachment boundaries, non-tree and ambiguous links. No suppression, injection, new correspondence or executable admission.

**Component subtree classification (CSC), 2026-12-29.** Temporary read-only partition of UCC endpoints into declared name-link regions, retaining both sides of boundary links, self/duplicate targets and ambiguity. A single internal root and tree topology do not imply runtime detachability; a shared external anchor does not merge separate leaves. No new resource loads, correspondence, suppression, injection or admission.

- Human-confirmed all eight predicted comparisons plus Knife and Katana (requests 5/8/10/19/21/32/34/36/46/49, worker 720). 56 endpoints in 44 regions: 39 singleton, five trees, zero complex; 12 internal and 41 matched boundary links, zero incoming, unrepresented or outside-group links. Panam root military1: nine-member Scope tree (six meshes, two widgets), separate silencer decal; Nue/Tamayura three singleton leaves on surplus side; Masamune/Nowaki one two-member branch each direction, with different child classes. Both material-only controls have no residual. All 38 projected steps unchanged (22 resource, 16 appearance), no writes, warnings/errors; clean shutdown, flights drained.
- Knife military → tw3 (request 46): four exact and two cross pairs; skinned grip proposed resource change, rigid Mesh5015 → Mesh0628 unsupported fields. Four current singleton no-candidate components: fx_knife (effect spawner), fx_slots (slot), AppearanceProxyMesh (other mesh, bound to matched Grip), AppearanceVisualController (visual controller). No declared referrers does not demonstrate absence of other engine dependencies.
- Katana Witcher_Katana → 02_takemura (request 49): ten exact and two cross pairs, two proposed steps (grip resource and appearance), rigid Mesh3854 → Mesh2553 unsupported resource class. One desired consumed singleton decal grip1_02_decal_01 bound to matched Grip. 28 root appearance definitions; inspected mesh catalogue tags empty. No melee-specific logic or name exceptions.
- Next: ACD read-only composition delta distinguishing supported property and resource changes, unsupported paired requirements, independent visual leaves, visual or mixed subtrees, auxiliary/other components, unresolved competition and boundary limitations. No executable topology change or implied runtime removal/creation authority.

**Authored composition delta (ACD), 2026-12-29.** Temporary read-only aggregation of RCP paired requirements and UCC/CSC regions. Separate property-only/resource-bearing/unsupported/binding-only pairs, visual/auxiliary/mixed region content and competing or uncertain evidence; count each projected step and unmatched endpoint once. Accounting is not authored completeness or executable admission. No new native calls, resource flights, pairing or writes.

- Human-confirmed all eleven predictions (requests 3/4/5/7/16/18/29/31/33/42/44, worker 744). All accounted=true. Grad military1 self-control complete, zero steps; Neon and Achilles complete, two appearance steps each. Eight incomplete projections unchanged from CSC. Six property-only and 22 resource-bearing pairs (38 steps: 22 resource, 16 appearance), 11 unsupported pairs (seven resource class, four fields), no binding-only pairs. All unsupported pairs differ in placement descriptor, eight also in resource; placement includes binding identity and does not imply physical offset. 35 visual singleton regions, two visual trees, four auxiliary singleton regions, three mixed trees; 30 directional competing regions (Masamune/Nowaki), zero uncertain or boundary limitation regions in declared graph. No writes, warnings/errors; clean shutdown, flights drained. Static analysis no own-code findings.
- Next: Native Composition Capability Inspection (NCI): read-only reflected declarations and signatures on verified Running context, including rigid and skinned resource calls, binding/placement, component/appearance lifecycle and authored resource classes. Presence/signature is not proof of safe invocation; no mutation or admission change.

**Native composition capability inspection (NCI), 2026-12-29.**
- Human-confirmed startup on native thread 360: 27/27 targets, 41 distinct classes including ancestry, 558 methods, 221 properties, no missing declarations or truncation, invoked=0/attempted=0. Both entMeshComponent and entSkinnedMeshComponent resolve the same compatible inherited entIComponent ChangeResource signature (redResourceReferenceScriptToken, optional Bool) -> Bool. Both expose reflected meshResource (handle:CMesh, nonserializable, declaring class unavailable); its live value and effective meaning remain unverified for rigid mesh. Reflection presence alone is not safe invocation evidence.
- entEntity exposes GetComponents, FindComponentByName/Type, AddComponent, PrefetchAppearanceChange, ScheduleAppearanceChange, GetCurrentAppearanceName and GetTemplatePath. No RemoveComponent declaration in the inspected types; this does not establish absence of other internal removal mechanisms. Assembly-time injection remains a candidate (E44/E45); the hypothesis that the engine builds its composition from a prepared structure rather than removing individual live components is unconfirmed. E05 disappearance after generic item appearance change is not proof of any resource-release hangup; the user's proposed release-wait explanation remains speculative.
- Military Grad barrel -> Panam, request 3, worker 732: 39 live occurrences, 28 preserved outside, exact/cross 8/3, four steps (two appearance/two resource), one unsupported rigid child, one unmatched desired visual leaf, accounted=true/complete=false; no ambiguity or writes. Seven paths loaded and compared, clean shutdown, flights drained. Build, 59 host tests and static analysis passed (external SDK warnings suppressed).
- Next RRI: read-only live reflected resource observation for naturally attached rigid and skinned meshes, catalogue and descriptor cross-check, skinned typed-handle control. Do not expand mutation admission, infer effective appearance solely from catalogue membership or invoke entity composition methods.

**Rigid mesh resource inspection (RRI), 2026-12-29.**
- Human-confirmed eight world inspections, native thread 360: Military Grad 10119104 (3 rigid/13 skinned/0 other), Panam 10119107 (3/13/1), Nue 10119217 (2/13/0), Tamayura 10119220 (1/9/0), Masamune 10119232 (2/11/1), Nowaki 10119234 (2/11/1), Knife 10119252 (1/1/1), Katana 10119317 (1/1/1). All 87 plain meshes observed, 87 declared/loaded path matches, 87 declared appearances in loaded catalogue, 72/72 typed skinned pointer matches and effective appearance names/handles in catalogue, zero disagreements, null catalogue entries or disabled meshes. All 15 rigid catalogues had only default; this is specimen evidence, not a global rigid mesh rule. Five entAppearanceProxyMeshComponent occurrences intentionally excluded (unsupported class), not failed handle reads.
- Military Mesh2246 resource 11320056360742553901 and Panam Mesh2816 resource 17396918980243768878 both observed, enabled/default, singleton catalogue. The reflected meshResource property reads loaded handles on tested exact classes; no independent rigid effective appearance handle or renderer proof. No mutation, warning/error or shutdown issue; flights drained. Local package, formatting, 59 host tests and static analysis passed (external SDK warnings suppressed).
- RRA remains a candidate for isolated reversible rigid resource replacement via the existing verified batch lifecycle. Before expanding write admission, investigate Native Assembly Resolution (NAR): targeted public RTTI declaration inspection of item factory, item data, preview, entity and composition types. E-D37–96 already proved visual-only preset assembly without owned item data, but not a headless resolved composition or arbitrary fitted attachment preservation. User-supplied suggested resolver names and synthetic item/appearance calls are hypotheses; no item generation, spawning, hidden calls, TweakDB writes or expansion-order assumptions.

**Native assembly resolution (NAR), 2026-12-29.**
- Human-confirmed read-only startup census on native thread 360: 46 targets (42 resolved), 68 distinct classes including ancestry, 862 methods, 292 properties, 30809/30809 native types and 8070/8070 global functions scanned, seven matching globals, no truncation or missing declarations, invoked=0/attempted=0. Missing requested names: gameItemPreviewManager, entAppearanceProxy, entEntitySystem, gameGameInstance; ScriptGameInstance resolves. User independently reports the first three absent in NativeDB. No claim about historical versions or unreflected native implementation.
- gameItemFactorySystem, gameIItemFactorySystem, gameItemFactorySystemPool and gamePreviewItemData declare no reflected methods/properties. gameItemData exposes item and part access, but no demonstrated synthetic composition constructor. gameuiItemPreviewGameController PreviewItem(ItemID, Bool forceCreate) returns void; its script overload and wardrobe puppet setup are UI operations, not a headless composition result. No supported no-entity composer established. Prior E-D37–96 visual-only preview evidence remains distinct from an arbitrary fitted item dry-run.
- Confirmed ScriptGameInstance GetUIObjectsLoaderSystem accessor returning handle:gameuiIUIObjectsLoaderSystem; related loader listeners and concrete SDK loader merit focused declaration inspection. The reflected visual-tag/appearance-name and entity-template default-appearance preset resources are declarative candidates, not demonstrated runtime weapon mappings. No invocation, resource catalogue scan or fabricated item.
- RRI regression: 17 and 16 observed meshes (3 rigid each), all 33 path/catalogue matches and 27 typed skinned controls. Grad barrel panam ACD still accounted=true/complete=false, 8 exact/3 cross pairs, four planned steps (two appearance/two resource), one unsupported rigid pair and one desired visual leaf, 28 outside occurrences. No writes, warnings/errors; clean shutdown, flights drained. Build, 59 host tests and static analysis passed (external SDK warnings suppressed).
- Next: Preview Loader Inspection (PLI), focused public RTTI declarations for loader/listener, preview request/result and nested preset mapping types; do not invoke getters, spawn previews or expand write admission. If no supported resolution boundary emerges, return to isolated reversible RRA rather than guessing engine internals.

**Preview loader inspection (PLI), 2026-12-29.**
- Human-confirmed startup on native thread 340: 41/41 targets (24 named, 17 native-name discoveries), 51 distinct classes, 318 methods, 146 properties, 30809/30809 native types and 8070/8070 globals scanned, six global matches. No direct loader declaration references, missing declarations, truncation or invocation. Both gameuiIUIObjectsLoaderSystem and concrete gameuiUIObjectsLoaderSystem and all four inspected listener types declare zero methods/properties; gameIGameSystem likewise. Getter exists, but no exposed loader-specific request/result or headless assembly operation. Controller PreviewItem(ItemID, Bool) -> Void, ClearPreview and camera operations; notification helpers return UI data/token, not resolved components. Absence of reflected interface is not absence of native implementation.
- Verified nested preset schemas: entityPathHash (Uint64) keys visual tags-to-appearance names, appearance-to-tags (also entityRigPathHash, commonVisualTags), default appearance and appearance/color-variant mappings. No loaded preset contents, weapon applicability or seed algorithm established. User's wardrobe analogy is useful for storing selection intent, not proof of weapon composition support. No speculative invocation, decompilation or catalogue scan.
- User clarified the NAR 17 vs 16 mesh observation was Neon Grad versus Military Grad, not two identical specimens. PLI Military Grad RRI: 3 rigid/13 skinned, all 16 paths/catalogue matches and 13 typed controls; ACD barrel panam request 3 still 8 exact/3 cross, four steps (2 appearance/2 resource), one unsupported rigid child, one desired visual leaf, 28 outside, accounted=true/complete=false. No writes, warnings/errors; clean shutdown, flights drained. Package, 59 host tests, formatting and static analysis passed (external SDK warnings suppressed).
- Next RRA: explicit isolated plain rigid resource trial using live donor and target, checked loaded meshResource handle, same declared appearance/mask, exact baseline and weak assembly/component witness; reuse automatic resource progression and restoration. Leave authored correspondence admission unchanged. Differing parent bindings are retained for the diagnostic, not treated as equivalent, and catalogue membership is not effective appearance/rendering proof.

**Rigid resource application (RRA), 2026-12-29.**
- Human-confirmed native thread 360: Panam donor Mesh2816 (weapon 10119103, resource 17396918980243768878) -> Military Mesh2246 (weapon 10119100, resource 11320056360742553901), one resource mutation verified in 117 ms, and one restoration verified/released in 234 ms (including final check). Reverse donor/target applied in 117 ms, one mutation verified; session ended before explicit reverse restoration. ALE released backing with restorationUnverified=true, attempted=0, no outstanding state; clean shutdown, flights drained. Three verified mutations in total.
- Both directions showed declared path changing immediately while the loaded handle still referenced the original mesh, then verified the desired loaded path on the next observation. Declared default appearance, full mask, enabled state and exact assembly/occurrence descriptors preserved; original handle retained and verified on restoration. Effective appearance unavailable (not an inconsistency); no separate renderer/placement confirmation supplied. No warnings/errors; package, 59 host tests, formatting and static analysis passed (external SDK warnings suppressed).
- RRA is an explicit single-resource diagnostic, requiring exact plain rigid type, same-template live donor/target, matching singleton catalogues, equal declared appearance/mask/local pose and binding metadata (parent identity retained, not rewritten). Existing skinned application and automatic lifetime machinery reused. No authored rigid admission yet.
- Next RRP: project resource-only rigid pairs through the same correspondence planner using already collected owned resource catalogue evidence and existing pairing/binding checks. Read-only inspection may include them; ExperimentalPartialBatch must continue rejecting rigid resource substitutions pending mixed-batch validation. Keep unsupported/unmatched components and authored completeness explicit. Stale mod selections should be revalidated against current authoritative resources; distinguish missing from temporarily unavailable, preserving user intent rather than replaying obsolete mutations.

**Rigid resource planning (RRP), 2026-12-29.** The existing correspondence projection admits plain rigid resource-only pairs in Inspect mode, retaining target identity/bindings and requiring compatible local pose/binding metadata, unique desired mesh occurrence, unchanged descriptor values and singleton non-null source/target catalogues selecting the same appearance. ExperimentalPartialBatch remains skinned-only for resource changes.

- Human-confirmed five valid world projections (requests 3/6/8/14/20, worker 752): Grad neon1 2 appearance steps, complete, rigid 0/0/0; Grad panam 5 steps (2 appearance/3 resource), rigid 1/1/0, unmatched 0/1; Panam military1 root 5 (2/3), rigid 1/1/0, unmatched 10/0; Military Knife tw3 root 1 resource, rigid 1/0/1, unmatched 4/0; Witcher Katana 02_takemura root 3 (1/2), rigid 1/1/0, unmatched 0/1. All predicted counts matched; 16 steps total (7 appearance/9 resource), no ambiguity, ACD accounted=true throughout, no writes. No warnings/errors, clean shutdown and resource flights drained.
- Grad rigid Mesh2246 <-> Mesh2816 and Katana Mesh3854 -> Mesh2553 proposed with retained differing parent reference names, compatible metadata/local pose and singleton catalogues. Knife Mesh5015 -> Mesh0628 rejected by local pose mismatch; desired catalogue also has two appearances. Prior partial skinned Knife application looked acceptable to the user; this rejection is a conservative evidence limitation, not proof of engine impossibility. Revisit transforms and authored selection later without weapon exceptions.
- Package, 59 host tests, formatting and static analysis passed on the tested RRP build (external SDK warnings suppressed). Next RBA: share reversible resource batch lifecycle for mixed skinned/rigid resource steps; retain exact baseline, per-class native verification and automatic restoration, unchanged production admission. No forced unmatched pairing or creation.

**Rigid batch application (RBA), 2026-12-29.** Authored correspondence uses the same RRP gates in inspection and experimental application. The explicit batch opt-in admits plain rigid resource-only steps alongside skinned resource and descriptor steps; per-occurrence exact class dispatch, original/desired handle witnesses, sequential asynchronous progression and reverse restoration share the established executor. Isolated RRA remains single-step; production admission is unchanged.

- Human-confirmed five application/restoration round trips (requests 3/4/6/15/17, worker 748, native 336). Grad neon1 2/2; Grad panam 5/5; Panam military1 root 5/5; Witcher Katana 02_takemura 3/3; Military Knife tw3 1/1. 32 verified mutations total (18 resource/14 appearance, six rigid resource changes); all three mixed batches proposed exactly one rigid resource per direction, Knife rejected its rigid pair and retained the one skinned step. All restorations released backing, outstanding=false. No fallback/inconsistent/disabled effective observations; one unavailable rigid effective appearance per mixed direction. No warnings/errors, clean shutdown and flights drained.
- Grad Mesh2246 resource 11320056360742553901 -> 17396918980243768878: declared resource changed while loaded handle remained original at 23:51:09.265; loaded target verified at 23:51:09.382, then descriptor stage verified; reverse and restoration also verified. Katana generalized without weapon exceptions. This verifies resource and descriptor state, not independent rigid renderer appearance or whole authored visual equivalence. Prior run with RRP binary gave 30 verified legacy steps and rejected rigid resource class; corrected RBA binary confirmed all predictions.
- User compiled the RBA source patch after cloud toolchain loss; local diff/patch integrity checked, no new host tests added or local build/static-analysis claims. Next ATR: read-only local position/quaternion and binding differences for existing supported pair hypotheses (including unsupported mutation pairs). Preserve exact authored/live evidence, distinguish local pose from binding metadata, no transform writes or new admission.

**Authored transform reconciliation (ATR), 2026-12-30.**
- Human-confirmed read-only requests 3/4/5/6/8/21/23, worker 732. Five distinct cases retain RRP changes 2/5/5/1/3 and rigid admission 0/1/1/0/1. Exact/cross pair coverage 11/0, 8/3, 17/3, 4/2, 10/2. Of 60 pairs, 54 have comparable local positions and rotations; all rotations and all 11 comparable rigid visual scales match. Six pairs lack placement on both sides, none one-sided. Parent differences 0/2/3/1/1; skinning differences 0/1/1/0/0. Repeated Grad projections consistent. No writes or acceptance.
- Mesh2246 <-> Mesh2816 and Mesh3854 -> Mesh2553 have matching zero local positions, identity quaternions and unit visual scales; parent names differ. Knife Mesh5015 -> Mesh0628 differs only in local position bits [0,0,0] -> [0,0,1311] among comparable pose/scale fields. Both exact entMeshComponent, default appearance, full mask, enabled; CCC parentReference=candidate-pair, parentMetadataEqual=true, zero children on both sides. Rigid resource remains unsupported, not an admission change. This supports a local placement experiment, not yet equivalence in world space.
- Reverse Panam root exact-name AppearanceProxyMesh has parent MagazineReload -> root despite matching local pose/scale; unsupported, no mutation. Follow up separately with proxy semantics and lifecycle inspection, not generic reparenting.
- ATR scale is diagnostic only (excluded from existing descriptor equality); skinned scale not established. Raw quaternion equality not rotational equivalence. Human ran the source build; cloud full native build unavailable.
- Next LTA: isolate an authored local-position change on an explicitly selected rigid visual leaf, preserving resource, appearance, mask, scale, rotation and bindings; verify descriptor readback and restore with the existing lifecycle safeguards. No authored batch admission changes, no proxy mutation; rendered transform propagation separately observed.

**Local transform application (LTA), 2026-12-30.** The owner watched both Knife trials and saw no change in mesh position. Live local descriptor changes and restoration are verified. Renderer propagation remains unresolved.

- Grad Mesh2816 → Mesh2246 rejected before submission (status 10, zero attempts, no outstanding trial). Equal position shares this rejection with other placement checks. Donor discarded.
- World requests 16 and 17, native thread 360. Military Mesh5015 occurrence 18 moved through local Z bits 0 → 1311 → 0. TW3 Mesh0628 occurrence 15 followed 1311 → 0 → 1311. X and Y stayed zero. Both retained the target resource, declared default appearance, full mask and enabled state. Effective appearance unavailable.
- Each direction verified one application and one restoration mutation via SetLocalPosition, four total. Both restorations released backing. The shared refreshed counter includes the setter. World samples include weapon motion. No planner admission change.

**Appearance proxy inspection (API), 2026-12-30.** Eleven read-only samples on native thread 360. Six had one proxy and one visual controller each, five had neither. All six proxies were enabled, hard-bound and full-mask with a single default appearance. Declared path, loaded mesh path and loaded controller meshProxy path agreed in each sample. All six cookedAppearanceData paths were zero. Shutdown drained resource flights.

- Panam Grad (requests 3/4) retained MagazineReload and the same 16 dependencies across world, preview and world again, including six scope entries. Both assemblies had 17 meshes including the proxy.
- Military Grad (6/7) had neither component in both world samples (39 components, 16 meshes). Preview with matching record and seed had both (57 components, 26 meshes), source military1, parent root and nine dependencies. Both Grad variants used proxy path 10094986496341345144. This corroborates the ATR authored parent difference without establishing a Military world proxy.
- Military Knife (14/15) had both in world and preview, parent Grip, path 3712701412809252672 and two dependencies (grip and Mesh5015) among three meshes. Boar Carver (17/18) had neither across world, preview and world again. The same proxy and controller CRUIDs recur across Grad and Knife.
- RTTI exposes LoadAppearanceDependencies(opt Bool) on the controller. No invocation. Dependency counts alone cannot establish membership, rendering or correspondence. Compare component name, mesh path and appearance against live occurrences by source group before using these relationships. No change to mutation admission.

**Existing evidence relevant to visual controller dependencies.**

- IronFixer already reads `appearanceAppearanceDefinition` as `RED4ext::appearance::AppearanceDefinition`. AppearanceCatalogue reads name, parent and tags. AppearancePackage selects the definition by provider and name and copies its compiledData asynchronously. The pinned SDK also exposes proxyMesh, proxyMeshAppearance, cookedDataPathOverride, resolvedDependencies and looseDependencies. API sampled the live controller only. Compare those definition fields separately from controller tuples.
- The legacy WeaponLifecycleRecorder used the inferred result of `evt.GetEntityBuilder().GetTemplate()` during Entity/Extract. A temporary Redscript type check against the local Codeware bundle confirmed `ref<EntityBuilderTemplateWrapper>`, GetComponents() and GetEntity(). In [E21](weapon-appearance-evidence.md#e21--live-observer-validation-world-hand-switch-and-secondary-assembly), 10 template components plus a later placeholder and 46 extracted group occurrences matched 57 reassembled component names with multiplicity. The secondary entity's owner was unresolved. This supports checking template contributions separately from appearance groups. It provides no identity join to the API preview or evidence of a headless resolver.

**[Temporary] Visual controller dependencies (VCD), 2026-12-30.**

The 13:13–13:18 native session contains 20 read-only inspections. Pair world and preview by record and seed, keeping entity IDs and flags separate. Counts below are per inspection. A dash means no controller.

| Weapon | World rows | Preview rows | Preview rows matching twice | Uncovered preview meshes |
| --- | ---: | ---: | ---: | ---: |
| Military Grad | — | 9 | 9 | 7 |
| Panam Grad | 16 | 16 | 0 | 0 |
| Military Knife | 2 | 2 | 0 | 0 |
| Boar Carver | — | — | 0 | 2 |
| Nowaki / Masamune (each) | 13 | 13 | 0 | 0 |
| Nue | — | 15 | 15 | 0 |
| Tamayura | — | 10 | 10 | 0 |

- Including repeat world samples, 106 of 140 controller rows matched one non-proxy mesh by name, declared path and mesh appearance. The other 34 matched two enabled occurrences each. No missing or repeated controller tuples. In every row exactly one match carried the weapon catalogue provider stamp. This distinguishes occurrences in this sample. Rendering and ownership remain open.
- Military Grad, Nue and Tamayura retained all 16, 15 and 10 world meshes respectively in preview by name, class, declared path, appearance, enabled state and source stamp. Preview added 9, 15 and 10 non-proxy meshes. The second match in each pair carried a part provider stamp. Grad's seven uncovered meshes were all pimp2 scope components.
- The sampled proxy-bearing definitions included the proxy path in resolvedDependencies and no controller mesh paths. The two proxy paths recur across weapon families. All inspected definitions had empty looseDependencies and zero part mask, value and override counts, no proxy appearance and no cooked override.
- Military Knife and Boar Carver share a catalogue. Military had a proxy and controller. Boar Carver's tw3 definition had zero proxy path and two resolved paths matching its live meshes. World 10119318, preview 10119327 and world again each logged all 17 occurrences and four definitions. Both CET and native counts were zero for attached proxies and controllers. No evidence of dropped rows or a shared controller. These reads cannot exclude an external reference.
- EntityBuilderTemplateWrapper produced 23 nonzero entity reports with the same ten non-mesh components and 54 zero-ID empty reports. For 13 entity IDs matched to live inspections all ten names/classes were present with multiplicity. All sampled weapons used the same template path. A path alone cannot identify an extraction.
- Next EAC compares template, main and custom appearance groups at Entity/Extract with live VCD rows by entity and template, preserving duplicates and missing stamps. No change to mutation admission.

**[Temporary] Extracted appearance composition (EAC), 2026-12-30.**

The 13:50–13:55 session yielded 22 live inspections and 94 complete Entity/Extract reports. The 24 nonzero-ID reports contained ten template components each. The 70 zero-ID reports each contained one custom group and no template components. No main appearance was present. All 920 component stamps were zero/None at extraction. The wrappers supplied 22 distinct provider/definition pairs. Only 13 inspected entity IDs matched a template report. Custom group correspondence is by content, with no instance identity inferred from timing.

All 52 live stamped groups matched the corresponding extracted group as multisets of name, class, mesh path, mesh appearance and enabled state. The ten template descriptors and one additional live entPlaceholderComponent per inspection account for the remainder of all 720 live occurrences. All seven world → preview → world runs returned identical world VCD payloads.

| Weapon | World → preview components | World Receiver group | Preview weapon group | Duplicated meshes by Base / Magazine / Magazine Reload |
| --- | ---: | ---: | ---: | ---: |
| Military Grad | 39 → 57 | 2 | 20 | 6 / 2 / 1 |
| Nue | 38 → 62 | 5 | 29 | 9 / 3 / 3 |
| Tamayura | 33 → 52 | 5 | 24 | 6 / 2 / 2 |

- In these three previews the weapon provider group took the place of the mesh-free Receiver group. The other stamped groups persisted, including Grad's separate scope. This accounts for all 34 double matches. Which occurrences render and what selects the replacement remain open.
- Panam Grad kept its 30-component weapon group. The shared knife provider yielded four military extractions with ten components including the proxy and controller, and four tw3 extractions with six components and neither. Boar Carver remained identical on both sides of Military Knife. No evidence of controller sharing, truncation or dropped groups.
- Next RWC compares installed slot and record aliases with authored part types and passive native packages. Keep exact live keys separate from candidate counterparts. No changes to application or rendering.

**[Temporary] Receiver and weapon composition (RWC), 2026-12-30.**

The 16:56–17:01 session produced 26 native inspections including two initial Panam reads and eight complete world → preview → world trips. All configured slot reads succeeded. All 56 stamped group comparisons (21 distinct provider/definition keys) matched all 661 occurrences by name, class, enabled state, declared mesh path and mesh appearance with multiplicity. One incomplete group per sample was skipped. This validates passive native extraction for those observed keys only. Placement, other properties and rendering remain untested.

- Each preview changed exactly one installed part record to the weapon's own record. The configured base and preset slot lists stayed identical. The slot was Receiver for Military Grad, Panam Grad, Nue, Tamayura, Nowaki and Masamune, and Grip for Military Knife and Boar Carver. The alias lookup then gave the root and that installed occurrence the same provider. All eight final world reports matched the initial world reports.
- Only Military Grad, Nue and Tamayura also exchanged a stamped Receiver group for the weapon group. The other five already had a weapon group in both contexts. Logical substitution alone cannot determine visual composition. Nue and Tamayura shared the same world Receiver record and weapon provider despite distinct root records and definition names.
- Session ended with the EAC watch armed, resource flights drained and clean shutdown. Next DMR isolates each side of one exact duplicate pair in preview, restoring between observations. Human visual confirmation is needed even when descriptor changes verify.

**[Temporary] Duplicate mesh rendering (DMR and DMR2), 2026-12-30.**

Inventory preview exposed 0 eligible pairs for Panam Grad, 9 for Military Grad, 15 for Nue and 10 for Tamayura. Each pair matched one controller dependency across the weapon and an installed provider. In the complete DMR run, disabling either side of the selected body pair alone produced no obvious visual change on any of the three weapons. All six disables, delayed checks and restorations verified. An earlier Grad session ended before the part restore could be verified.

Military Grad preview 10119202, same record and seed as DMR. Both DMR2 trials verified again while held and restored the original descriptors and visible weapon.

| Disabled occurrences | Screenshot | Observed result |
| --- | --- | --- |
| Both sides of six barrel-group pairs (12) | 18:29:16 | Body, barrel, muzzle and weapon-shaped shadow on the torso disappeared. |
| Both sides of the body pair (2) | 18:30:33 | Body and barrel disappeared. Muzzle and shadow remained. |

Either Grad body occurrence alone sufficed for visible geometry in these trials. This supports coordinating changes across both peers. Simultaneous rendering, substitution and the shadow source remain unresolved. Attachments stayed fixed, so these runs cannot establish why puppet previews sometimes fail to update after an attachment swap.

Next DMR3 compares a coordinated Neon finish on both Grad body and muzzle pairs against the original Military preview.

**[Temporary] Coordinated preview finish (DMR3), 2026-12-30.**

Military Grad preview 10119203 (57 components, 26 meshes). At 18:53:53 the body (20/38) and muzzle brake (27/45) changed from military1 to neon1 across weapon and installed barrel providers. The 18:54:04 screenshot and player observation showed clean green geometry without the prior visible overlap. At 18:54:30 all four declared and effective appearances matched neon1 exactly. Restore at 18:55:26 verified all four military1 handles, the 18:55:29 screenshot showed the original finish and the final status had no outstanding trial.

Coordinating both sides sufficed here without changing resources, proxy or controller. The run did not isolate the cause of the earlier overlap. Next DMR4 checks whether other families support coordinated finishes on their actual loaded meshes.

**[Temporary] Cross-weapon preview finishes (DMR4), 2026-12-30.**

Four inventory trials verified 10 changes and 10 restorations, all with exact effective handles. Panam Grad had zero eligible pairs. Military Grad repeated the four-occurrence neon1 control. Nue changed both body occurrences from default to neon1 and Tamayura from default to old. Screenshots showed green Grad, turquoise Nue and visible wear on Tamayura, followed by the original finishes.

- The same Nue record and seed went from 62 components / 31 meshes / 4 installed parts to 83 / 43 / 6 with optic and suppressor. Both previews exposed the same eight body alternatives and both changed and restored cleanly. The attachments remained visible. A Grad command against the attached Nue was rejected with zero attempts.
- The player reports that closing and reopening inventory or switching weapons in inventory and switching back corrects stale attachment geometry. DMR4 tested settled assemblies. It did not capture a stale transition or establish its cause. Next ACO compares live attachment records, mesh occurrences, effective finishes and controller dependencies across these transitions without writes.

**[Temporary] Attachment change observation (ACO), 2026-12-30.**

Seven inventory snapshots of Nue record 103941575327, seed 2608668328. Scope removal at 19:33:18 removed slot 91724734610 (record 115322316561, seed 100063352) from the player's item. At +16 and +33 seconds the player had five parts but preview 10119196 still had six, including that scope and all nine enabled scope meshes. Both stale captures matched. There was no screenshot during removal.

After closing and reopening inventory, preview 10119199 had five parts, 67 components and 35 meshes, down from 84 and 44. The world weapon also changed during that interval. Later installation and replacement of two instances of the same scope record coincided with new equipment notifications. Both owners already had six parts before the inventory switch. Switching away and back replaced preview 10119205 with 10119208 and preserved the scoped appearance. All 15 controller dependency rows stayed identical across the seven samples.

Treat each owner and entity as an independent observation. A player part event alone cannot establish preview freshness. No direction of authority, caching purpose or vanilla bug cause was established. The player reports both workarounds correct stale geometry. No further vanilla bug investigation planned.

**[Temporary] Preview geometry projection (PGP), 2026-12-30.** Seven read-only requests independently projected the barrel and weapon definitions for controller-backed duplicates. All 54 observations agreed on current placement, skinning and mask. No conflicting or unsupported peer projections, read errors or limits. Group totals include components outside those peers.

| Preview → definition | Changed / unchanged / missing pairs | Resource swaps per side |
| --- | --- | --- |
| Military Grad → neon1 | 2 / 4 / 0 | 0 |
| Military Grad → panam | 4 / 2 / 0 | 3 |
| Nue → tamayura_2077 or tamayura_default, each twice | 6 / 0 / 3 | 6 |
| Tamayura → default | 6 / 0 / 0 | 6 |

- Both Nue previews (75 and 62 components) projected the same six resource mappings across both variants. The reverse projected their exact inverses. Nue sight mapped to Tamayura front diode. Nue front and rear diodes and decal_d012730 remained unmatched.
- Panam lacked a source for the silencer decal and the weapon group also lacked sources for the scope tree. Every geometry run flagged unsupported fields on the weapon proxy outside the peer comparison. Agreement establishes neither complete composition nor safe writes.
- Defer coordinated resource writes. Next ATS investigates whether a queued selection can substitute an authored group during natural assembly, with re-equipping as a fallback. Check item identity, callback order and supported mutation interfaces first.

**[Temporary] Assembly-time substitution (ATS1–5), 2026-12-30.** Read-only Grad traces. Can a queued item choice identify its own custom group at Entity/Extract?

- ATS1–3 separated template extraction, Assemble, Initialize, Attach and Reassemble. Initialize supplied the weapon reference before a valid ItemID or item data. Entity lookup on the verified update thread could miss the weapon until Attach. Some assemblies reached Reassemble before Attach.
- ATS4 retained a weak reference from Initialize and promoted it only on the verified update thread. In two of 21 fresh assemblies, this yielded matching item data before both Attach and first custom extraction while entity lookup still failed. In two other assemblies the first successful sample came after the last custom extraction. A missed sample cannot date the engine's assignment.
- ATS5 matched all 101 custom groups across 21 fresh assemblies by component object tokens and names within each Initialize-to-first-Reassemble interval. All 820 components had zero owner, appearance path and appearance name at Extract. At first Reassemble all 820 matched the receiving weapon and the extracted provider and definition. Entity appearance and visual tags stayed empty. Some definitions carried tags, which describe the selection without identifying its recipient.
- Marks 376–385 interleaved preview 10119235 and world 10119236. Thread 432 handled the preview's full group, the world's magazine and the preview's scope. World Attach came at 433. Neither thread nor callback order identifies the recipient. Tokens can recur after destruction. The retrospective match cannot route a write at Extract.
- All ten military1 previews had a 20-component weapon group including 16 names repeated across the separate magazine, reload and base groups, plus Receiver, AnimationController1721, proxy and controller. The observed world counterpart used a two-component receiver group instead. This accounts for 18 extra preview entries before any mod write. Rendering of both copies remains unproven.

Stop inferring ownership at anonymous Extract. Next ATS6 checks whether an upstream appearance or equipment request carries the owner, item instance and selection together before assembly begins.

**[Temporary] Scripted choices and deferred reads (ATS6–7), 2026-12-30.**

ATS6 saw 46 choices on 11 threads outside the verified update. Each of 16 fresh Grad assemblies had a matching scripted choice before template extraction. ATS7 queued weak owners and exact IDs. All 46 reads succeeded on thread 360. For all 16 fresh assemblies a matching read finished 26–44 ms before first custom extraction and matched the eventual ItemData token. This is observed timing only. All six deferred BeforeInstall reads already saw the replacement scope.

The preview's Receiver slot contained the weapon preset in all 10 reads. All 36 world reads contained the separate receiver record. This predicts the differing group structure without inspecting live geometry. The same sniper scope provider yielded panam and pimp2 on different instances.

**Empty selectors and possible overrides.** All 46 ATS7 reads returned `Item_Record.AppearanceName() = None`, `TransactionSystem.GetItemAppearance(owner, item) = None` and an empty `GetVisualTagsByItemID(item, owner)`. Authored `VisualTags()` were populated and matched the full weapon definition tags in all nine fresh previews. Treat `transactionTags` as gameplay/visibility data given its use in clothing rules. Keep it separate from authored record and definition tags. Whether `transactionAppearance` exposes an explicit per-item override remains open. Compare it before, during and after a known override with a second instance as control. Keep the static record selector separate.

**[Temporary] Provider and definition prediction (ATS8), 2026-12-31.**

The ATS8 trace captured 655 marks. Of 58 scripted choices, 56 deferred reads succeeded. Two early preview reads failed owner validation before the first inventory open. The successful reads again had empty transaction tags and no record or transaction appearance name.

- Component identity after Reassemble attributed 95 custom extraction groups to 19 fresh Grad assemblies. For 17 assemblies a matching intent read finished 25–31 ms before first custom extraction. The other two were unscored. Retrospective attribution still leaves anonymous worker extractions unbound at decision time.
- Across those 85 groups, cached providers matched 79/79 by multiplicity, including the world/preview Receiver difference. Three newly encountered scopes were cold in both contexts. All 79 warm slots abstained on definition, giving **zero exact predictions**.
- Warm Military and Neon root reads each found two tag matches. The trace omitted the tied names. The sampled instances consistently yielded `military1` and `neon2` respectively. The same scope record yielded `panam` and `pimp2` with different scope and parent instances. This cannot isolate seed effects. Two warm Panam root reads found a unique candidate but had no fresh assembly to score.

The timing measures lead time only. Repeated transaction reads, per-part script/native calls and catalogue scans cost verified update time even with asynchronous logging. Profile before considering production use.

**Deferred ATS9.** If needed, look for a public selector and log ordered candidate names with direct/inherited tags. Compare separately owned copies of one preset across fresh rebuilds, repeating exact IDs and varying parent and scope independently. Check against actual definitions without inventing a seed formula. Resolving ties would still leave extraction ownership open.

**Native cosmetic identity (W1/W2).**

Local REDscript declarations expose optional `appearanceItem` separately from gameplay `itemID` on both TransactionSystem calls. The earlier live donor trials [E29–31](weapon-appearance-evidence.md#e29--changeitemappearancebyitemid-with-same-record-candidate-donor) did not test these construction inputs.

- **W1, read only.** Verify runtime signatures and supported observation boundaries. Calibrate with normal clothing, Wardrobe apply/clear and especially replacing real clothing under an active override. The clothing helper passes a visual item to `AddItemToSlot`. Verify optional argument presence directly. The decompiled fourth argument looks positional but the native fourth parameter is priority and `appearanceItem` is tenth.
- In `EquipmentSystemPlayerData.EquipItem`, hand slots skip that helper. The script calls `OnItemAddedToEquipmentSlot(owner, itemID)` separately. Trace this notification independently of draw (`DrawItem` → `SetSlotActiveItem`), scope reinstall and inventory preview. Compare cached redraw with genuine teardown/re-equip. Correlate by exact owner-scoped IDs and entity evidence. Record whether each call precedes fresh assembly and whether supported interception preserves omitted arguments. Missing script observations cannot exclude native-only paths.
- **W2, pending review.** Only if W1 finds a controllable pre-assembly call, change just `appearanceItem` once for an exact owned Grad. Compare absent, self, visibly distinct same-record and distinct-record owned donors on separate fresh builds. Verify populated provider/definition groups, target identity, parts, independent scope, gameplay state and clean unarmed restoration. Evaluate world and preview independently. Stop on side effects or unsupported forwarding.

If native selection consumes the donor, the engine could choose context-specific providers and variants without per-slot prediction. Weapon support and coverage of separate attachment rebuilds remain unproven.

**[Temporary] W1 static check and trace scope, 2026-12-31.** In the local dependency baseline, REDscript CLI 0.5.32 bytecode shows six omitted arguments after the real ItemID in the clothing override branch, then the visual ItemID at position 10 and omitted cache flag. All four scripted calls to `OnItemAddedToEquipmentSlot` omit both optional arguments. The ordinary inventory paperdoll add omits all eight optionals. The W1 build preserved argument instructions at all 51 script call sites for those two methods after accounting for renumbered locals. This establishes local call shapes only.

Direct REDscript wrappers for both native methods failed signature resolution. W1 logs live declarations on arm and brackets scripted calls. `ScriptAddEnter/Exit` encloses the clothing helper and can contain a `VisualReturn`. In ordinary EquipItem the notification falls between `SlotDataExit` and the subsequent cyberware category check, possibly after removal of another item. Require matching thread, item and surrounding flow. The category check alone is ambiguous. Draw can queue an EquipStart event. Initial puppet population and later paperdoll changes are separate paths. In the local OnEquipmentChanged code, `ShouldSlotBeHidden` identifies the normal preview add branch.

W1 shares ATS sequencing and deferred owner validation, skips forecasts and caps the watch at 4096 marks. Script return values describe only the wrapped method.

**W1 runtime, 2026-12-31.** One complete watch in `dist/logs/w1/SkinShaker.log` captured 922 marks, 14 fresh Grad-family assemblies and 62 attributable custom groups. RTTI confirmed optional 16-byte `appearanceItem` at positions 10 and 4 respectively.

- Clothing control on Legs, thread 440, marks 243–245. The helper received shorts, returned a distinct outfit trousers ID from the nested visual lookup and succeeded. Preview intent 247 used those trousers with preview flags. Clearing the outfit returned preview intent to the shorts at 330. With the same preview ItemData token, the trousers went from `GetItemAppearance = None` at 180 to `l1_pants_02_old_03_&Male` at 247 with unchanged tags. Both deferred world reads of the shorts still returned None. This does not establish override storage. All 47 weapon reads returned None and empty transaction tags.
- All ten fresh previews had matching preview intent and the normal add branch. Intent 913 reused the prior data token without the branch or a new assembly. No initial puppet-ready callback was captured.
- Final Military re-equip had ActiveSlot 846, preview intent/add 849–850, then equipment notification brackets 854–855. Preview and world template extracts 856–857 ran on different threads. World 10119683 had reassembled by 02:20:28.144 and attached at 02:20:31.052. The preview request already preceded the notification bracket. Timing alone cannot establish what triggered either build.
- The other fresh world builds comprised one more bracketed equip and two scope replacements. Both scope changes (AfterInstall 648/720) led to fresh world Initialize 656/728 before preview intent 669/741, without new equipment notification brackets. An equip-only solution would need to survive those rebuilds.

**W1b, read only.** Check whether supported observers see the actual transaction calls, including the clothing donor, and whether omitted optionals remain distinguishable. Use the clothing control to calibrate each observer. Keep W2 gated on separately validated forwarding and owner review.

**[Temporary] W1b observer experiment.** RED4ext.SDK `f9b8e142` exposes an opaque context for `ITransactionSystem::AddItemToSlot`. Its general hook API needs a target address and the script handler lookup in `CBaseFunction` is private. No supported typed interceptor identified here. W1's scripted clothing helper is skipped for weapon hands. Replacing the enclosing equipment or paperdoll method would duplicate vanilla logic.

The separate `SkinShakerW1b` CET diagnostic observes both transaction methods before and after, with the scripted slot debug overload as a control. `BridgeCheck` tests only transport. Compare `ScriptSlot` with SlotDataExit and inspect the actual donor inside the clothing helper before interpreting a weapon miss. The [CET observer implementation](https://github.com/maximegmd/CyberEngineTweaks/blob/master/src/scripting/FunctionOverride.cpp) converts declared parameters to Lua values and can evaluate native argument expressions again when calling the original. The after callback receives the original arguments. It does not expose the method result. Measure call coverage only, outside performance runs. A zero donor or false flag cannot prove omission. No forwarding or substitution attempted.

**W1b results.** CET saw all six observed preview right-hand adds and the clothing donor. Add callbacks exposed all eleven positions, including false booleans and empty item values. That leaves omission ambiguous. Two world scope rebuilds still lacked equipment notifications.

**[Temporary] W1c.** On demand, check the settled preview weapon and send its actual owner, slot and item to inert native methods matching AddItemToSlot. Route 0 is direct, 1 forwards all arguments through CET, 2 forwards only the required three for a known short call. Direct and full each run with priority omitted then explicit false. Compare every logged field and return. Local defaults are diagnostic sentinels, unrelated to engine defaults. A null weak handle alone cannot distinguish omission. This tests argument transport only. Live transactions stay observed and W2 remains gated.

**W1c results.** Both Grad runs returned 17, including after the scope change. Direct priority was true then false. Full forwarding returned false twice and replaced the other nonzero defaults with zero values. Short forwarding retained the omitted defaults. Receiver, owner, slot and exact target survived. This rejects general CET forwarding. It says nothing about the actual engine defaults.

**[Temporary] W1d.** Compare native instance registration indices at RTTI post-registration and on W1 arm. The public SDK exposes GetRegIndex but keeps GetHandler private. ITransactionSystem::AddItemToSlot accepts an opaque context. No target address or supported argument substitution follows from the indices. Compare the public virtual GetItemInSlot read against the script handle on the same receiver, with an omitted and explicit false control. Code 3 means both handles matched. Check supplied and sentinel separately.

Match W1d frames by watch and mark. Script marks sample the original script callback chain. CET observations sample the new call into SkinShakerWardrobeCall, which may have no original ancestry. These are separate observations. Neither samples the original native handler frame. The trace copies up to ten function names per sample and resolves them on the verified update. No live detour.

**W1d results.** Six SDK reads matched the preview weapon across three Grad entities. IsCurrentParamSet returned false for both omitted and explicit false while the sentinel distinguished them. All 49 ancestry samples reached root. Script callers separated OnEquipmentChanged from OnItemDisplayHoverOver. All nine CET bridge samples rooted at $Lua. Both observed registrations changed indices by arm time while the unobserved control retained its index.

**[Temporary] W1e.** [CET ApplyOverride](https://github.com/maximegmd/CyberEngineTweaks/blob/master/src/scripting/FunctionOverride.cpp#L572-L640) creates a trampoline method and swaps function contents. The pinned SDK provides CClassFunction::Create and a [hook API](https://github.com/WopsS/RED4ext.SDK/blob/master/include/RED4ext/Api/v1/Hooking.hpp) for a known target. No public lookup of an existing instance handler from GetRegIndex was found. W1e hooks only a plugin-owned native callback through its own address. The game transaction methods have no SkinShaker CET observers in this run.

Compare route 0 (direct), 1 (owned detour) and 2 (CET observation only). Each should return 1, 2, 6 for omitted, explicit false and false with the preview ItemID supplied again as a diagnostic donor. Match each detourEntry to its route 1 original by receiver, frame and mark order. Frame tokens may repeat between calls. Check caller paths, target fields, three detour entries, and three CET callbacks per side. Code 7 alone cannot confirm observer registration or ancestry. Success would validate unchanged forwarding for a known handler only. No live substitutions or RTTI object swaps.

**W1e results.** Both runs returned 7 with three detour entries each. All routes returned 1, 2, 6 twice. All six detour entries matched their original receiver and frame, and all 24 ancestry samples rooted at SkinShakerCheckDispatch on thread 360. Only the CET-observed registration changed index. This validated unchanged forwarding for an owned callback on the update thread.

**[Temporary] W1f.** The psiberx SDK at d08e82f2 names the patch fields but still keeps GetHandler private. With native qualifiers the local redscript 0.5.32 compiler explicitly rejects wrapping both native transaction methods. Compare patch metadata on those methods, owned controls and already wrapped scripted equipment methods. Do not follow original pointers or modify registrations.

The first three resolved preview deliveries per launch trigger a C++ and REDscript comparison. A script call to each inert method exercises omitted priority, false, and false with a matching diagnostic item. A separate control uses public ExecuteFunction with three explicit arguments on each owned method outside the detour. The summary mask awards 1 and 2 for the two script sequences, 4 and 8 for the two reflected calls. With hook=true and scriptResult=15, detourCalls=4 and viaRTTI=1 indicate re-entry. Counts 3 and 0 warrant investigating why the fourth call missed the detour. A fresh call does not preserve the old frame by design. No game transaction hooks or writes. The earlier W1b–W1e Lua module is retired.

**W1f results.** Three Military Grad preview deliveries covered the initial entity, its replacement after a scope change and reuse on reopening inventory. All three returned 15 with four detour calls, one via RTTI. All 24 target checks matched. Script calls retained their caller and returned 1, 2 and 6. Fresh reflected calls returned 6 at a new root. None of the eight sampled methods reported patch metadata, even the scripted controls with compiled wrappers. The transaction registration indices stayed stable across the samples.

**Decision.** Retire the dispatch probes and return to the upstream SDK. Caller identity can distinguish some script paths, but gives us neither transparent forwarding nor evidence that a weapon consumes the Wardrobe donor. W1f did not change a live transaction.

**W2 question.** Does a weapon resolve an appearance from a different item during equipment? First check whether the inventory puppet retains the exact donor after a natural switch to a different finish from the same provider. A player inventory match alone cannot authorize a preview request. A later substitution needs an independently verified request path and a fresh assembly with the target identity intact. Earlier post-assembly changes (E29/E31) do not answer this question.

### W2a–W2b • Slot identities and Wardrobe controls

**[Temporary] W2a.** On ten reads the right-hand entity agreed with the mounted weapon. The active ID sometimes pointed at Military while Neon was drawn, so the first world donor check rejected a valid specimen. Both preview swaps labelled "different" had an empty active ID and an appearance ID equal to the mounted weapon. Counting only pairs of populated active and appearance IDs also missed the outfit change.

**[Temporary] W2b.** Eleven paired reads used GetAttachedItems, the object's GetItemID and a fresh right-hand assembly. Each owner was sampled independently in sequence. World Neon stayed available through GetItemData/GetID after drawing Military and holstering. Preview Neon became unavailable while Military was selected and resolved again when Neon returned. Every exact Grad transaction appearance was None despite populated mesh finishes.

The world weapon appearance ID was empty. In preview it matched the mounted weapon. Active and previous IDs survived holstering without a right-hand object. Spawning was empty at every settled right-hand read. These fields alone cannot establish refresh timing or prove a donor was consumed.

**Outfit control, reads 4–5.** Five world garments kept their entity and physical item IDs while their transaction appearances changed. Each acquired a distinct cosmetic ID. Four cosmetic IDs were unavailable through world GetItemData throughout reads 5–11. The fifth resolved with appearance None. This establishes persistence after the change, leaving availability at application time open. Preview replaced the five objects with the cosmetic items. Their exact preview IDs resolved and the displaced items were unavailable.

**Scopes.** Military appeared to refresh immediately, Neon stayed stale. The logged preview component rows were unchanged across both swaps (46 on reads 6–7 and 47 on 10–11). Military's replacement entity and new scope provider were already present after inventory closed on read 8, before reopening. The swaps used different replacement parts. No general refresh rule follows.

**Next.** Trace vanilla in-place application and removal on occupied garment slots. Compare the physical target, donor lookup and target appearance at the call boundary with settled snapshots. Keep the opaque native ChangeItemAppearance arguments untouched. A garment result alone cannot establish weapon support.

### W2c • Occupied garment round trip

Seven reads included inventory reentry before disabling Slot1. The five donor IDs exactly matched saved outfit entries. Head resolved on the world owner. Both torso items, legs and feet lacked world item data before, during and after activation. All six ChangeAppearanceToItem entries (feet twice) ran on thread 432. Each enclosed a slot-zero return for the original garment. The verified thread 360 repeated the lookup 17–21 ms later with the same availability. No synchronous donor lookup was possible on the callback thread. Transient native materialization remains open.

Vanilla ChangeAppearanceToItem uses ChangeItemAppearanceByItemID(owner, equipped, visual) for occupied slots. Five world entities kept their physical IDs while appearanceItemID went from empty to donor to self. Face kept its entity, switched to empty_appearance_default and also ended at self. Preview replaced the garments. Closing and reopening inventory preserved the override. Reset event samples still showed outfit appearances before the later scripted reset pass. The original transaction appearances returned by read 6 and persisted through read 7.

Initial empty and restored self can describe the same visible finish. A warmup cache is one hypothesis to revisit across loading screens. These observations establish neither cache behavior nor support for weapon donors.

**[Temporary] W2d.** Compare a drawn world weapon with itself, then a different owned finish on the same template, then itself again. Compare slot identity separately from transaction appearance, installed parts and live components. A void invocation only establishes dispatch. Self is an experimental restoration request. Use a disposable save.

**W2d results.** Two sessions reproduced the same transition on the drawn world Military Grad. The right-hand appearanceItemID went from empty to the exact Military instance after self, then to the exact Neon instance after ChangeItemAppearanceByItemID. The physical ID and entity stayed Military within each session. The first run rejected an early restore and a repeated apply. The last donor observation was 64.8 seconds after dispatch. The second run completed restoration to self, leaving the original empty field unequal.

All 14 Military snapshots had the same five installed parts and 39 component rows (18 military1, 10 pimp2 and 11 unstamped by name). Entity and transaction appearance stayed None. No visible change was reported. This establishes slot assignment. It leaves open whether any later assembly consumes that ID. A switch may reattach an existing populated weapon, and a slot ID may be lost before construction.

**Next.** Follow one assignment through holster, redraw, inventory, switching and scope replacement. Separate slot persistence from assembly identity and finish selection. Never reapply during observation or attribute an anonymous extraction to a particular weapon by timing alone.

### W2e–W2h • Slot lifetime and preview construction

**[Temporary] W2e and W2e-bis.** The world Neon assignment was empty by the first holstered read. Redraw reused the populated Military entity. Its preview had already initialized about 23 seconds before inventory opened. In the scope-first repeat, opening inventory preserved the world donor while preview showed Military. Replacing the scope unequipped both hands and rebuilt both entities while inventory was open. The next world read had no donor. Neither run established the exact clearing call or a reconstruction that consumed Neon.

**W2f and untouched W2g.** Short bursts of paired reads on the verified update thread bracket each owner independently with ATS sequence marks. Both scope swaps first showed an empty world appearance field while Military was still spawning. The world active ID stayed Military through all 64 and 66 samples respectively, even with Panam mounted. Use the mounted object's identity. In W2g both preview switches populated spawning, active and appearance with the incoming preview ID before the observed Extract (marks 178–179 then 180 and 285–286 then 287). This ordering varies with sampling.

**W2h.** Both runs in `dist/logs/w2h` recorded the same CET call counts. Four preview right-hand adds per run carried a preview physical ID and an empty converted donor. Five of six removals targeted that hand. One world equipment notification followed a genuine re-equip. No clear-attachment or change-slot call was observed. CET cannot distinguish omitted arguments from converted defaults or exclude native bypasses.

- In the second re-equip, preview add 954–955 preceded world OnItemAddedToEquipmentSlot 969–970, then preview and world Extract 980–981. The world weapon reassembled about 19 seconds before attaching. Inventory close triggered preview ResetItemAppearance 1088–1089 on the existing entity. All 52 logged preview component rows matched across reads 9–10.
- CreatePreviewItemID has no owner parameter. At marks 950–952 the world ID preceded a matching preview intent with preview flags. The observer saw inputs only. An owner-independent ID conversion could let Wardrobe name a visual donor independently of puppet inventory. W2b found displaced preview Neon unavailable. ID construction, item availability and visual consumption remain separate questions.

**Next, W2i.** On the inventory puppet only, compare a fresh Military add with an explicit self donor and then an owned Neon preview ID. Preserve the physical item and other defaults, check fresh entities, parts, scope and extracted definitions, and record donor availability. Leave world equipment registration untouched.

### W2i–W2n • Selecting the inventory weapon

**[Temporary] Grad controls.** W2i and the repeat did not establish a successful Neon add after the self control. W2j separated removal and addition across a verified vacancy. Both fresh previews showed Military. W2k supplied the owned Neon copy first and verified the preview lookup. Military still appeared in both runs. Supplying an appearance item alongside a physical Military preview ID was insufficient in these trials.

**W2l–W2m.** The inventory paperdoll calls GetVisualItemInSlot before CreatePreviewItemID. The getter can also run during unequip. W2m substituted the exact world Neon ID once inside the synchronous right-hand equip callback. Vanilla added the converted Neon preview ID as the physical item with an empty appearance item. The hidden puppet had Neon before inventory opened. Its four non-root parts matched the donor, including a different instance of the same scope record. The original world Grad remained Military. Normal re-equipping restored the preview. High-frequency GetActiveItem tracing exhausted the mark budget after restoration and was removed.

**W2n, Nue.** The neon2 and default bodies shared a component name but had different live providers. The scoped pistol's neon1 came from the optic. Provider equality was dropped only for the whole-item preview experiment. Reads 1, 3–5 and 6–7 in `dist/logs/w2n` showed the following.

- World entity 10119633 kept all six installed identities and all 49 logged component rows. All 18 selected stat queries matched across reads for both entity and item, including the 16 available detailed modifier lists per source. Zoom stayed 1.91 versus 1.51 on the bare donor. No firing test.
- Preview changed from six parts to four and back to six. Both scope and muzzle disappeared. HasScope tracked the installed scope. The three non-root Neon parts matched the donor exactly. Reversion restored all 73 logged target component rows. The preview root counter changed on rebuild.
- Marks 312–322 placed the substitution before conversion. World flags were 0, preview flags 1. The puppet resolved its own item. Its item and entity stats both referenced the preview EntityID with seven detail entries versus 201 on the world target. The trace did not distinguish reuse from a fresh inventory copy.

**Open risk and W3.** A world replacement could change the gameplay weapon. A copied record alone does not establish installed instance state. Giving even temporary items could trigger acquisition, iconic or quest logic. Observe the Quest tag as a potential exclusion signal. Its absence cannot establish safety. ScheduleAppearanceChange was discovered by reflection only. E25 used ChangeItemAppearanceByName. First trace natural world selection, ownership, equipment notifications, mounted identity, attachments and stats without substituting, cloning or granting items.

### W3–W3b • World weapon identity and equipment registration

**[Temporary] W3, natural draws.** In `dist/logs/w3` watch 2, all five right-hand draws carried the same physical ItemID within each draw through SetSlotActiveItem, the state machine's GetSlotActiveItem, EquipStart.SetItemID, SetRightHandItemParam and HandleWeaponEquip. Of 21 observed weapon GetVisualItemInSlot calls, ten came from diagnostic reads and eleven from the inventory paperdoll (six equip, five unequip). No independent world call was observed. Native paths can bypass these observers.

- The new Neon Nue had a generated GimletEye scope and a different seed from W2n. It shared the Default Nue's live body provider. The preset record alone did not identify the composition.
- At read 10 the wheel still reported Default while the hand and mounted entity agreed on Neon. The transaction slot's active ID stayed Military Grad across 197 world samples. After loading the new save in W3b, it matched the initially drawn Default Nue and stayed there across 210 samples, including Neon draws. A value retained from loading is plausible. Verify the mounted object and exact item per owner and hand.
- All three populated slots, including Panam's Grad, reported Quest=false. Creating Neon during setup triggered an inventory addition. Equipment removal and re-registration during watch 2 produced no observed inventory addition or removal. Quest is insufficient for detecting iconics. Acquisition side effects remain untested.

**[Temporary] W3b, registration control.** In `dist/logs/w3b` watch 3, CET forwarded OnItemAddedToEquipmentSlot for the same physical Neon through the same wrapper twice. Both returned true. The control forwarded an empty appearance item (179–180). The one-shot supplied the owned Default world ID (840–842). CET reconstructs optional arguments, so the control covers that forwarding path.

| Registration | World entity | First Extract | First Reassemble | Mounted body |
|---|---|---|---|---|
| Control | 10120506 | 183 | 261 | neon2 |
| Default donor | 10120523 | 848 | 923 | neon2 |

The second entity reassembled before Attach at 1056. Against control read 2, reads 5–8 matched all 40 logged component rows, five installed identities including GimletEye, and 36 sampled entity/item stat rows including available modifiers. The world slot appearance ID stayed empty. Even with fresh construction, this argument produced no observable cosmetic change on this pair. No direct EquipStart substitution was attempted.

**Next review.** Preserve the gameplay item. Compare [legacy preview acquisition](native-preview-donor.md) with authored resources and DMR finish changes. Separate obtaining a look from applying and restoring it on an identified destination. Review reusable donor data, availability before inventory opens, and complete body changes that retain attachments. Test the design against two simultaneous hands with identical records and different seeds. Defer parallel inventories and global Initialize or anonymous Extract writes while ownership, cost and side effects remain unresolved.

### [Temporary] AXL1–3 • World Grad via a named template entry

Scoped Military Grad, record 112383679730, seed 2212566548. Each test submitted one
unowned visual ID through ChangeItemAppearanceByItemID. ArchiveXL 1.29.0.
The stock root (13036079894144937951) exposed default=default, zero appearances,
zero includes and a schema with no observed tags. The stock Grad provider and
all five mounted providers (including the scope) listed military1 and neon1.
Both sampled definitions exposed zero partsValues and partsOverrides.

| Trial | Request and mapping | Observed extraction and reassembly |
|---|---|---|
| AXL1-A, twice | Explicit neon1 on stock root | Empty template, no main group, 39 → 11 components, no meshes |
| AXL2 | if_grad_neon on private root 7540315838554808698 | Verified private entry, but builder and resource paths both stock. 39 → 11 again |
| AXL3 | if_grad_neon on stock root during Resource/Load | Main group from Grad.app 18409553461461911675, neon1, 20 components. 39 → 31, visibly green |

AXL2 factory loading was submitted twice. Alias resolution was never confirmed.
AXL3 left a separate control copy empty. The shared mapping applies for the whole
resource lifetime, potentially affecting unrelated weapons. Stop only ends observation.
This is experimental, with no demonstrated safe restoration or loot isolation.

AXL3 retained world entity 10119535 and the physical ID through reassembly.
Compared by name, all 29 non-scope components remained, the ten pimp2 scope
components disappeared and AppearanceProxyMesh plus AppearanceVisualController
appeared. Matching names do not prove object reuse. No settled read was taken,
so installed parts and post-change stats remain unverified.

**Timing.** All three first submissions and callbacks logged at 00:51:13.648.
Only the root was ready on return. The ArchiveXL control copy and stock Grad
provider completed asynchronously. All three pinned repeat requests returned
ready and logged callbacks at 00:51:28.792. Each interval fell within one
millisecond timestamp bucket. No cold disk latency or isolated copy cost was
measured. Dispatch at 00:51:43.988 reached Extract at .996 (+8 ms) and
Reassemble at 00:51:44.004 (+16 ms). Rendering completion was not timed.

Evidence in local dist/logs/axl1/stock, axl1_1, axl2 and axl3. The checkpoint
contains the AXL3 probe and its two configuration files. Next compare the
assembled body with a composition retaining the target scope, including the
settled item, attachment IDs, sampled modifiers and visible scope behavior.

**[Temporary] Scoped world Grad at extraction (AXL4–AXL6d, 2027-01-01).**

AXL6d produced a green Neon Grad with the original scope visibly mounted in the
correct place. The player confirmed placement. ADS, reticle operation and
restoration still need independent checks. Codeware 1.23.1, ArchiveXL 1.29.0.
Local evidence lives under `dist/logs/axl4/` through `dist/logs/axl6d/`.

| Trial | What changed and what we observed |
|---|---|
| AXL4/b/c | Scope comparison failed (-33), then defined-handle validation failed (-36). On the same ready buffers Codeware LoadAsync yielded 0/20 body and 0/10 scope objects, direct Load yielded 20/20 and 10/10. Cause unresolved. |
| AXL4d/e | Hang during second check. Truncated trace cannot establish whether package Save ran. Staged read-only decoding and verification succeeded. All ten decoded components matched the mounted scope on checked fields, with no body/scope name or CRUID collisions. |
| AXL5 | Appended the ten detached components to the main group at Entity/Extract. All survived reassembly. Green body, misplaced scope. Scope components acquired Grad/neon1 origin stamps while retaining their mesh finishes. Capture the source before substitution. |
| AXL6/b | Expanded inspection hung at start. Reusing the existing native snapshot showed all 33 original placement descriptors unchanged despite misalignment. Scope parent Barrel, enabled hard binding, slot None, zero local translation and identity rotation on both. CET temporarily stalled on another run and recovered. The successful second check took 683 µs inside the request. Stall location unknown. |
| AXL6c | Only Scope differed among six animation rows. Its rig and graph paths matched the original, but both tokens were absent. Control binding to Barrel was unchanged. |
| AXL6d | Enabled imports only for the injected scope. Both tokens were loaded and all six animation rows matched. Correct placement without manual offsets. No stalls in c or d. |

**Working path.** The probe maps `if_axl6_scoped` on the shared stock weapon root
to Grad.app `neon1` during Resource/Load. IronFixer decodes ready buffers on
the verified update thread. Codeware Load takes skipPostLoad then skipImports.
Body inspection uses `true, true`. Scope injection uses `true, false`.
SkinShaker publishes the detached scope once for the current watch, then requests
the unowned visual ID. The matching anonymous extraction checks the template,
alias, provider, definition, group count and collisions before appending via
`EntityBuilderAppearanceWrapper.AddComponent`. No package rewrite or private
Grad.app copy. The alias identifies the request but does not prove ownership.

**AXL6d evidence.** Entity 10119539 retained Military Grad 112383679730/2212566548,
all five installed parts and scope 118105819994/2040845723. The visual slot
changed to 77457327196. All 30 extracted object tokens (20 body + 10 pimp2 scope)
survived into 41 components including 11 core. All 33 original placement rows
and 44 sampled world evidence rows matched. HasScope stayed true and reported
zoom stayed 2.75×. These samples do not establish complete gameplay equivalence.

| Warm world run | Successful check | Apply request | Dispatch to Extract | Dispatch to Reassemble |
|---|---:|---:|---:|---:|
| AXL6c | 719 µs | 477 µs | 10 ms | 17 ms |
| AXL6d | 675 µs | 565 µs | 9 ms | 16 ms |

Check and apply measure the inner request. AXL6d full execution took 4.732 and
4.737 ms respectively, excluding queue delay. Cold imports and render completion
remain unmeasured. Direct decoding is synchronous.

**Reproduction.** Install the checkpoint DLL and scripts together with only
[the AXL6 tweak](../../tools/axl6/SkinShaker-AXL6.yaml). Disable old experiment
XL/YAML files and remove AXL6's obsolete MountEvidence.reds. Use a disposable
save with the scoped Military Grad drawn. Run CET steps separately.

```lua
ax = function(step) Game.SkinShakerProbeMeshResource(CName.new("axl6"), CName.new(step)) end
axr = function() print(Game.SkinShakerWeaponResult()) end
```

Call `ax("start")`, then load, check, apply once, read at settled hip fire and stop.
Read each reply with `axr()`. Repeat check only when prompted. Verify loaded rig
and graph at start and read. Stop ends observation only. Exit without saving.
The mapping lasts for the shared resource lifetime. Loot isolation, repeated
assembly and concurrent requests remain unverified.

### AXL7a–c · Fitted world Nue and scope visibility (2027-01-01)

**AXL7a.** Default Nue 103941575327/2608668328 had 60 components. Short Scope
02 (neon1, 17) and Power Module 03 (default, 5) matched detached packages by
class, name, CRUID and checked skinned mesh fields. Stock Neon2 contributed
29 components. With 11 unstamped survivors this projected 62 identities, 58
shared with the original. Two decals change and a proxy/controller pair arrives.
StatsComponent, scanning, vision and UI_Slots already repeat by name. Magazine
and MagazineReload share a CRUID. Reject identical tuples and new collision
participants, allow existing distinct tuples. This is a trial guard.

**AXL7b.** Body inspection skipped imports. Both complete attachments resolved
imports with post-load disabled. One matching extraction grew from 29 to 51.
All 62 projected identities survived on the same world entity. The tester
confirmed the fitted scope finish, reticle and weapon function. Both rails
were enabled with full masks and unchanged bindings but invisible. Inventory
close was followed by unequip/equip on the same world entity and the tester
reported rail recovery. Detailed observation had already stopped.

**AXL7c.** At hip fire, replaying a fresh AnimFeature_WeaponScopeData with
only hasScope=true via ApplyFeature on AnimationController0854 restored the
rail in screenshots before inventory. Weapon.HasScope() was already true.
The call returns Void. Evaluated track values remain unknown. World 10120403
kept the same 62 logged descriptors through replay, use and inventory. All
17 scope identities appeared once and enabled. All 36 entity/item stat rows
matched at baseline, after substitution and immediately after replay. Six
spread/recoil/sway values per source differed after use and after inventory.
Causality and full gameplay equivalence remain open.

| Run | Inner check | Inner apply | Return to extract | Return to reassemble | Scope replay |
|---|---:|---:|---:|---:|---:|
| AXL7b | 2632 µs | 2502 µs | 9 ms | 15 ms | — |
| AXL7c | 2722 µs | 2464 µs | 8 ms | 15 ms | 108 µs |

**Preview correction.** AXL7c preview 10120404 had 84 components, 44 meshes,
seven groups and four visibleWithScope rows (two of each rail ID). W3b already
recorded 84/44 on this item. At 20:58:28.081 its preview 10120098 had one Scope,
one Muzzle, two Barrels and doubled rails. The 22-component difference from the
modified world does not establish duplicate attachments. AXL7c did not capture
the full preview list. Compare simultaneous world and preview object tokens,
stamps, bindings and enabled states next. Enabled alone cannot prove rendering.

**Replay this checkpoint.** Pair its DLL and scripts with only the
[AXL7 tweak](../../tools/axl7/SkinShaker-AXL7.yaml). Follow the AXL6d CET
pattern with action `axl7c`. Start, load, check until ready, apply once, read
at hip fire, rail once if missing, read, test ADS/fire/reload, read, open and
close inventory, read and stop. Use a disposable save and exit without saving.
Stop leaves the shared root alias and the visual change in place.

### AXL8–AXL9b • Fitted Nue on the inventory puppet

**[Temporary] AXL8.** Paired reads on the update thread found 60 world and
84 preview components on the same Default Nue with Short Scope 02 and Power
Module 03. The puppet mounted a whole-weapon definition alongside separate
part definitions. Its 22 repeated (name, class, CRUID) tuples included 15
mesh pairs across barrel, magazine and reload. The optic and muzzle each
occurred once. The preview Receiver slot referenced the root record. Its
role in choosing these groups remains open.

**AXL8b.** On preview 10120406, disabling the nine whole-weapon barrel
meshes or the nine installed copies independently left a complete-looking
body. Disabling their exact union removed it while the attachments stayed
visible. All three restores verified. Either set sufficed in isolation.
Overlapping finishes could explain the Glitcher. These toggles alone cannot
prove simultaneous draw calls. The temporary DMR group trials check every
untouched peer while testing one side.

**AXL9.** ChangeItemAppearanceByItemID targeted the inventory puppet's own
physical ID with the AXL7 visual record. Check projected collisions against
the core and the three participating providers only. The separate magazine
copies otherwise make valid witnesses ambiguous. Extraction combined 29
Neon2 members with 17 optic and five muzzle members. Eleven core objects
survived. The result had 62 components, 29 meshes, zero repeated tuples
and all six installed IDs unchanged. No manual removal. The orange body,
pink scope and muzzle appeared together. Both rail meshes were enabled with
visibleWithScope tracks, yet the rail was missing.

**AXL9b.** A single ScopeData replay on preview 10120405 restored the rail
visually. All 62 objects and logged descriptors matched before replay, after
replay, while closed and on reopening. The tester confirmed the rail stayed
visible. All 60 world objects and descriptors matched throughout. This covers
reuse of the same puppet weapon. Fresh entity creation remains untested.

| Run | Prepared apply execution | Apply begin to Reassemble | Rail execution |
|---|---:|---:|---:|
| AXL9 | 2980 µs | 20 ms | — |
| AXL9b | 2996 µs | 20 ms | 222 µs |

Timings exclude preparation, queue delay and final rendering.

**Replay this checkpoint.** Install the DLL, both scripts and the AXL7
tweak above. Use CET action `axl9b`. Start in world, open inventory, read,
load, check until ready, apply, read, rail if missing, read, close, read,
reopen, read and stop. Use a disposable save and exit without saving.
Stop leaves the substitution in place. Next test restoration and reapplication.

### AXL10–AXL10b • Returning to self and switching private finishes

**[Temporary] AXL10.** After fitted Neon2, passing the preview physical ID
as its own visual ID restored the original right-hand appearanceItemID.
No Extract or Reassemble was observed before the next read 36 seconds later.
Preview 10120405 still had the private alias and the same 62 component
objects. Manual unequip and re-equip created preview 10120511. All 84
original descriptors returned, including 22 repeated identity tuples.
Among six installed IDs only the Receiver counter changed (22293 to 22319).
All 60 world objects and logged properties matched throughout.

**AXL10b.** Keep the original scope and muzzle resource references and
definition names. After the first extraction all attached components carry
the body stamp. For each switch decode fresh packages, match each attachment
member once on the current weapon and publish once under a fresh watch.
The two alias entries select neon2 and default on the same Nue provider.

| Preview 10120404 | Apply execution | Begin to Reassemble | Rail execution |
|---|---:|---:|---:|
| Neon2 | 3090 µs | 20 ms | 197 µs |
| Private Default | 3259 µs | 20 ms | 203 µs |
| Neon2 again | 3842 µs | 20 ms | 210 µs |

Each switch retained 11 core objects and replaced 51 appearance members.
All 22 attachment identities and checked visual properties matched and all
six installed IDs were stable. The orange passes matched on all 62 descriptors.
Silver matched all 29 stock whole-body descriptors but kept the private alias,
62 components and zero repeated tuples. ScopeData replay restored the rail
on each pass. The same 60 world objects and descriptors survived eight reads.
This demonstrates switching on one fitted preview, with vanilla restoration
still open. Timings exclude preparation, queue delay and final rendering.

**Replay this checkpoint.** Pair the DLL and scripts with the [Neon2](../../tools/axl7/SkinShaker-AXL7.yaml)
and [silver](../../tools/axl10b/SkinShaker-AXL10b.yaml) tweaks. On a disposable
save draw the fitted Default Nue, start `axl10b` in world, open inventory
and read. Repeat load, check until ready, apply, read, rail if missing and
read for each of the three passes. Stop in inventory and exit without saving.

### AXL11–AXL11c • Vanilla restoration on the inventory puppet

**[Temporary]** The fitted Default Nue started with 84 preview components,
its own physical ID in `appearanceItemID` and both transaction and mounted
appearance names set to `None`. Applying Neon2 left 62 components and
`if_axl7_fitted` in both name reads. Each row below started from a fresh run.

| Operation on the inventory puppet | Preview entity | Observed result |
|---|---:|---|
| AXL11 reset | 10120403 | `ResetItemAppearance` restored the physical ID in the slot |
| AXL11 clear | 10120404 | `ClearAttachmentAppearance` left the slot appearance ID empty |
| AXL11b reset then refresh | 10120402 | `RefreshAttachment` returned the supplied WeaponRight slot with keepWorldTransform enabled |
| AXL11c reset then equip | 10120405 | `EquipActiveItemInSlot` returned true with highPriority enabled |

In every run the same preview weapon retained both private appearance names,
all 62 fitted component objects and all six installed part IDs through inventory
close and reopen. No Extract or Reassemble was observed after reset or clear.
All 60 world components stayed unchanged. A successful equip return alone
does not establish that the engine rebuilt the weapon.

**Decision.** Use private substitution for finish switches. For vanilla
restoration, reset the preview slot and re-equip the weapon on the puppet.
AXL10 verified the manual re-equip after self-assignment. The automated
reset and re-equip sequence still needs verification. Check for the stock
composition and both vanilla names. A silver finish alone also occurs with
the private Default alias. Test world behavior separately on the drawn Nue.

**Replay AXL11c.** Use the two tweaks linked above and a disposable save.
Draw the fitted Default Nue, start `axl11c` in world, open inventory and read.
Load, check until ready, apply Neon2, replay rail if needed and read. Reset
and read in the same inventory. If still fitted with self observed, issue
`equip` once and read after settling. Read again after closing and reopening
inventory, then stop and exit without saving.

### AXL12–AXL12b • Drawn Nue switches and reset

**[Temporary]** AXL12 stopped before dispatch with -34. The preview provider
filter admitted 33 of 60 world members. It missed existing StatsComponent,
scanning, Magazine and MagazineReload collision participants. Comparing
against the entire mounted world weapon admitted all 11 participants in both
captures. All 62 projected tuples were distinct. Keep the preview filter for
the puppet's overlapping stock groups.

In `dist/logs/axl12b` reset was refused after only one pass. Switching away
and back reused the fitted entity. In `dist/logs/axl12b-bis` world 10120404
went from 60 stock components through Neon2, private Default and Neon2 again.
Each extraction combined 29 body and 22 attachment members with 11 survivors.
The screenshots show orange, silver and orange with the pink optic. Six
installed part IDs and all 36 sampled entity/item stat rows including logged
modifiers matched across 11 reads at rest. This does not cover combat behavior.

Reset returned at 14:34:36.867. Read 11 showed the physical ID in the
appearance slot (initially empty), both names still if_axl7_fitted and the
same 62 member objects. Holster and redraw reused 10120404 with 62 components.
The final screenshot remained orange. No detailed read followed the redraw.

**Replay.** Use both AXL10b tweaks. Start `axl12` on the drawn fitted Nue.
Repeat load, check until ready, apply, rail if needed and read three times.
Reset, read, holster, redraw and read. Stop and exit without saving.
Defer forced reconstruction while testing finish selection in inventory.

### GUI1–GUI3 • Per-item finish selection

**[Temporary]** GUI1 applied 13 Nue previews and three world finishes. Nine
preview requests started within 3.2 seconds. GUI2 switched the scoped Grad
with two different optics. The SKIN tab could disappear when the puppet
changed weapons or the scope swap replaced its assembly. GUI3 reads the
equipped tile for eligibility and updates the picker on slot events.

SkinShaker's `SkinSelection` keeps the public finish key per inventory ItemID
until session end. The picker reads the choice on open and records clicks
immediately. The world slot uses the owned ID. Preview lookup uses
`CreatePreviewItemID`. IronFixer retains attachment sources per item and
owner, resolves the private visual record and publishes one batch for the
matching extraction alias. The four choices and root mappings are experimental.

**GUI3 run.** In `dist/logs/gui3` the Nue preview showed Neon 2, then the
Grad preview showed Neon 1. Inventory closed on a Silver Nue. Drawing the
Grad applied Neon 1 and reopening the Nue restored Silver on its new puppet
entity. The next Nue switch selected Neon 2. Repeated draws reused the
fitted world entities. Both attachment changes triggered fresh assemblies.

| Change | Fitted components | Retained finish |
|---|---:|---|
| Grad scope | 41 → 47 | Neon 1 |
| Nue power module | 62 → 61 | Neon 2 |

All nine preview and four world applications settled. Each preserved its
installed part IDs. For each finish and attachment setup, the logged
component descriptors matched across owners. Both Nue rails stayed enabled.
The tester confirmed the highlights visually.

**Replay.** Install the native package with its four tweaks. In a disposable
session equip the scoped Military Grad and fitted Default Nue. Choose a
finish for each, reopen their pickers, draw both and swap an attachment.
Check the retained choices on the puppet and in hand. Exit without saving.

### GUI4–GUI5 • Root finishes and installed parts

**[Temporary]** `Game.SkinShakerQueryWeapon(slot)` inspects standalone root
definitions in authored order. The Default Nue and Tamayura shared
`Preset_Nue_Default` with ten body candidates. Military Grad resolved
`Preset_Grad_Default` with eleven. A body candidate has mesh geometry and
passes the package checks. Fitting still needs the actual attachment data.

The GUI5 queries reused the Nue provider inspection across slots 1 and 3
while reading each item's installed parts separately. The picker offers
four pistol finishes and two Grad finishes through private visual records.
The [Tamayura tweak](../../tools/gui5/SkinShaker-GUI5.yaml) adds the two
Arasaka finishes to the shared pistol provider.

### GUI6 • Draw timing

**[Temporary]** After a repeat pistol swap, GUI6 queues an instant holster
when the preview settles. After inventory closes, it checks the right hand
on each update for up to two seconds while the holster is pending. Once it
queues the normal draw, the world fit waits for `Slot/Visual`. Loading and
settling advance on the verified update thread.

**Possible optimization.** In all five W3 draws, `EquipCycleInitEvents`
identified the right-hand item 30–32 ms before `Slot/Visual`.
`HandleWeaponEquip` followed 12–13 ms before it. Use the earlier signal
to request the selected finish on the verified update thread. Discard the
pending load if the draw, item, selection or session changes. Keep the
mounted weapon check at application and measure whether the finish becomes
visible sooner.

### GUI7 • Fit before redraw

**[Temporary]** On repeat pistol swaps, the magazine stayed seated during
reload and the slide could stick. A manual holster and draw restored both.
GUI6 restored reloads but could draw the pistol cocked.

GUI7 settles the world fit first, then queues an instant holster. The
normal draw waits for both `Equipment/RightUnequipped` and the world
`Slot/Unequipped` in either order. The tester confirmed normal draws
and reloads across all four pistol finishes.

### GUI8–GUI8c • Reset from the picker

**[Temporary]** The native secondary action clears the selected finish.
Preview and world track restoration independently. GUI8 left the puppet
empty and the world weapon fitted after back-to-back equipment requests.

GUI8b reattaches the preview item once the slot clears, the mounted object
is gone and no spawn is pending. In both Nue runs `IsSlotEmptySpawningItem`
returned false while `IsSlotSpawningAnyItem` also returned false. The
world re-equip waited for the original equipment slot and right hand to
clear. Both resets settled at 84 preview and 60 world components with
both appearance names set to `None`.

GUI8c queues an instant holster for the drawn fitted item while inventory
is open. On close, the latest choice determines whether to rebuild stock
or draw for another finish. The tester confirmed the reset in game.
