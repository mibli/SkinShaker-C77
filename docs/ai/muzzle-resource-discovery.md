# Muzzle resource discovery

## Live native catalogue scan (2026-12-22)

The CET read-only scan of the native parts appearance factory returned
15 shared provider aliases, `w_att__power_01` through `w_att__power_15`.
Fourteen resources loaded; `power_08` failed to load (not evidence of why).
All loaded resources have part type `Power Module`, preset None, and no
visual tags or parent on their appearance definitions.

| Provider | Native definitions | Representative associated item |
| --- | --- | --- |
| power_01 | default, frank, panam | w_silencer_01 |
| power_02 | default | w_silencer_02 |
| power_03 | default | w_silencer_03 |
| power_04 | default | w_silencer_04 |
| power_05 | default | w_muzzle_brake_01 |
| power_06 | default | w_muzzle_brake_02 |
| power_07 | default | w_muzzle_brake_03 |
| power_08 | load failed | no associated record found |
| power_09 | default | w_muzzle_brake_05 |
| power_10 | default | w_muzzle_brake_06 |
| power_11 | default | w_muzzle_brake_07 |
| power_12 | default | w_muzzle_brake_08 |
| power_13 | default | w_muzzle_brake_09 |
| power_14 | default | w_muzzle_brake_10 |
| power_15 | default | w_muzzle_brake_11 |

The scan contained 4,656 record rows due to including the alias None.
Filtering by explicit PowerModule placement gives 34 records: 25 with one
of the 14 loadable provider aliases, and nine without an alias (five base
records, four street entity records). The 25 include variant/legacy/craftable
and functional test records, not 25 independently obtainable models.
No associated record specifies a non-None item appearance; only empty tags
or Default were reported. No SCP-like alternate selector records were
observed among these placement-slot records. This does not establish that
no alternate selector can exist outside the scanned set, nor which of the
three power_01 definitions are RNG-eligible.

Mounted control: exact w_silencer_01 instance 10943952013848639735 on
Liberty Pimp 6174738272515953908, world and inventory. Both contexts use
the same native provider and `frank` origin. Each has Muzzle animated
anchor parented to Barrel, three skinned meshes bound and parented to
Muzzle, all exposing only the mesh look default. The other components are
FX_silencer_light and FX_silencer_slots, with distinct parent relationships.
No custom appearance was applied. This is encouraging for generalizing
relative anchor/provider discovery but not proof for every muzzle.

## Offline scan

Run from the repository root on Linux, using the usual game and CLI paths:

```bash
python3 tools/inspect-muzzle-appearances.py --game "$GAME" --cli wolvenkit-cli
```

Optional `--models power_01,power_02,power_03,power_04` restricts the scan.
The default scans all 15 observed factory paths, including the missing
provider. The report is `dist/muzzle-appearance-audit.json`. This reuses the
existing original-archive/extracted-JSON cache. It reports authored and
compiled component looks (including compiled-only meshes), all mesh
appearance material assignments, material inheritance, direct multilayer
setups and layer metadata. Suggested layers are heuristics, not geometric
proof of what should be recoloured. Missing resources remain explicit.

## Proposed first finish

Gold: #D4AF37, roughness 0.35, metalness 1.0, subject to material audit
and in-game lighting. Begin with ordinary detachable silencers; identify
housing surfaces from the resource evidence, preserving decals, effects
and other non-target components. No custom templates or provider changes
yet. Prefer private provider records and shared templates as with scopes;
do not add custom definitions to native providers. Keep runtime free of
material dependency resolution or hardcoded mesh identities. Verify exact
instance and preview reconciliation independently from pack appearance
support. Only expand to brakes after material coverage is understood.

## First offline audit and material storage correction

The first extraction confirmed 43 distinct meshes across the 14 loadable
providers: 14 housing, 15 decal and 14 shadow resources by depot naming.
All exposed only the default mesh appearance. The original scanner
failed all 79 material observations because it assumed buffered local
material instances, as in the scope audit.

