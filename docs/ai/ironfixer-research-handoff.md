# IronFixer / Skin Shaker — continuation handoff

## Current checkpoint — E-D107 (2026-12-21)

**Read first:** [Independent item preview experiments, E-D37–107](independent-preview-experiments.md), commit `3ee8e9a9cb84255ff9ec56a916599b3d9959caf2`. E-D76 and older checkpoints below historical. E-D86 artificial sniper tag induced Liberty Scope multipart groups but is NOT universal solution; E-D90 ordinary fixed scope/muzzle still absent. Independent preview item has no observed player/inventory transaction owner or exposed part hierarchy. No decompilation (user expressly declined), no private engine research. Fully assembled preview optional, not core requirement.

**New milestone:** Native Nekomata Legendary Scope and duplicate animated occurrences observed; direct rig path not accessible, but public entSlotComponent.GetSlotTransform exposes evaluated bone-bound positions even in native independent preview. Liberty Slot1650 Muzzle→fx_muzzle matches world, inventory, and clean attachment-free Dex preview at relative Y≈0.28557, Z≈0.03460. E-D107 registered only one silencer skinned mesh during independent preview Reassemble, existing Barrel skin/parent binding, then derived local translation from live Muzzle slot world transform and Barrel basis, toggled visible. User screenshot confirms alignment and intact pistol pose, user explicitly confirms normal rotation. No added animated node, no guessed offset. Full attachment fidelity, secondary/detail meshes, scope positioning, general orientation, and final E-D107 diagnostic/source preservation report pending. No runtime files changed. Next capture current identity/position/source reports, perhaps complete muzzle and investigate public slot-driven Scope bone probe; avoid unnecessary detour, then cold starts/value-only cache fallback. No architecture decision/refactor until agreed; automatic intervention off. Temporary TweakDB clone cleanup (roots before rows) and controller/token/gates release required before loading; full list in linked evidence. Reestablish live context before using CET globals or IDs.

## Previous checkpoint — E-D76 (2026-12-21)

**Read first:** [Independent item preview experiments, E-D37–76](independent-preview-experiments.md), commit `2e836d488437082b7fb851855d0c4c8467cc43de`. The E-D54 and earlier checkpoints below are historical. Animated Muzzle clone alone reproduced preview pose/rotation distortion, even with its cloned control binding disabled. Single silencer skinned mesh rebound to existing Barrel rotated correctly with pistol but remained misaligned; no general bone pose recovery. Native configurable preview is now proven on Grad: fixed Scope preset removal eliminated all separate part appearance groups (57→31), runtime weapon and slot entry cloning work, and replacing fixed scope with the same short_02 record used by Plan B yielded native 63-component Grad with mounted short scope (E-D76). Synthetic Liberty fixed short_02 and fixed short_01_Generated remained 36 with no scope groups; investigate root-dependent assembly selection and actual public record fields next. No production changes. Current experiment has temporary TweakDB root/row records still live, listed in linked evidence; dispose preview and release controller/token before deletion and before loading. Preserve original records and sources. Cold-start/cache fallback remains separate. No architecture decision/refactor until agreed with user; automatic intervention remains off; public APIs only. Reestablish actual running context before reuse of console globals or IDs.


## Previous checkpoint — E-D54 (2026-12-21)

**Read first:** [Independent item preview experiments, E-D37–54](independent-preview-experiments.md), commit `0cd49f44c4181833aa845fa1abbe0ea0e05e6418`. E-D36b and earlier checkpoints below remain historical. Independent item preview builds distinct preset-derived visual entities; fitted Plan B attachments absent, logical data unavailable. Marker-scoped one-shot root hide yielded invisible Panam with 41 components in inventory; the tested notification host is absent during gameplay outside inventory. Normalized preview identity matches even when exact combined hash differs. E-D49/51/54 registered four components (Muzzle animated clone plus three fresh silencer meshes) during native independent-preview Reassemble and visibly rendered the main silencer via guarded Toggle. Repeated via public PreviewItem(ItemID,true), old entity detached/uninitialized. Actual world/puppet weapons unchanged. Alignment incorrect; rail/protruding mag and orientation change observed before mesh activation, causality unisolated. Next: rotate current injected preview and force-create clean control without mutation; isolate Muzzle dependency vs refresh. Controller/token must be released before loading. Cold start/cache fallback separate. No architecture decision/refactor until agreed with user; automatic intervention remains off; public APIs only. Reestablish live context before using any commands or IDs.

## Previous checkpoint — E-D36b (2026-12-21)