A targeted inspection of power_01 housing confirmed two CMeshMaterialEntry
indices (0 and 1), isLocalInstance=1, with empty localMaterialInstances
and externalMaterials, null localMaterialBuffer.rawData, and two
preloadLocalMaterialInstances handles containing CMaterialInstance in Data.
Both are based on engine/materials/multilayered.mt and reference the same
embedded ml_w_att__power_01_01.mlsetup. Their embedded masks differ;
the TPP material also references an embedded GlobalNormal. Sharing the
setup does not mean these materials can be merged.

Audit v2 reads the verified preload handle representation and keeps the
older buffered reader for unambiguous buffered storage. For an Embedded
setup ref it looks for an exact filename in the containing mesh's
EmbeddedFiles rather than silently loading a standalone resource with
the same path. It reports names and structural keys when the embedded
format is unrecognized. The exact EmbeddedFiles serialization layout
has not yet been observed in the supplied export; the tested
FileName/Content shape is a provisional supported reader format.
The existing scope generator deliberately rejects embedded resources;
no generator changes until the native embedded layout is established.

## Scope of support

The user prefers ordinary interchangeable PowerModule items only, not
fixed iconic/baked geometry or hidden dummy attachments. The earlier Grad
record audit identifies the NoMuzzle blueprint variants; the current
SSPaletteItems.Scope() verifies attachment descriptors, exact owned slot
identity and supported record family but does not directly test a
removability flag. Establish the corresponding native eligibility for
muzzles before changing the UI. PowerModule identity reconciliation
already exists; do not introduce a separate refresh subsystem.

## Second offline audit: resolved materials and setups

The v2 user-run audit (2026-12-22) resolved all 79 material observations
as preloaded local instances, across the same 43 meshes. The embedded
layout is now confirmed: Data.EmbeddedFiles entries carry a typed
ResourcePath FileName and the resource chunk directly under Content.
All 28 housing material entries (two per provider) have a readable direct
multilayer setup, one distinct setup per housing. Ten setups are embedded
and four external (power_02, power_03, power_04, power_13).
Four unresolved external setup references in shadow meshes (power_11,
power_12, power_14, power_15) are outside the proposed recolour domain;
do not repair or reinterpret them.

For a satin gold finish, initial candidates are metal-family layers with
opacity >= .95 and no combined override, using the existing audit
heuristic. This yields 45 layer occurrences across 14 housing setups and
six distinct source templates. This is not a mask/geometry analysis;
thin wear, enamel, and metal accents may need visual refinement.
Preserve plastics, rubber, grunge, decals, shadow meshes and lower-opacity
layers initially.

| Model | Setup storage | Candidate gold layers (zero-based) |
| --- | --- | --- |
| power_01 | embedded | 0,1,2,3,4,5 |
| power_02 | external | 0,2,3 |
| power_03 | external | 0,1,2 |
| power_04 | external | 0,1,2 |
| power_05 | embedded | 0,1,4 |
| power_06 | embedded | 0,2,3,4 |
| power_07 | embedded | 0 |
| power_09 | embedded | 0,3,4,5,8,9 |
| power_10 | embedded | 0,1 |
| power_11 | embedded | 0 |
| power_12 | embedded | 0,1,2 |
| power_13 | external | 0,1,2 |
| power_14 | embedded | 0,1,2,3 |
| power_15 | embedded | 0,1,4 |

### Remaining pack experiment

All four silencer housing meshes have embedded mask and/or normal
resources. For power_02–04 the main material uses external setup and mask;
the TPP material uses embedded mask and GlobalNormal. For power_01 both
materials use the embedded setup and distinct embedded masks, with an
additional embedded TPP normal. Cloning the setup alone into a private
standalone resource is straightforward; moving the material instances
into standalone .mi files could break their containing-mesh embedded
references. Do not silently rewrite Embedded flags.