**Read first:** [Weapon assembly hosts — E-D16 through E-D36b](weapon-assembly-host-experiments.md), the evidence checkpoint committed at `032c46591f10b1e3082c00cc5001e7794929bb93`. The following E-D13 handoff is historical; its live entity IDs, pending cleanup and experiment suggestions are superseded by this checkpoint. The E-D14–15 results remain in [discovery experiments](weapon-appearance-discovery-experiments.md).

- Offscreen inventory puppet persists after initial inventory open. Preview and normal donor generation/assembly, occupied slot restoration, exact donor cleanup and mesh-only scope appearance change succeeded. No world weapon change observed during temporary donor substitution.
- E-D35: prepared Panam material/mesh/decal and addition recipe from offscreen donor, destroyed donor and verified cleanup, then registered missing decal during natural world reconstruction. All four selected transfer operations succeeded, original Military Grad and five logical part identities preserved, world appearance visually confirmed.
- E-D36b: delayed exact preview detach/reattach reconstructed hidden inventory weapon, 57→58 components, registered new decal and confirmed owner/resource; it was observed enabled without explicit Toggle. World stayed at 40. Probe disarmed. Immediate same-item detach/reattach had reused the prior entity.
- Negative evidence: offscreen puppet ItemModificationSystem.InstallItemPart hung game/CET; no crash report, cause unknown, do not repeat. Cosmetic scope skinning does not require actual scope installation. World-drop backend works but has streaming, loot and cleanup drawbacks. See evidence for exact IDs and limitations.
- Next: investigate independent item-preview notification with actual inventory visible and cold-start availability; consider public photo-puppet route if non-disruptive, retain value-only validated save-backed caching as a fallback. No architecture decision/refactor until agreed with user. Automatic intervention remains disabled.
- Current tester session: world 10108533 with selected Panam cosmetics and original scope; inventory 10108589 with added decal. **Load clean backup before cold-start testing; reestablish all runtime IDs/state.** Do not reuse stale CET globals. Use single-line CET commands and clipboard reports; user prefers grouped safe steps with one final report.

## Historical E-D13 handoff

Checkpoint: 2026-12-21, end of experiment E-D13. This is a working handoff
for a fresh conversation, not a released feature specification or a
complete reconstruction algorithm. See the accompanying evidence files.
The user is the in-game tester and repository maintainer; the assistant
has been implementing script changes, pushing small commits, and giving
CET one-liners for the user to run in Cyberpunk.

## 1. Start here

**Repository:** https://github.com/mibli/Skinchanger-CP2077mod
**Branch:** `skin-shaker`. Never switch the work to `skinchanger-transmog`
(the separate, earlier working SkinChangerPlus implementation). The last
runtime-code commit is `ca550247a123cfec5a70c1639725eee1be6845d5`
(targeted resource callbacks). The latest pre-handoff docs commit is
`b8b677767be40249ea6bf2343288dd1340ee3dfc`; this handoff is a subsequent
documentation-only commit. Read the actual branch HEAD before editing.
The user previously authorized pushing to this branch for the remaining
conversation. In a new conversation, obtain/reconfirm that authorization
rather than silently treating it as permanent across conversations.

**Objective:** cosmetic-only, data-driven reconstruction of weapon and
scope appearances (including unowned native/iconic and optional custom
looks) for the existing item, using naturally managed entity construction
and tested operations. Preserve the player's ItemID, actual weapon record,
gameplay stats, inventory slots, installed parts and mods. A cosmetic
silencer or scope is not a request to change gameplay attachment data.
Support world and inventory preview independently. Photo mode and other
preview hosts are future cases, not supported targets yet.

**Hard constraints agreed with the user:**

- CET Lua, REDscript, public Codeware, TweakXL/ArchiveXL, normal authored
  resources only. No project DLL, GDB/disassembly, private function
  addresses, offsets, memory patching or native hooking of internal
  engine functions. Code should remain maintainable across updates when
  public APIs remain stable.
- Keep automatic engine intervention OFF during research. No unrequested
  automatic reapplication, preload, global resource enumeration, forced
  assembly or gameplay changes. Controlled one-shot experiments only.
- Model definitions separately from evidence and hypotheses. Verify
  documentation, note name/schema/cooked-data discrepancies. Keep
  unobserved values unavailable, not guessed. Do not equate return values,
  data field changes and visual success.
- Planner answers *what* should be visually replaced, not *whether a
  desired look may be offered*. Do not discard SCP/custom looks solely
  because their definitions are incomplete. Keep discoveries and
  eligibility independent; unresolved operations await evidence.
- No blanket name-based component matching, blanket mask hiding, or
  inferred component/slot roles. Preserve occurrence multiplicity.
  Neither name nor CRUID, nor shared hash or array index alone uniquely
  identifies a runtime occurrence. Keep integers as exact uint64/hash
  values or digit strings, never Lua doubles.
- Keep LOD as a recorded descriptor, not a new research direction.
  User is interested in player-held and inventory weapons, not
  optimizing distant NPC LOD. Streaming/latency/LOD explanations and
  chunk-mask/LOD association are hypotheses only.
- User tests on Linux/Arch; a restart/reinstall is normal for REDscript
  changes. The compiler is affectionately called the Gatekeeper.
  User prefers short copyable **single-line** CET commands and clipboard
  reports (`RedFunc.SetClipboardText`), not multi-line console scripts or
  manual transcription. Keep casual tone if appropriate; be precise.
  A `true` from clipboard is NOT the tested operation's return value.
  Save a clean game state outside inventory before mutation tests;
  do not save temporary puppet or modified experimental states.

## 2. Workspace and installation

Use a fresh checkout of the above branch if available, e.g.:

```sh
git clone --branch skin-shaker https://github.com/mibli/Skinchanger-CP2077mod.git
cd Skinchanger-CP2077mod
git status --short --branch
git log -1 --oneline
```

If Git CLI/network access is unavailable in the new assistant environment,
use the authenticated GitHub connector, not invented access credentials or
a browser workaround. Discover its fetch-file, create-tree, create-commit,
update-ref tools. Fetch files at an actual pinned parent SHA, edit in scratch,
test and submit a single atomic tree/commit with that parent. Move only
`skin-shaker` with expected old SHA; if lease fails, inspect changes and
rebase/merge intentionally. Never force-push. Preserve other user changes.
Check AGENTS.md if present.

The old assistant scratch root was
`/workspace/scratch/135543b07150`. Its `cleanup-verify/` directory is
a **partial local mirror, not a usable Git worktree**, with locally
fetched text sources and tools for tests. The root also contains obsolete
patch scripts, earlier partial checkouts, generated ZIPs, logs and
`upload/` tester attachments. Do not assume those paths, artifacts,
connector authentication or CET globals survive in a fresh conversation.
The repository is the durable source of truth. Do not promote old
scratch ZIPs or copy stale runtime sources into the game. Existing
`res-packs/scp/` binary assets may be missing from partial text mirrors;
fetch/use a proper checkout for packaging, do not synthesize missing
archives. User owns the real game installation, not the assistant.
No direct game runtime or REDscript compiler is available in this assistant
workspace; the tester verifies the actual game.

Repo layout:
- `runtime/bin/x64/plugins/cyber_engine_tweaks/mods/IronFixer/`: passive
  CET library; public table returned by init.lua. No independent worker.
- `runtime/r6/scripts/ironfixer/`: native-exposed script-only utility
  classes/services. No new native entrypoints.
- `runtime/bin/x64/plugins/cyber_engine_tweaks/mods/SkinShaker/` and
  `runtime/r6/scripts/skinshaker/`: runtime orchestration, saved
  preferences, existing workers, palette and UI. The older execution
  pipeline is still present but intentionally disabled during experiments.
- `res-packs/scp/`: optional appearance-only shared SCP records and
  archives. Preserve Items.SCP_/Items.SCPI_ names, tags and icon paths.
- `res-packs/sss/`: optional Skin Shaker Scopes authoring configuration
  and generator. Current new builds use Items.SSS_, sss_custom_ tags and
  mesh-only ArchiveXL patches, not .app patching; legacy imported packs
  may differ. Build artifacts in ignored build/; do not commit generated
  files. Default new build matte black for all 16 models, 22 cosmetic
  records including tier variants. Actual tester-installed pack/version
  must be checked before interpreting results.
- `tools/`: offline fixtures/tests and package script. `docs/`: durable
  evidence and design notes.

Game dependencies: CET, REDscript, Codeware, TweakXL, ArchiveXL; optional
Mod Settings; clipboard RedFunc available for this tester. Game
version previously audited 2.51; verify current installed versions if
needed. User also runs an Inventory Free View mod; possible influence on
preview behaviour not established. Do not assume clean vanilla engine
or that the old dependency versions still match. Install runtime as a
replacement, not merge with retired DLL package. README lists old paths
to remove specifically. Do not install full legacy SkinChangerPlus
runtime beside this branch. SCP and SSS resources can be enabled separately.

Runtime only: `make runtime` or
`python3 tools/package.py --component runtime` (complete checkout).
Partial/shallow checkouts need an explicit version
(`--version d2026.12.21.123` is an example, not an actual release).
`make package` packages runtime and SCP; `make sss` packages built SSS.
See `res-packs/sss/README.md` for `make sss-build GAME="/path/to/Cyberpunk 2077"`,
WolvenKit CLI, Python/PyYAML; or `make sss-import SCOPE_SOURCE="/path/to/pack.zip"`.
No WolvenKit or game SDK for runtime packaging.