Community mesh-format documentation distinguishes preloaded material
arrays from non-preloaded arrays:
https://github.com/CDPR-Modding-Documentation/Cyberpunk-Modding-Docs/blob/main/for-mod-creators-theory/files-and-what-they-do/file-formats/3d-objects-.mesh-files/README.md
ArchiveXL appearance patching documentation describes adding new named
appearances and materials but does not establish that embedded
references in a new preloaded material resolve against the target mesh:
https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/core-mods-explained/archivexl/archivexl-resource-patching/archivexl-patching-appearances

Proposed proof of concept: a small private-provider power_02 gold
appearance with both new preloaded housing materials, an external
shared custom setup, and unchanged original mask/normal references.
Test compilation and cold in-game world and inventory rendering,
including LOD changes, native appearance and restore. If the merged
material cannot access the target's embedded payload, use explicitly
authored independent custom dependencies instead; quantify their size
before expanding the pack. Then validate power_01's embedded source
setup. No copying full geometry, no native provider modification,
no runtime material dependency resolution. No generator or runtime
change yet.

## Experimental gold generator

The user explicitly prefers broader gold coverage for this structural
exercise: opaque material layers in the housing's metal and plastic
families (including rubber), rather than metal alone. This supersedes
the metal-only candidate list above. The existing conservative
`suggest_layers` rule keeps reduced-opacity, unused, combined-override
and non-metal/plastic layers unchanged. Decal and shadow mesh resources
and FX components are not patched.

`res-packs/sss/generate-muzzle-pack.py` is a separate, opt-in trial
generator, defaulting to power_02, with power_01–04 available explicitly.
It reuses the established canonical tint helper, stores shared templates
and setups under sss_custom_muzzles, and creates a private appearance
provider plus explicit cosmetic TweakDB record per selected model.
It does not register scope manifest entries, implement a muzzle chooser,
or change existing scope output/install paths. For embedded setup
sources it reads the exact embedded chunk and emits the changed setup
as a private external resource.

The experimental patch introduces two local preloaded handles and one
new look on the native housing. It preserves all mask and normal
references, including their Embedded flags, but intentionally does
not copy their payloads. Whether compilation and ArchiveXL resolution
succeed in the game is unverified. No full mesh/model geometry is
serialized. The synthetic tests cover external/embedded setup sources,
gold on opaque rubber, unchanged partially opaque layers, separate
material masks, private providers and unchanged native input data.

Example (Linux, GAME set to the actual game directory):
```bash
python3 res-packs/sss/generate-muzzle-pack.py --game "$GAME" --models power_02
```

The separate output directory is res-packs/sss/build-muzzles; it must
not already exist. Install its archive and tweaks as a separate test
mod. Use explicit Items.SSS_w_silencer_02__sss_custom_pimp with the
intervention disabled for a conservative native-rendering control,
then inspect ten spawned native silencers manually. No scripted RNG
or deliberate LOD transition test is required by the user for this
exercise. Assess the visible housing in normal inventory/world and
whether explicit private selection remains separate from native items.
The generator does not yet support applying the finish to an existing
owned silencer in place; that is the subsequent runtime task.

## Rendering control: standalone material instances

The first experimental pack's cosmetic TweakDB record was registered
with inherited icon silencer_1, display name, item type, placement slot
and tags identical to the native record, plus the private provider and
custom visual tag. The user received a loot notification/ownership
indication but could not find the explicit cosmetic item in inventory.
This does not establish a missing TweakDB record or absent icon.

In the same test, the native power_02 housing in both world and inventory
exposed default and sss_custom_pimp; IronFixer.ChangeAppearance reported
changed, with both decal and shadow remaining at default. Native provider
17141112017771422370 and origin default remained unchanged. The user
confirmed the gold housing was invisible after the in-place change.
Component-level success is not a rendering guarantee.