Typical offline validation from repo root:

```sh
python3 tools/test_extraction_probe_boundary.py
python3 tools/test_ironfixer_native_boundary.py
for f in tools/test_*.lua; do python3 tools/run-lua.py "$f" || exit 1; done
# For packaging/SSS changes:
make scope-test
```

24 Lua suites and the two boundary checks passed at ca55024. This
does NOT substitute for REDscript compilation or game validation.
The latest successful game report proves the current watcher compiled
and worked on tester's setup. Docs-only updates require no reinstall.

## 3. What to read first

1. [Model reference](weapon-appearance-model.md): static record/factory/
   resource/binding definitions; observed runtime identities.
2. [Evidence](weapon-appearance-evidence.md) and
   [documentation audit](weapon-appearance-documentation-audit.md):
   early experiments, mismatches D01–D10, no invented authoring/runtime
   equivalence.
3. [Observation API](weapon-appearance-observation.md):
   value-only records, factories, entities, lifecycle instrumentation.
4. [Reconciliation planner](weapon-appearance-reconciliation.md):
   observed occurrence pairing and explicit proposals.
5. [Addition probe](weapon-appearance-addition-probe.md),
   [lifecycle experiments](weapon-appearance-lifecycle-experiments.md),
   [executor](weapon-reconciliation-executor.md) and
   [executor evidence](weapon-reconciliation-executor-evidence.md):
   successful world/inventory reconstruction, failures, validated
   constraints. Some initial-contract text predates later validation;
   trust the specific newer dated evidence and code over stale future tense.
6. [Discovery experiments](weapon-appearance-discovery-experiments.md):
   current priority, all discovery E-D1–E-D13, including the newest
   exact-path resource and SCP duplicate results. This is the most
   relevant file for resuming tomorrow.

## 4. Research history and architectural decisions

### Definition and observation phase

A weapon's TweakDB record, logical installed parts (gameItemData and
slot/part ItemIDs), .ent template alias, weapon/part .app factory aliases,
appearance definitions, runtime components and mesh appearances are
distinct layers. TweakXL YAML defines records, slot relationships and
selectors; it is not itself a declaration of physical component
skinning or parent bindings. Factories under
base\\gameplay\\factories\\items\\weapons\\:
weapons.csv / weapons_appearances.csv / parts_appearances.csv /
weapon_parts.csv. Inspect their actual rows, not naming conventions.
Authoring and cooked/runtime field names can differ.

Data model now tracks TweakDBID, exact ItemID/combined hash/seed/parts,
EntityID, owner and context separately. A world weapon and inventory
puppet can have the same item hash but different assembly IDs and
Receiver representations; the puppet preview flag and quantity belong
to different host. Earlier observed standard military Grad exact item
hash 18420524535754705585, seed 2212566548. Entity IDs are session-local.
Part IDs have separate seeds. Same record different seeds may select
different visual tags; a same-seed recreation reproduced a look in a
control, but no seed modulo/selection formula established. Do not use
GetVariant/UsesVariants or generic appearance getters as ground truth.

Ordinary world Grad had 39 components including own part providers:
barrel 6100488538727095390, scope 11586683210468222389, magazines
9763434339350600801 and 3059543384581851843. Inventory ordinary Grad
often had 57 components, including both overall app
18409553461461911675 and additional part-provider occurrences; actual
Panam uses overall .app for integrated body, mags, silencer, decal, scope.
Both Grad and Liberty used weapon_root template 13036079894144937951:
not a weapon-family identifier. Binding nodes Scope/Barrel/etc are not
logical slots. Name/CRUID duplicates are real. No assertion that the
latest duplicate wins, attachment order distinguishes contexts, or
overlap always means visible flicker.

### Reconciliation and intervention experiments

The passive planner compares value snapshots by structural descriptors
and provider, emits material/composition/unresolved diagnostics; no
automatic rejection of desired appearances. The manual executor performs
explicit selected copy, hide-mask, toggle, add. Validate target context,
actual owned/preview item and fresh entity, occurrence, resource
readiness, bindings, state and logical parts. Never reuse arbitrary
snapshot index after rebuild. Preserve desired intent separately from
current applied state; rebind fresh assembly, guarded ticket reuse.
Native addition probe is a one-shot service; exact world nonpreview
and positively identified inventory puppet preview gates differ. Early
world candidate can have unknown host; prove exact ItemID/nonpreview
and later ownership, not crowd/template-only matching. During startup
host access may be unavailable; defer observation/application, don't
guess an inventory slot. Photo mode later.

Confirmed visual operations in game:
- Material change through meshAppearance and tested LoadAppearance /
  RefreshAppearance route, coordinated across actual overlap groups.
  Changing appearanceName alone was insufficient.
- Replacing decal mesh and standard muzzle mesh with Panam parts
  worked and restored. A standard muzzle component can *host* the
  Panam silencer mesh; use actual mesh hash, not name, to interpret
  the resulting object. Correct appearance does not prove binding
  compatibility in all families.
- Toggle(false) can hide an initialized component; chunkMask=0
  with RefreshAppearance can hide geometry and restore using original
  mask. Setting mask alone did not immediately update visibility in
  a test. Neither flag is a universal visibility proof; child meshes
  and overlapping provider occurrences may remain. Do not infer LOD
  semantics from mask changes.
- A disabled late clone appended to populated entity raised count
  39 -> 40, retained duplicate name and CRUID, lacked mesh/origin/owner.
  ChangeResource returned false while mesh ref changed; a loaded depot
  token did not initialize clone. Assigning meshResource then toggling
  caused crash. Do **not repeat orphan clone activation**. The crash
  cause was not isolated.
- Register a new disabled component during natural Reassemble with
  recipe/provenance/bindings/validated resource; later ownership and
  resource readiness observed; enable only in proven safe context.
  One-shot Panam silencer decal was successfully registered this way;
  both world and inventory full Panam visual conversions eventually
  succeeded with body, silencer and decals, including correct graphic.
  Inventory overlapping occurrences coordinated; missing graphic
  initially was omitted replacement, not failed new component.
- Correct world held and inventory preview can be modified independently;
  normal switching weapon slots can preserve assembly/reconciled look,
  while inventory unequip -> exit -> enter -> reequip can rebuild
  the world and reset changes. Same-session save/reload did not
  preserve runtime edit. Restart observation may miss early loading
  callbacks; no claim about general persistent cache keys or complete
  event coverage. Holstering and safe zone are confounders.
- ResetItemAppearance alone did not reliably redraw populated item;
  accepted refresh/equip calls aren't confirmation of rebuild. Existing
  refresh primitives detach/attach preview, holster/equip/draw and
  natural reassembly trigger from actual game transitions. Direct
  explicit forced Reassemble still unresolved. Separate future
  experiments after a natural application/recovery route is proven.

### Discovery of unowned appearances

Dynamic entity spawning without a host failed to yield donor; existing
inventory puppet provides a controlled host with WeaponRight slot.
CreatePreviewItemID / GivePreviewItemByItemID on puppet, detach original
preview, attach generated preview. Native record-derived Panam and Dex
constructed in cold run after iconic originals removed from player
inventory. Player quantity zero, puppet quantity one for temporary
preview. Generated default preview has self WeaponRight logical part
and empty gameplay slots yet visible baked body. No need to spawn
player-owned cosmetic item. Full normal visual construction may require
host attachment; not demonstrated offscreen, during loading, or with
custom puppet. Hidden preview creation remains a future optimization.
Clean up only exact generated puppet ID, restore original preview; do
not remove real player items or save the temporary state.

Selector experiments: cloned record retaining original appearanceName
with visualTags Neon selected neon2; explicit neon1 + Neon gave duplicated
component set (51 vs 31); tag removal with explicit name gave 11 base
components (Smooth Hands) while getters reported neon1. Fresh record
also duplicated, demonstrating no requirement for prior same-item
construction. Native tag-only selection worked reproducibly in specific
controls; no general rules. SCP and SSS may rely on explicit names/tags
or mesh appearances differently. Do not alter native record globally or
assume pruning packs/templates is necessary; evaluate them independently.

### Targeted extraction and resource experiments

Codeware Entity/Extract gives appearance wrapper/definition/components
before the final live entity provenance is filled. Initial strict
record filters missed useful zero-ID groups. Native TDBID.IsValid=false,
debug representation 0:0, *neither* equal to default constructed
TweakDBID nor expected record. In ordinary controlled preview invalid
records admitted as unattributed candidates with template, definition
and marker gates; record-agnostic mode additionally admits valid
mismatches (not yet encountered). Strict world unchanged; never
attribute zero-ID group by event order alone. All records of observed
groups are compared with exact later preview ItemID and occurrence
multisets. Bounds: extraction entries 4096, scanned 32, groups 32,
components 128, record samples 16, limited extraction/live rows.
Watchers register only when armed; clean up on stop/session end.
No engine refs retained in observations. Copy value scalars, do not
persist native objects or pointers.

Native Dex: matched 26 extraction occurrences against 37 live (11 base),
ten skinned descriptors match except reported provenance 0/None at
Extract -> 9110952330735885843/dex in live. Native Panam repeat: matched
30 extract against 41 live (11 base), 13 skinned, stable descriptors
across seeds/entities. Panam provider 18409553461461911675/panam.
AfterAttach initially 11 only. Wrapper GetResource defined, 11
appearances, resolvedDependencies count 8, Rifle Sniper/None. No
definition dependency contents inferred. Earlier direct .app data view
exposed names and empty/nil/opaque cooked internals, so not a complete
recipe via depot alone. Need extraction/group recipe validation.