The revised generator uses the same standard externalMaterials/standalone
.mi patch representation as scopes. It creates a new primary housing
material linked to the private gold setup, retaining its native
external mask. The TPP material has embedded mask/normal dependencies and
is therefore reused by its original material name, not detached from its
native container. No embedded flag is silently changed. The trial is
limited to power_02–04, which have a suitable externalizable main material;
power_01 is excluded because its main mask is embedded. The generator
requires exactly one new and one retained material per housing. This
supersedes the original two-preloaded-material experiment and does not
attempt to solve the explicit cosmetic item's inventory presentation.

Build into a fresh output directory and replace the old experimental
muzzle pack rather than installing both. Repeat the native silencer
in-place test first. No additional scripted RNG, LOD or runtime
integration changes until this rendering control passes.

## Rendering control passed: primary external material

On 2026-12-22 the user rebuilt the revised standalone .mi trial and
repeated the same native Silencer 02 in-place application. Both world
and inventory housing w_att__power_02_010631 exposed default and
sss_custom_pimp, reported before default, after sss_custom_pimp and
result changed. Decal w_att__power_02_01_decal_01 and shadow
w_att__power_02_0488 exposed only default and were not altered.
Both retained native origin default and provider 17141112017771422370.
The user confirmed correct gold rendering and supplied an inventory
puppet screenshot showing the gold housing.

The control supports the standard externalMaterials/standalone .mi
patch representation for the primary housing of power_02; the TPP
assignment was deliberately left native. It does not show that an
embedded-only mask could be used as a standalone dependency, nor does
it establish a general preload-merging failure mechanism. No deliberate
LOD or restore rendering capture was supplied. The cosmetic item
record is registered but the explicit variant still cannot be located
in inventory; its private provider has not been positively observed
on an installed explicit cosmetic item. Native appearance-pool
separation follows the construction but is not yet demonstrated by the
planned manual spawn control.

The in-place result is sufficient to continue developing relative
provider/capability-based attachment application independently of the
explicit item's UI presentation. Preserve the actual owned item and its
native provider; use the cosmetic record as selection metadata, not
a mandatory inventory replacement. Establish ordinary swappable muzzle
eligibility based on actual slot data and supported records before
exposing a picker. Do not equate every Muzzle binding with a detachable
PowerModule. Keep future offline dependency handling separate from
runtime material resolution.


## Shared attachment runtime and picker integration

The scope and muzzle clients now instantiate the same attachment finish
runtime and call the same IronFixer relative provider/binding resolver.
The scope profile retains the existing variant IDs, native aliases and
saved selection format. The muzzle profile recognizes only the audited
ordinary Silencer 02–04 records (and known stock quality suffixes).
The exact owned PowerModule slot is the logical source for muzzle
selection; the mounted Muzzle anchor and matching origin and binding
identify visual components. There are no mesh hash lists, resource
dependency traversal or runtime material generation. Components lacking
the desired appearance return to their relative native appearance or
default, like scopes.

The existing REDscript scope storage class and persistent arrays are
retained and also hold muzzle choices by original part ItemID. Each
attachment retains its own finish when moved to another weapon. Preview
refresh validates owned composition before reconciling weapon, scope and
muzzle together; replacing a previously skinned attachment can force a
native copy rebuild. Both runtime clients wake on existing native/UI
signals; idle ticks perform no reads. The compact inventory palette now
supports a muzzle tab on the actual fitted item tile when a supported
record and a declared look exist. No custom UI is shown for empty slots
or unsupported muzzle models. The stock-record allowlist and real
attachment tile are the eligibility gate, not a universal removability
classifier for arbitrary modded or fixed parts.

In the initial integration the muzzle generator emitted a separate additive
SkinShaker.customMuzzleLookNames manifest (superseded below). Existing archive and material
assets need not change; the manifest is selection metadata, not a
dependency or a spawned replacement item. The explicit cosmetic item's
inventory presentation is still unverified and is not required by the
runtime. A previously built power_02 pack can be reused by adding only
the new manifest, or rebuilt.