E-D10/11: 13/13 Panam skinned meshResource false at native Extract
and Reassemble, then nonnil CET userdata on visible same entity.
Cross-API check wasn't equivalent until E-D13 below.
E-D12 ca55024: exact watched paths only, both Resource/Load and
Resource/PostLoad, at most four distinct nonzero paths and first event
per phase. Provider observed at initial attachment; three selected
mesh paths seen by Reassemble, while component references still false.
No explicit LoadResource or eviction. Callbacks can refer to shared
paths, not proof of exclusive preview causation/total event order;
a missing callback is not unloaded. App/CMesh presence not GPU
readiness. Native resource loading vs assignment vs rendering distinct.

## 5. Latest checkpoint — E-D13 SCP Panam

The user enabled previously disabled SCP resources, with SSS also intended
for discovery tests; verify installed pack versions. Catalogue found 11
SCP Grad looks, all declaring provider alias Preset_Grad_Default, including
buck/default/panam/scav/soviet, military1/2, neon1/2, pimp1/2. Alias is
not an actual provider hash. Tested `Items.SCP_Preset_Grad_Default__panam`,
explicit appearance panam and tag Panam_Grad. Same known provider/mesh
watch paths as native Panam, not a genuinely different community mesh.

Actual latest report: entity 10108450, host 10108153, preview item hash
10050969447561000013 / seed 3516110648, template 13036079894144937951.
Three extract entries; all invalid records, one no custom, two matched
groups. Both resource phases for all four paths. By first AfterAttach,
provider loaded; first Extract 30, second Extract 30 and selected mesh
callbacks now seen. Reassemble twice, both 71. Final snapshot 71, one
self WeaponRight part, getters None. No user visual-quality report, so
do not say double geometry was visually confirmed.

| Capture | Component rows | Native skinned meshResource defined |
|---|---:|---:|
| AfterAttach | 11 | n/a |
| Extract 1 | 30 | 0/13 |
| Extract 2 | 30 | 0/13 |
| Reassemble 1 | 71 | 0/26 |
| Reassemble 2 | 71 | 26/26 |

Programmatic comparison: both extract groups match the native Panam
extract multiset exactly; live 71 = 11 base + two 30-component groups.
30 identity triples (name/class/CRUID) repeat twice, 11 occur once.
All 26 skinned descriptors agree across reassemblies except
meshResource presence; live origin 18409553461461911675/panam.
This is the crucial new finding: **same native IsDefined test,
same exact assembly, resource references false then true during
separate Reassemble observations**. Natural initialization supports
our direction. Do not conclude second callback universally means ready,
or duplicated groups generated specifically from the two selector
inputs; association is evidence, underlying cause unknown. See
E-D13 runtime result in discovery experiments.

Exact paths used: provider 18409553461461911675; body decal
4574579374953086221; silencer 10960403972074090369; silencer decal
16941283158854000379. Component marker
w_rifle_sniper__techtronika_grad__base1_01_silencer_panam_decal4038.

## 6. Console setup and safe checkpoint cleanup

CET globals are lost on restart. Current user likely still in inventory,
with temporary SCP Panam attached and observer stopped. Do not blindly
restore using stale globals or IDs; confirm live state. User's clean
save was Military Grad slot 1, Liberty slot 2, Overture slot 3, iconic
Panam/Dex removed; save and equip state may have changed. On restart
start from clean save, verify actual equipped record and preview.
Standard setup (one line, only when in inventory):

```lua
ifLib=GetMod("IronFixer"); ifModel=ifLib.model; ifExec=ifLib.executor; ifX=ifLib.extractionProbe; ifObs=GetMod("SkinShaker").observer; ifTS=Game.GetTransactionSystem(); ifPuppet=Game.GetPlayerSystem():GetInventoryPuppet(); ifSlot=TweakDBID.new("AttachmentSlots.WeaponRight"); print(GetMod("SkinShaker").engine_intervention_enable(false))
```

Do not overwrite preserved ifOriginalPreview with generated SCP item.
Read actual preview before cleanup:

```lua
local w=ifTS:GetItemInSlot(ifPuppet,ifSlot); print(w and w:GetItemID()); print(ifOriginalPreview)
```

If previous globals still exist, current slot is exact ifSCPPreview,
and user wants to clean up: detach exact slot, check slot empty and
quantity exactly one, remove only that temporary puppet item, restore
original if present. Run separately and inspect results:

```lua
local w=ifTS:GetItemInSlot(ifPuppet,ifSlot); if w and ifSCPPreview and ItemID.GetCombinedHash(w:GetItemID())==ItemID.GetCombinedHash(ifSCPPreview) then print(ifModel.format(ifLib.refresh.detachPreview(ifTS,ifPuppet,Game.GetPlayer()))); if not ifTS:GetItemInSlot(ifPuppet,ifSlot) and ifTS:GetItemQuantity(ifPuppet,ifSCPPreview)==1 then print(ifTS:RemoveItem(ifPuppet,ifSCPPreview,1)) end end
```
```lua
if ifOriginalPreview and not ifTS:GetItemInSlot(ifPuppet,ifSlot) and ifTS:GetItemQuantity(ifPuppet,ifOriginalPreview)>0 then print(ifModel.format(ifLib.refresh.attachPreview(ifTS,ifPuppet,Game.GetPlayer(),ifOriginalPreview))) end
```

If globals vanished or identity is wrong, do not delete arbitrary items;
reload clean save instead. Do not save while experimenting. Recreate
original preview ID only from confirmed current standard selection.

Debug quiet environment (optional, user requested helper):
`print(GetMod("SkinShaker").debug_test_environment("quiet"))`
disables engine intervention and attempts crowd/pedestrian/vehicle/traffic/
parked-car options with verified per-option readback, not guaranteed
world freeze. "restore"/"status" supported, don't restore external
changes blindly.

Passive general observer:
`print(ifObs.start()); print(ifObs.mark("descriptive test"))`
then `print(ifObs.stop()); print(RedFunc.SetClipboardText(ifObs.report(true)))`.
Do not capture all world resources; target exact paths. For snapshot:
`print(RedFunc.SetClipboardText(ifModel.summary(ifModel.capture("inventory",false))))`.
World capture only with actual drawn weapon and correct context; exit
inventory to select a world weapon. Use model.capture(context,true)
for record graphs when required.

To run another controlled probe: prepare source/preview from a known
record, arm `ifX.armPreviewRecordAgnostic(previewID, templateHash, definitionName, markerName)`
before generation, then `ifX.watchResource(hash)` at most four exact
hashes, verify true, GivePreviewItemByItemID(puppet,source), detach
original, attach generated, wait for visible model, report then cleanup.
CET hashes exact ULL literals; the templates may be shared, so definition
and marker gates necessary. Do not supply fabricated marker/name/hash.
For report:
```lua
print(ifX.stop()); print(RedFunc.SetClipboardText(ifX.report().."\n\n"..ifModel.summary(ifModel.capture("inventory",false))))
```
No app/mesh resource loading requested by watcher itself.

## 7. Next work, in priority order

1. **Finish a genuinely custom SCP discovery control**. Native and
   SCP Panam selector route tested; do not repeat it unnecessarily.
   Pick one record with actual custom provider or mesh/material, not
   merely SCP namespace. Catalogue can list options via
   SSInventoryVariants.GetVariants(baseName) and option id/record.
   Read effective appearanceResourceName, appearanceName, visualTags;
   join aliases to actual factory rows (model.catalogue.requestFactories /
   pollFactories / find; these are explicit CSV resource requests, not
   a global app scan). Older scratch audit of Kolac had custom scp_red
   and legendary paths, but verify present versions and actual candidate
   record rather than hardcoding an unconfirmed name. Identify actual
   exact resource hash and marker via authored data or a preliminary
   natural preview snapshot if necessary. Repeat E-D12 watcher.
   Do not deliberately warm or evict the app for timing without labeling
   it as a different experiment. Observe whether resource/recipe
   discovery works for community paths. Keep optional SCP record
   pruning question open; do not prune solely for ambiguity.
2. **SSS separate control**, use known scope model (e.g. sniper_01 or
   short_01) and actual installed SSS IDs/tag/mesh patches. Scope may
   need parent/part-aware preview or normal attachment rather than
   weapon-root extraction gate; inspect actual record/factory and
   context instead of assuming same weapon API. Use targeted exact
   path and compare actual meshAppearance/meshResource. Current SSS
   generated packs are mesh-only, so don't assume custom .app provider.
   No rebuilding pack to solve a problem not yet observed.