Game-independent tests exercise the shared resolver with independent
scope/muzzle selections, stale same-model instances, restoration,
unchanged nonparticipating meshes, idle ticks, exact palette commands and
a muzzle-only stale-copy refresh. REDscript compilation and the new UI
and lifecycle path still require in-game regression testing, including
save/load and moving the part between weapons. Power_03–04 material
rendering and native RNG isolation have not yet been visually confirmed.


## Unified attachment catalogue (clean pre-release schema)

The initial separate scope/muzzle name indexes and inferred cosmetic
record-name relationships have been superseded. Both generators append to
`SkinShaker.attachmentLookNames` and emit an explicit string
`.skinShakerSource` flat (exact canonical native record) plus an optional
`.skinShakerLabel` flat. The sole visualTags entry supplies the actual
appearance name. Record IDs, provider aliases and visual tags need not obey
a SkinShaker namespace or share substrings. Generated pack IDs stay stable
for reproducible builds only.

REDscript owns the single source/catalogue validation path for both the
GUI and CET. Known native quality aliases map by exact TweakDBID to their
canonical source; stronger scope tiers retain distinct sources. Stock
native scope choices use `native:attachment:<tag>`; redundant SCP scope
donors no longer appear as alternate choices. Their native appearances
remain selectable with the stock icon. Weapon donors now use the same explicit registration approach; see [appearance pack contract](appearance-pack-contract.md).
Pack provenance is displayed as PACK rather than claiming an SSS prefix.
IronFixer does not classify record/tag strings or native origin names;
it only accepts the mounted structural provider and mesh capabilities,
using the existing per-model native appearance aliases where needed.

The new SSRuntimeAttachmentSystem stores just the original attachment
ItemID and opaque selection ID as a persistent CName (the in-game compiler
rejects persistent array<String>). Native choice keys are reconstructed from
the catalogue and pack names from the live manifest on read, rather than
relying on a dynamically interned string surviving a cold start. Save/load
validation of this representation is still pending. Old experimental attachment preferences
are deliberately unsupported. Test from a clean save and replace old
runtime and pack installations. Both compact pickers send a common
attachment command; there is no separate experimental muzzle profile.
This is a catalogue/persistence refactor, not a change to the tested
standalone material-instance layout or native RNG isolation.

## First-application material cache experiment (2026-12-23)

All three generated gold silencer records (power_02–04) were registered
and discoverable through the common attachment catalogue; power_01 has no
custom declaration and is a negative control. A mounted power_04 stored
its expected selection and its housing reported sss_custom_pimp. Live
mesh inspections of power_02–04 showed the correct custom housing
assignment, retained native LOD material and unchanged decal/shadow
components. The live resource view reported local material entries and
no external material array, even when gold rendered. This view alone is
not proof that the generated external references failed.

For power_03, the same instance and mesh material catalogue were observed
across default/custom/default/custom transitions; gold eventually rendered
after reselection. A cold-load trial starting with a holstered, unmodified
weapon and an unattached silencer initially showed no gold. In the world,
the housing already reported the chosen appearance. An explicit
IronFixer forced refresh (ResetMaterialCache followed by ChangeAppearance
of the already-selected appearance) restored visible gold. Inventory
initially reported default, but later the owned, preview transaction and
preview entity all agreed on the exact muzzle ItemID and saved finish.
The direct resolver reported four unchanged components; the same forced
refresh then restored visible gold in inventory too.

The observed recovery supports testing material cache invalidation rather
than introducing pack-specific logic or loosening preview identity
checks. The experiment changes the shared component primitive to reset
the material cache immediately before a real appearance transition or
an explicit forced refresh. Unchanged ordinary reconciliation performs
neither operation. A single pre-transition reset has not yet been
validated live; the successful manual control reset and reapplied an
already-selected appearance. Cold first application, restoration,
saved-finish loading and ordinary scope/weapon regression tests remain
necessary before treating the experiment as conclusive.

### Synchronous selected-bank refresh

The single pre-transition invalidation was tested in-game and did not
fix the cold first application. Repeated inventory weapon selection
also left the housing black despite both live entities reporting the
custom appearance. Forcing the already-selected appearance again in
inventory immediately restored visible gold.

A subsequent cold-start manual control on an unskinned inventory
housing called the current component primitive and immediately called
it again with force=true, without storing a preference or yielding.
Both calls returned changed, and the user confirmed visible gold.
This establishes a successful synchronous sequence for the tested
muzzle: reset, change, reset, change. The shared primitive now implements
that sequence for synchronous appearance transitions; explicit same-look
refreshes perform only one reset/change and ordinary unchanged
reconciliation remains a no-op. Neither a rejected first pass nor an
explicitly nonblocking caller receives a second pass. A second-pass
failure is reported rather than silently treated as full success.

No provider-specific branches, cache polling or delayed reconciliation
were introduced. Automatic first application and regression testing
through the updated runtime are still pending; the manual inventory
control confirms the sequence, not every weapon or material bank.

### Cold first-application follow-up: material readiness

The automatic two-pass refresh did not fix the cold first application.
The manual forced same-look refresh also failed in a later trial; the
previous successes therefore do not establish that cache invalidation
alone is sufficient. Weapon switching had been associated with recovery,
which motivated a test of resource readiness before the first change.

The user explicitly requested the generated power_03 gold housing material
instance (.mi) through the resource depot before selecting the cosmetic
finish, then reported that the first selection rendered gold. This is
positive evidence for targeted material preparation, not proof of the
exact missing dependency or that every model behaves identically. The
successful trial still used the experimental refresh implementation.

Restore the pre-experiment component primitive: one ChangeAppearance for
a changed look; no operation for an ordinary unchanged look; one explicit
cache reset and one ChangeAppearance for a forced same-look refresh.
Both experimental unconditional cache-reset and double-change behaviors
are removed so that subsequent readiness trials have a clean baseline.
No automatic resource loading or readiness gate is added yet. Repeat the
cold control without and with the material preload on this baseline to
isolate its effect. Investigate actual material references on the live
CMesh before adding an on-demand preparation path.

### Destination appearance cache reset (2026-12-23)

Further trials on the single-pass baseline showed that preloading the .mi
alone did not guarantee gold; resetting and reapplying the selected look
could recover it. The before/after inventory snapshots retained the same
entity, 44 mesh components, housing mesh hash, appearance, mesh chunk mask
and enabled state. The apparent extra geometry was not a new component.
Inventory also sometimes still reported default while the world entity
reported the requested look; that is a separate reconciliation observation.

The live merged housing material entry initially reported a zero material
path hash, despite having a handle. Once resolved, its path hash was
2674166307568132645, exactly matching the requested standalone gold .mi.
Native embedded materials also reported zero hashes; zero alone is not
a general material readiness test. A subsequent cold trial recovered gold
by forcing the selected appearance without any explicit resource load,
with the same final material path hash. ArchiveXL can resolve it itself.

Codeware exposes meshMeshAppearance.ResetMaterialCache on the destination
appearance object, not just IComponent.ResetMaterialCache on the currently
selected appearance. Its native implementation waits on that appearance's
material job and clears its cached material data. See
https://github.com/psiberx/cp2077-codeware/blob/026564c1b5b82fc1f2417ea6645b66b9d3d6e283/src/App/Mesh/MeshAppearanceEx.hpp
and ArchiveXL's MeshExtension (v1.27.4), which resolves patched material
entries through its own job queue.

A clean cold-start CET test selected the inventory housing's native
meshMeshAppearance named sss_custom_pimp, reset its cache directly while
the component still reported default, and called the original single-pass
Iron.applyComponent. The user reported gold immediately, with the expected
material path hash and without preloading, delays, or a second refresh.