3. **Value-only appearance discovery recipe**. Normalize separate
   definition metadata, provider hash/name, visual occurrence recipe
   and logical part association, preserve repeat multiplicity and
   availability states. Read all required skinned recipe fields at
   Extract; investigate supported non-skinned fields (REDscript
   entMeshComponent RTTI name not exposed in tested compile; don't
   reintroduce compile errors). Validate extracted recipes against
   exact native live snapshots. Decide explicitly how equivalent
   duplicates may map to selected target occurrences; never erase
   diagnostic multiplicity or require every optional component to
   exist in target before listing look. Compare full names/class/bindings,
   not naive mesh name. Consider direct .app resource callback metadata
   as a secondary route, not assumption that cooked components are
   fully exposed. Prove disposal of temporary donor then reconstruction
   independently, no retained handles. Cache detached scalar recipes
   keyed with definition/provider, relevant context and exact observed
   composition; cache unknowns and invalidation explicitly, no guessed
   engine caching or seed formula. Verify custom content changes,
   persistence across save/restart, pack removals and missing resources.
4. **Build natural application path** above planner/executor. Separate
   desired intent (saved item cosmetic selection and source recipe),
   loaded resource readiness, assembly identity, applied state, and
   observation; handle fresh assembly and duplicate/repeated callbacks
   idempotently. Prefer engine-managed initialization and only use
   tested minimal resource requests where required. During early loading
   inventory host may not exist; queue/rebind once supported or defer
   to natural redraw; explicit recovery tests later. Do not equate
   Resource/PostLoad with component readiness. Keep target selection
   exact for initial experiments, then intentionally target all relevant
   matching owned assemblies after validation. Do not enable workers
   automatically yet.
5. **Dex and additional families**: discovery verified Dex; full
   targeted cosmetic reconciliation on Liberty still a downstream
   test (check latest executor evidence). Test both directions,
   scopes/silencers/decal geometry, base state restoration, preserve
   unrelated attachments and stats. Use evidence from Grad but no
   universal binding heuristics. Retain observer for unrecognized
   construction cases (inventory view mod, photo puppet, other previews).
6. **Forced refresh/reassembly, startup and UX**: separate experiments
   only after natural operation and repeatable recovery proven. Existing
   refresh API calls sometimes accepted without redraw; no forced
   Reassemble mechanism established. Observe inventory entry/exit,
   natural equipment changes, same-session save/reload and cold startup,
   early assembly before callback arming. Eventually integrate real
   appearance menu (unowned donor selection) and persistent desired
   appearance restoration without owned-item mutations. Legacy worker
   retirement only when tested replacements exist. Keep defaults off
   until user explicitly authorizes change. Do not spend time on LOD
   or full engine reverse engineering.

## 8. Suggested new conversation prompt

> Continue my Cyberpunk Skin Shaker / IronFixer research, repo
> mibli/Skinchanger-CP2077mod branch skin-shaker. Read
> docs/ironfixer-research-handoff.md and the latest discovery evidence
> first. I authorize pushes to skin-shaker for this conversation.
> Keep automatic intervention off; public CET/REDscript/Codeware only,
> no DLL/GDB/private addresses. Use one-line CET console experiments
> with clipboard reports. E-D13 SCP Panam completed (71 components,
> two identical extract groups; native meshResource false then true
> across Reassemble). Start with a genuinely custom SCP provider or
> mesh, then a separate SSS scope control. Do not sidetrack into LOD
> or speculative refresh. Maintain separate evidence and definitions,
> and resume the data-driven discovery/reconciliation direction.
> I may need to restart/reinitialize; ask about current in-game state
> rather than assuming old CET globals or scratch files survive.

## E-D129 checkpoint (2026-12-21) — Independent preview

Latest evidence: docs/independent-preview-experiments.md, E-D108–129. E-D107 proved native Muzzle slot-derived placement for a single preview mesh, with user-confirmed rotation. Subsequent slot probing failed even for positive control, so no bone absence inference. Muzzle animated clone perturbs evaluated pose and reveals rail despite identical exposed mesh masks/enabled/look. Native mesh components carry named visibilityAnimationParam values. Serialized .app/.rig/.animgraph inspection via WolvenKit CLI (no decompilation) located the shared weapon.animgraph ScopeData feature. Both CET constructors for AnimFeature_WeaponScopeData succeeded. Existing original entAnimationControllerComponent AnimationController0854, standalone Dex guarded 37 components, accepts ApplyFeature(CName.new("ScopeData"), feature) where feature.hasScope=true/false; user confirmed rail appearance/disappearance and screenshot shows correctly positioned gun/rail/magazine. No new components or masks needed for this operation. Rotation with feature true awaiting explicit confirmation; full native optic meshes/placement not solved. Avoid production architecture commitments; next inspect the already extracted Liberty barrel rig JSON for scope/other bone data, validate with existing native slot, and only then generalize. Current standalone preview guard ifRail118.entity and helper ifScope129(v), last false. Pending notification/temporary record cleanup from experiment log remains before session load/restart; do not assume old handles survive. No runtime edits; automatic intervention off.

End of handoff. The next assistant should continue with a single
well-scoped experiment, not rebuild the previous project from scratch.