The common component primitive now resets the named destination bank before
one ChangeAppearance. Ordinary unchanged requests still do nothing; forced
same-look refreshes reset that same destination. If the live catalogue is
unavailable or the destination cannot be found, retain the previous native
application path (including the component cache reset for explicit same-look
force). This avoids rejecting decal or other native transitions solely
because a newly assigned mesh is not readable yet. No readiness heuristic,
new resource loads, callbacks, polling or pack-specific branches are added.
The successful manual cold trial is evidence for the power_03 case; live
regression testing of the integrated path on all models is still required.

### Inventory reconciliation while a reconstruction lease is pending

The integrated destination-cache implementation produced gold in the world
while the inventory housing still reported default, despite both observing
the resolved custom material hash. Re-entering inventory applied gold.
The user then reproduced the distinction with the world weapon drawn
(initial preview default) versus holstered (preview gold on first selection).
In the failing inventory state, the owned, preview transaction and preview
entity muzzle all reported the exact same ItemID and combined hash
2311275508488225571, with the same stored gold preference. Attachment job
status was native-aborted (timeout), stage inspect, pending false. This
supports an orchestration failure independently of material invalidation.

The shared scope/muzzle cosmetic reconciler previously returned early if
the matched owned weapon had a pending native attachment reconstruction
lease, even if both native preview part observations already agreed. Job
completion only invalidated reconciliation on success, so a timeout could
leave the preview unskinned until the next inventory event. The pending
lease check is removed from the cosmetic path: exact owned/transaction/entity
part identity, preview source matching, provider and appearance checks
remain unchanged. The lease still owns native rebuild/retirement and is not
completed or restarted by cosmetic changes. A terminal native abort now
signals one ordinary reconciliation, just as successful completion does;
explicit cancellation remains idle. No new timers, polling or retries are
introduced. The existing native lease deadline remains for cleanup.
Subsequent live testing confirmed gold in the previously failing drawn-weapon
case; the later readiness guard received a successful cold-load smoke test
(see below).

### Native slot readiness before ordinary cosmetic reconciliation

After removing the reconstruction lease gate, the user confirmed the muzzle
was golden, including the previously failing drawn-weapon case. One cold
inventory entry briefly stalled its loading animation; exiting and reentering
recovered. No reproducible causal link to SkinShaker was established.

Ordinary scope/muzzle reconciliation now requires an attached inventory
puppet, a definitive false result from TransactionSystem.IsSlotSpawningAnyItem
for WeaponRight, and an attached preview weapon before reading its part data
or touching mesh components. Missing or unknown readiness is not permission
to apply. World cosmetic reconciliation remains independent. The identity
checks and the native reconstruction job's explicit readiness path are
unchanged. No event is synthesized, and the worker does not mark itself dirty
when it defers. Existing menu, selection, and assembly signals can awaken it.

runtime_event_status().preview reports each attachment role's latest ordinary
reconciliation outcome (e.g. slot-spawning, puppet-unavailable, weapon-detached,
identity-unresolved, eligible). Eligible means that the readiness and identity
gates passed, not that any mesh was changed. Idle session cancellation clears
the last observation. This is diagnostic state only, with no new engine reads
when queried. Tests model early and late events, a pending reconstruction
lease, unchanged appearances, and zero retry work while awaiting another event.

This is a defensive change, not proof of the cause of the inventory stall.
If a native assembly callback occurs before the slot is published and is
filtered out, the next existing eligible event is needed; no speculative
timer or additional callback was introduced.

### Live checkpoint (2026-12-23)

After the readiness change (fd3592b), the user reported normal operation
and a successful quick cold-load silencer test. Mark the targeted runtime
smoke test checked. The earlier inventory loading stall was not reproduced
or causally attributed; exact callback order remains unknown. Reopen that
investigation only if it recurs. This is not exhaustive model, weapon or
attachment-swap coverage. Keep the existing identity and readiness checks
and event-only dispatch.
