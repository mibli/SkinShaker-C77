# Donor-independent appearance discovery — runtime evidence

2026-12-21, post cc97ecb. Companion to [appearance model](weapon-appearance-model.md)
and [executor evidence](weapon-reconciliation-executor-evidence.md). Observations
are not claims of the engine's exact selection algorithm. Automatic intervention
was off; Inventory Free View was active in this environment.

## E-D1 — standalone construction

Called the exposed dynamic entity creation API with the Panam item record,
nonpersistent flags, position near player. GetEntity returned nil; DeleteEntity
returned false. The observer recorded 73 native events (332 ignored nonweapon
lifecycle events); no extracted/new Panam weapon was identified. This does
not establish which prerequisite failed or that every dynamic spawn is
incapable of creating a weapon.

## E-D2 — preview generated from record, attached to puppet

Called ItemID.FromTDBID, CreatePreviewItemID and GivePreviewItemByItemID
with Items.Preset_Grad_Panam and inventory puppet. Quantity for generated
preview ID: player 0, puppet 1. This was independent from the owned Panam
instance in slot 3, not proof of cold-resource independence. Saved original
Military preview ID, detached from puppet only, attached generated preview.
Host 10107618, new entity 10107966, combined hash 13702036012785268952,
seed 3946323578. One reported logical part (WeaponRight referencing own
record/hash); 41 components, including Panam body, integrated scope,
silencer and both Panam decal components. Tester saw Panam.
Detach, remove generated preview, quantity zero; original preview quantity
one; restoring original slot accepted. No permanent gameplay item granted.

## E-D3 — standard preview

Generated Items.Preset_Grad_Default, hash 13791452466066910632, seed
3145689166. Before attachment, one self WeaponRight logical part; Receiver,
Magazine, MagazineEmpty, Barrel, Scope reported empty. After attachment,
entity 10107968 had 31 components and one logical part, body/magazine/muzzle
present, no scope component. Origin 18409553461461911675/default, body and
magazine mesh appearances default, muzzle mesh appearance buck.
Tester saw forest green. Attempted ChangeItemAppearanceByName(neon2) on
detached generated preview then attached again; entity 10107969 still
reported origin default, 31 components, transaction/entity appearance None.
No conclusion that the API is ineffective in every context.

## E-D4 — isolated record selector matrix

Cloned Items.Preset_Grad_Default to Items.IF_Discovery_Grad. Original selectors
untouched. Generated preview on puppet; entity 10107970, hash 4266044476723766459,
seed 1233580381; 31 components and same observed visual descriptors as
generated Default Grad. Clone name itself did not prevent resolution
in this experiment.

Changed clone visualTags to Neon, keeping original appearanceName, and
generated a new preview: hash 4430704614060396043, seed 2486197660, entity
10107971. Origin neon2, 31 components. Body, both magazine meshes, muzzle
neon2; base1_6836 mesh 16728943073573419778/default had chunk mask
18446744073709551613 (previously 18446744073709551615). Desired chunk masks
therefore matter independently from appearance names. Tester saw Neon2.

A-B-A using same cloned record and same source/preview ItemID, with detach,
remove and recreate between stages:

| Entity | visualTags | appearanceName | observed definition | components |
| --- | --- | --- | --- | --- |
| 10107971 | Neon | original | neon2 | 31 |
| 10107972 | Neon | neon1 | neon1 | 51 |
| 10107973 | Neon | restored original | neon2 | 31 |

All used hash 4430704614060396043 and seed 2486197660. Explicit selection
changed the resolved appearance without changing those identity fields.
Duplicate occurrences in the 51-component assembly include equal reported
name, CRUID, provider and appearance, not merely cross-provider overlap.
A new entity was observed per stage; do not describe the difference as
components necessarily accumulating on the same live entity.

Fresh clone Items.IF_Discovery_Grad_Explicit with Neon and neon1 set
before its first generation, hash 8535584261948596599, seed 2618980340,
entity 10107974: neon1, 51 components. Therefore prior construction of
the specific item is not necessary for the duplication.
Tester saw Neon1.

Removed visualTags from this second clone, retained explicit neon1 and
recreated same source/preview ID: entity 10107975, same hash/seed,
GetCurrentAppearanceName and transaction appearance both neon1, but only
11 nonvisual base components with no mesh appearances. Tester saw empty
hands ("Smooth Hands"). In this tested case a reported named appearance
does not establish the presence of a visual assembly. Compare earlier
explicit world appearance change experiment E05. The result supports
investigating the distinction between transaction/entity selectors and
tag-driven visual composition; it does not prove which internal code paths
or cache keys are used, which provider gets rendered, or that empty
visualTags alone produce Smooth Hands for all weapon families.

## E-D5 — record-derived Panam preview after restart, without owned iconic

After removing the two iconic presets from player inventory, equipping Liberty
and Overture in slots 2 and 3, saving and fully restarting, the player
quantity queries for Items.Preset_Grad_Panam and Items.Preset_Liberty_Dex
both returned zero. Created the Panam preview on the inventory puppet:
player quantity 0, puppet quantity 1 for the generated ID.
Host 10108153; hash 8237335280548012748; seed 1983077451.
Before attachment, the only logical part was the self WeaponRight item;
Receiver, IconicWeaponModLegendary, Magazine, MagazineEmpty, Barrel and
Scope were reported empty. After attaching, the visual entity 10108449
contained 41 components, including the integrated scope, silencer,
silencer decal and barrel decal, with origin 18409553461461911675/panam.
Generic entity and transaction appearance names were None.
The tester confirmed the model was visible.

Observer: 9 events, 0 drops/ignored nonweapon lifecycle events, intervention
false at start and end. The first two events concerned the detached
Military preview. Remaining events in recorded order:

| Phase | Entity ID reported | Component count |
| --- | --- | --- |
| Extract | 10108449 | unavailable (-1) |
| Assemble | 0 | 10 |
| Initialize | 10108449 | 10 |
| Attach | 10108449 | 11 |
| AfterAttach | 10108449 | 11 |
| Extract | 0 | unavailable (-1); custom group 0, definition panam, 30 components |
| Reassemble | 10108449 | 41 |

The second extraction group listed the scope, silencer and both decals
before the recorded populated Reassemble event. Its entity ID was zero;
association with the target is inferred from this controlled sequence,
definition and component correspondence, not established by ID alone.

This supports deferred visual composition after attachment in the tested
preview path. It does NOT establish that actual screen visibility is the
trigger, that assets were not preloaded, or that all preview paths require
rendering. Ownership of the iconic item was not required in this controlled
test. Direct resource-derived recipe generation is still open; E03 exposed
names/tags but not the cooked component data. Consider extracting value-only
recipes from public builder callbacks and comparing against completed live
descriptors; no opaque compiled data decoding or private API required.

## E-D6 — unowned Liberty Dex preview

In the same restarted session as E-D5, removed the temporary Panam preview
from the inventory puppet and created/attached a preview from
Items.Preset_Liberty_Dex. Host 10108153; entity 10108450; combined hash
14943141284013437079; seed 3107738132. The previously recorded player
quantity of this iconic preset was zero; the returned text report does not
include the new quantity-print command, so the exact generated ID quantity
at this stage is not independently recorded. The tester confirmed Dex
appeared. One self WeaponRight logical part; 37 components with provider
9110952330735885843/dex, body and both magazines using dex mesh appearances,
and four decal components (two magazine, two barrel). Generic appearance
getters were None.

Seven native events, no dropped or ignored events; intervention off.
Extract (entity 10108450), Assemble (entity 0, 10), Initialize (10),
Attach (11), AfterAttach (11), Extract (entity 0, custom definition dex,
26 components), Reassemble (entity 10108450, 37). As for E-D5, the later
extraction cannot be correlated by entity ID alone. The 26 extracted
components include both visual and nonvisual components; a visual
reconciliation plan must not treat the whole group as replaceable mesh data.
The report includes two StatsComponent occurrences with different CRUIDs
and origins, further illustrating why names alone are not unique.

## Research notes — public APIs and comparable mods

- Codeware wiki (https://github.com/psiberx/cp2077-codeware/wiki) documents
  Resource/Load and Resource/PostLoad as different phases, and Entity/Extract
  as extraction of .ent/.app parts. Resource post-processing access is a
  secondary read-only experiment, not evidence that cooked appearance
  components are exposed there.
- Codeware PlayerSystem implementation
  (https://github.com/psiberx/cp2077-codeware/blob/main/scripts/Player/PlayerSystem.reds)
  registers weak inventory and customization puppet references on
  OnPreviewInitialized and separately obtains the photo-mode puppet.
  Getter availability does not establish that a custom offscreen puppet is
  valid for inventory transactions or during initial session loading.
- Virtual Atelier (https://www.nexusmods.com/cyberpunk2077/mods/2987)
  exposes pre-purchase clothing and item previews. This demonstrates the
  user-facing preview use case but not its offscreen construction internals;
  no implementation-level confirmation here.
- Appearance Creator Mod release notes
  (https://github.com/DefectiveSoftworks/AppearanceCreatorMod/releases)
  describe reading CMesh.appearances through Codeware ResourceDepot, not
  obtaining complete compiled .app definitions.
- Virtual Car Dealer (https://www.nexusmods.com/cyberpunk2077/mods/4454)
  documents texture atlas-based vehicle previews; not evidence of live
  vehicle assembly. Vehicle Preview
  (https://www.nexusmods.com/cyberpunk2077/mods/39527) is another possible
  lead, implementation not verified.
- Codeware releases (https://github.com/psiberx/cp2077-codeware/releases)
  document Extract crash fixes in 1.21.5 and 1.21.6. This is not a diagnosis
  of our earlier crash. Keep builder and component access callback-local;
  store detached scalar values only; no custom DLL, memory access, or
  startup puppet spawning for the next experiment.

Priority: enhance callback-time read-only recipe observation and compare
against the exact subsequent populated preview. Do not select or mutate
a candidate based solely on shared template hash, bare name, event order,
or zero-ID extraction. Evaluate background preview hosting separately.

## E-D7 — targeted Codeware extraction probe, first runtime test

Implementation 4b1b694, compilation correction 302a0bf. The compiler rejected
the CET RTTI name entMeshComponent as a REDscript type; non-skinned rows
therefore retain identity/status only in this test. No native game objects
are retained by the new service; it is manually armed and read-only.
Controlled preview uses template, expected record when available, definition
and marker gates, permitting unattributed extraction groups. Strict world
also requires exact entity ID. Scanning is limited to 32 eligible extraction
callbacks, up to 32 groups per callback, 128 components per group, and
bounded captured groups. Strict mode is not runtime-tested yet.

Tester ran the controlled Dex preview test after recompiling. Report:
scanned=0, skipped identity=0, skipped budget=0, rows=1. The single row
was ReassembleExactItem for entity 10108448, Items.Preset_Liberty_Dex,
combined hash 6419294182555583636, template 13036079894144937951, 37
components. No ExtractCandidate row. The exact-item reassembly branch and
Lua report worked; we cannot infer that the extraction callback did not
fire, because the scanned counter increments only after early template,
record and custom-appearance gates. Resource reuse/caching, callback
timing, missing fields, or selector filtering remain distinct possibilities.

All ten reported skinned meshes, including four decals, had nonzero exact
mesh and origin hashes (origin 9110952330735885843/dex), full chunk mask
18446744073709551615, enabled skin and hard-parent binding, no parent slot,
LOD Appearance, enabled component, and reported identity transform
(0,0,0,0,0,0,1). This confirms those fields can be observed through the
script-side live callback; it does not establish their pre-reassembly values.
Name and CRUID each can repeat independently (e.g. StatsComponent name,
Magazine/MagazineReload CRUID). Preserve occurrences.

Next: optional bounded counters for callback entry and each early rejection
(template mismatch, record mismatch, lack of custom groups), without
enumerating rejected components. Compare a simultaneous short controlled
general observer trace if necessary. No change to world-mode acceptance
criteria solely to make the experiment produce output. The extraction
recipe comparison remains unverified. No further experiment requested
for this session.

## Next diagnostic — early extraction gates

Added bounded entry and rejection counters to the targeted probe without
relaxing the original capture criteria. An armed callback counts at most
4096 entries; after the cap it returns before reading the builder. Within
that window, separate counts distinguish missing builder, zero/other
template, different record, strict-world identity rejection, lack of
custom appearances, and exhausted capture budget. Empty record is counted
but is not a rejection in controlled preview. Group counters distinguish
missing/different definitions and missing component markers; these are
only inspected after the existing early gates. No rejected component
descriptors are stored. Counters are diagnostic, not causality or a
complete world-event census. All prior group/row/component budgets remain.

Next controlled test: arm after creating the preview ID but before
giving the temporary preview item to the puppet; attach it to the known
inventory slot, wait for the observed visual, and stop/export. This
covers preview generation as well as attachment. Do not interpret absence
of a candidate as proof of resource caching; compare counter results.
Runtime verification pending.

## E-D8 — targeted Dex record-gate result after complete restart

With e92e756, armed the probe before giving the temporary preview. The
tester reported a complete game restart. Two extraction callbacks entered,
both with the expected nonzero template hash, both rejected by the record
gate; scanned=0, other record=2, empty comparison=0. No budget cap reached.
Exact-item Reassemble observed entity 10108449, hash 4646827203099066570,
37 components; the same ten detailed skinned mesh descriptors as E-D7.
This demonstrates entry and early record rejection, not the actual
record values. Prior debug output had shown zero record labels for the
extraction callbacks; whether those IDs compare equal to a default
constructed ID, or whether the reported events carry those same values,
is unverified.

Next probe records up to sixteen scalar record comparisons for matching
templates (actual/expected ID, native validity, empty and expected
equality, entity ID, acceptance). Controlled preview treats a native
invalid record as an unattributed candidate, still requiring the
definition and marker gates. Strict world retains the previous record
and exact-entity gates; valid mismatches remain rejected in both modes.
No change to live capture or component intervention. Test pending.

## E-D9 — successful controlled extraction/live comparison, Dex

With 4568d59, the targeted probe observed two extraction entries, one
without custom appearances and one matching custom group. Both record
samples were invalid (displayed hash/length 0:0), and neither compared
equal to the default constructed TweakDBID nor the expected Dex record
710204950:24. This confirms why the previous gate rejected them despite
the zero debug representation. It does not expose the cause of the
native equality discrepancy. Strict world mode was not exercised.

The initial extract sample had entity 10108458; the matching appearance
extract had entity zero, group 0, definition dex, template
13036079894144937951. Exact-item Reassemble had entity 10108458,
record Items.Preset_Liberty_Dex, combined hash 11460423688807939608.

Compared the 26 extracted rows to 37 reassembled rows by multiset of
(name, class, CRUID), without assuming position. All 26 matched exactly
once; 11 additional live rows corresponded to previously observed base
components. No duplicate triple in this comparison. All ten skinned
mesh rows had equal mesh hash and mesh appearance, chunk mask, LOD,
enabled state, skin and parent flags/names/slot, and reported transform.
The only reported field difference on those meshes was provenance:
zero resource / None appearance at Extract, versus
9110952330735885843 / dex at Reassemble. Non-skinned rows matched the
limited identity/status descriptors; their detailed mesh fields were
not tested. This is strong correspondence in the controlled experiment,
not an independent entity attribution of the zero-ID group. It shows
that live component appearance provenance is populated between the
observations, not that extracting arbitrary cooked resources is possible.

Next control: repeat the same targeted test on an unowned Panam preview.
Compare exact occurrence descriptors and provider assignment; maintain
the strict-world gate. A value-only, validated discovery cache can use
exact live provenance as a separate observation instead of guessing it
from the extraction group. Persist only after comparison and independent
donor disposal/reconstruction tests.

## E-D10 — record-agnostic preview and resource presence (pending)

Explicit controlled-preview mode records native validity/equality but does
not reject any record ID. The normal preview and strict-world modes keep
E-D9 gates. Template, definition, marker and enumeration budgets still
apply; a matching extracted group remains an unattributed candidate.
Matched wrapper observations add resource-reference presence, resource
base/part types, appearance count, and definition resolved-dependency
count. Skinned rows record whether their meshResource reference is defined
in Extract, exact-item Reassemble, and (new mode only, maximum two rows)
exact-item AfterAttach. This observes reference availability, not loading
completion, render readiness, dependency contents or cache ownership.
No explicit resource loading, global resource callback, or intervention.

### E-D10 observations — two Panam runs

The normal preview probe (before 2acd028) and record-agnostic probe
(2acd028, after restart) each observed two extraction entries with invalid
0:0 records (neither equal to default nor to the expected record), one
without custom appearances and one matching panam group 0. No valid
mismatched record appeared; this does not demonstrate a behavioural
difference between record policies. Different exact preview identities:
normal entity 10108460 / item hash 17701131254917195515; record-agnostic
entity 10108454 / item hash 14902219613306805757.

Each extracted group contained 30 occurrences; each exact-item
Reassemble contained 41. Compared by multiset of name/class/CRUID:
30/30 extract occurrences matched in each run, with 11 additional live
base occurrences. Across runs both extraction and reassembly descriptor
multisets agreed on all shared reported fields. All 13 skinned mesh
descriptors agreed within each run except origin (0/None at extraction,
18409553461461911675/panam at reassembly). Non-skinned detailed fields
remain unobserved. The new meshResource presence field was false on
all 13 skinned rows at both extraction and Reassemble. This describes
the component reference, not depot loading or GPU readiness.

The new run recorded AfterAttachExactItem first, with 11 base
components (exactly the live-minus-extract identity multiset), then
ExtractCandidate (30), then ReassembleExactItem (41). The AfterAttach
row had the same entity and item ID as Reassemble. Thus AfterAttach
is not sufficient evidence of a populated appearance; no later
AfterAttach was observed in this run.

At the matched extraction group the wrapper resource reference was
defined, base entity type Rifle Sniper, part type None, appearance
count 11 and resolved-dependency count 8. This does not identify
dependency contents, prove immediate mesh-resource availability or
establish direct access to an arbitrary unloaded appearance definition.

### E-D11 — late inspection of the same Panam preview

After the visible preview was populated, a read-only CET inspection
guarded by entity ID 10108454 reported readable, non-nil userdata for
meshResource on all 13 named skinned components listed in E-D10. No
explicit mesh load was requested by the probe or the preview experiment.
This contrasts with all 13 being undefined in the REDscript Extract
and Reassemble callback reports. This supports automatic resource
resolution during natural preview construction, but the exact transition
is not observed. The reports use two API surfaces (REDscript IsDefined
versus CET field read); native handle validity and equivalence of those
tests have not been independently established. The late test guards
entity ID, not ItemID or occurrence CRUID; names and count match the
earlier report. No claim about cold depot load vs reuse or GPU readiness.

The behaviour of community-made resources remains untested. Being a
community resource alone is not evidence that manual loading is needed;
a resource declared in an engine-recognized appearance could behave the
same way, whereas components constructed/registered late may follow
a different initialization path (see addition experiments).

Next controls: inspect a properly declared community appearance through
the same natural preview lifecycle, and/or observe specifically targeted
provider resource callbacks to distinguish acquisition from initialization.
Do not infer that a loaded resource token initializes an arbitrary
component. No change to automatic intervention or strict-world selection.

## E-D12 — explicitly targeted resource callback control (pending)

After arming an inventory extraction run, optionally watch up to four
nonzero distinct resource hashes. Codeware Resource/Load and
Resource/PostLoad callbacks are registered with exact ResourceTarget.Path
targets (see Codeware wiki, lifecycle game events). Each path has its own
observer with first-event-per-phase scalar snapshots; no global resource
listener, depot access, cache eviction, jobs or retained resource refs.
The resource events provide path, resource reference presence, CMesh
and appearanceAppearanceResource type tests, plus appearance count and
base/part type if applicable. At each extraction/live capture report
which registered paths' first phase observations are already present.
This is a sampled observation, not a fully ordered cross-thread trace;
no event is not evidence that a resource is unloaded or unused. No
event by itself attributes a load to the preview item; target paths
can be shared. Native resource callback ordering and thread semantics
remain unverified in-game. Stop unregisters all watchers; next arm
clears prior observations and session end clears them too. Preview-only,
manual opt-in, strict world and automatic intervention unchanged.

Initial control: target known Panam provider 18409553461461911675 and
one or two Panam-specific mesh paths before generating the temporary
preview. Do not force a cache miss. SCP and SSS should be separate
controlled cases after known-path validation, not a general scan.

### E-D12 observations — Panam exact-path callbacks

With ca55024, all four watched resource paths produced both Load and
PostLoad observations; each event path matched its registered hash.
The provider 18409553461461911675 was a defined appearance resource
with 11 appearances, base entity type Rifle Sniper and part type None
in both phases. Each of the three exact mesh paths (4574579374953086221,
10960403972074090369, 16941283158854000379) was a defined CMesh, not an
appearance resource, in both phases.

For exact preview entity 10108449 / item hash 11172659769910478247,
the sampled lifecycle was:

| Capture | Component count | Provider Load/PostLoad seen | All three watched mesh Load/PostLoad seen |
| --- | ---: | --- | --- |
| AfterAttachExactItem | 11 | yes | no |
| ExtractCandidate (entity zero, definition panam) | 30 | yes | no |
| ReassembleExactItem | 41 | yes | yes |

All 13 skinned component meshResource references were undefined at
Extract and Reassemble (26 false observations total), even though all
three selected mesh resources had been observed in both loading phases
by Reassemble. This distinguishes resource acquisition/post-processing
from assignment of a component's own meshResource reference. Only
three of thirteen mesh paths were watched; no conclusion for the
others' load events. E-D11 late CET observations were on a different
run, not a late native reference measurement in E-D12.

These are first-event observations bound to exact paths, not exclusive
attribution to this preview or a total chronological event trace.
The provider observations were already visible at the earliest captured
attachment; the selected mesh observations first appeared in the
reassembly capture. No explicit load or eviction was requested.
Gate counters repeat the earlier two invalid record samples. Community
packs may have been enabled for this run, but the tested resource and
definition are the known Panam paths; no distinct SCP/SSS definition
was exercised. Next select a declared SCP donor from its record and
definition data rather than assuming an arbitrary appearance name;
repeat the same targeted observation before working on SSS.

### E-D13 — SCP Grad catalogue control (selector observation)

With SCP resources enabled, the existing Grad catalogue exposed eleven
SCP records. All declare appearanceResourceName Preset_Grad_Default;
their appearanceName and visualTags observations were:

| Record suffix (Items.SCP_Preset_Grad_) | appearanceName | visualTags |
| --- | --- | --- |
| Default__buck | buck | Buck_Grad |
| Default__default | default | Default |
| Default__panam | panam | Panam_Grad |
| Default__scav | scav | Scav_Grad |
| Default__soviet | soviet | AirDrop_Weapon |
| Military__military1 | military1 | Military |
| Military__military2 | military2 | Military |
| Neon__neon1 | neon1 | Neon |
| Neon__neon2 | neon2 | Neon |
| Pimp__pimp1 | pimp1 | Pimp |
| Pimp__pimp2 | pimp2 | Pimp |

This is a catalogue-filtered record observation, not an exhaustive
enumeration of SCP, not runtime provider resolution, and not proof
of that alias selecting a particular resource. First control:
SCP_Preset_Grad_Default__panam vs native Preset_Grad_Panam using the
same exact watched paths and marker as E-D12. This isolates a
pack-defined selector but does not demonstrate a custom mesh resource.
Explicit selectors plus tags have previously produced duplicate
occurrences (E-D4); record rather than normalize any duplicates.
Separate later control: find a genuinely community-defined provider
(e.g. a Kolac SCP finish from the catalogue/factory mapping) and
then an SSS scope. Hypothesis only: resource staging may serve
streaming, latency or LOD optimizations; no timings, workload sizes
or LOD-selection behaviour have been measured by E-D12.

### E-D13 runtime result — duplicate Panam groups and late native resource assignment

The SCP selector Items.SCP_Preset_Grad_Default__panam produced exact
preview entity 10108450, combined item hash 10050969447561000013,
seed 3516110648, host 10108153, template 13036079894144937951.
Three Extract entries, all invalid 0:0 record samples, one with no
custom appearances and two matching candidates (both zero entity ID,
group 0, panam). All four watched exact paths emitted both resource
phases. Provider observed by AfterAttach; the three selected meshes
not yet observed at first Extract, observed by second Extract.

| Capture | Components | Skinned meshResource present |
| --- | ---: | ---: |
| AfterAttachExactItem | 11 | not applicable |
| ExtractCandidate 1 | 30 | 0/13 |
| ExtractCandidate 2 | 30 | 0/13 |
| ReassembleExactItem 1 | 71 | 0/26 |
| ReassembleExactItem 2 | 71 | 26/26 |
| Final inventory snapshot | 71 | not measured by this snapshot |

Programmatic multiset comparison of (name,class,CRUID) and shared
reported descriptors: both 30-component extract groups identical to
each other and the E-D12 native Panam extract. Both 71-component
Reassemble rows have 30 distinct occurrence keys with multiplicity
two and 11 with multiplicity one. Ignoring origin and meshResource
presence, each Reassemble descriptor multiset exactly equals the
11 AfterAttach descriptors plus both extract descriptor multisets.
All 26 skinned occurrences report origin 18409553461461911675/panam
in both live rows, whereas both extraction groups report 0/None;
mesh paths, per-mesh appearances, masks, skinning, parents, transforms
and enabled state agree. The two Reassemble reports differ in the
meshResource presence field: first all false, later all true. This is
the same native IsDefined test in the same entity/session, unlike the
E-D11 cross-API comparison, and is stronger evidence of the reference
population transition during reassembly observations. No explicit load
issued by observer. Exact timing, why a second callback occurred,
whether rendering overlaps and whether these two extraction candidates
can independently be attributed to the item are still unknown.

Final inventory snapshot confirms 71 components on the same entity,
one self WeaponRight logical part, generic appearance and transaction
appearance None. No extra gameplay slots were evidenced. User did not
report visual flicker or appearance quality for this specimen; do not
infer a visual result from duplicate descriptors. Explicit name plus
tags correlates with duplicated groups (also E-D4); no claim that the
engine universally processes those selectors independently or that
SCP is faulty. Context may reuse or reload resources; target callback
events are not exclusively attributable to one item. This exercises
the pack-defined selector for a native provider, not a distinct custom
provider or custom mesh.

LOD is not a priority for the player-held/preview use case. No
measurement establishes whether LOD controls the observed mesh masks.
Retain existing descriptor fields; do not initiate an LOD research
branch. Next control: a genuinely community-defined appearance provider
or custom mesh, selected by actual record/factory evidence; then SSS
mesh-only housing appearance. Preserve multiplicity in source
observations; explicit policy for equivalent duplicates may later
be evaluated against actual rendering, not silently normalized.

## Open controls

- Clean up the generated preview and both cloned records before saving.
- Panam control completed (E-D5); test whether non-displayed construction or
  public builder APIs can expose equivalent component recipes.
- Dex control completed (E-D6); capture full callback-time recipe values and
  compare against its populated preview.
- Observe preview generation before attachment and callback-time resolution;
  no claim that the full visual entity exists prior to attaching.
- Preserve multiplicity and exact chunk masks in recipe discovery; unambiguous
  equivalent donor repetitions may be grouped as an explicit policy, but
  do not infer interchangeable roles or erase discrepancies.
- Compare exact-name / tag-only selection in other families and contexts.
  No broad visual-tag/seed mapping formula, no resource order winner inferred.
- Discovery helper and menu integration not yet implemented; no automatic
  lifecycle reapplication, forced reassembly or startup policy established.


## E-D14 — SCP custom Kolac

2026-12-21; branch checkpoint 09c26e5, runtime ca55024 per handoff. Tester reported the same game session as E-D13, SCP and SSS installed; automatic intervention false in baseline. No runtime code changes during this experiment.

### E-D14a — preliminary record-derived preview

Installed selectors: native Items.Preset_Kolac_Tiny_Mike has provider alias Preset_Kolac_Default, appearance None, visualTags Legendary. Items.SCPI_Preset_Kolac_Tiny_Mike__red and its Legendary variant exist with same provider alias, appearance scp_red, tag SCP_kolac_red. Repo ArchiveXL sidecar patches native Kolac overall and part .app resources. Custom overall patch path audited hash 15559140149244205838; native overall path from observed factory row 84 (base\\weapons\\firearms\\rifle_precision\\rostovic_kolac\\w_rifle_precision__rostovic_kolac.app) hash 10388207224056884307.

Generated temporary preview on original verified puppet 10108153; entity 10108451, exact combined hash 15591560767544739187, seed 3235750922, TDBID key 4093555616:38 (label unresolved in snapshot), template 13036079894144937951. User saw red rifle. Initially reported Grad-like stance, then explicitly withdrew because stance similarity made it unreliable; no stance finding. Snapshot 59 components: 11 origin 0/None; 48 origin 10388207224056884307/scp_red, 24 distinct full summary descriptors each with multiplicity two, including 22 skinned rows total. Four zero-mask occurrences (two distinct decal descriptors). Main body 3346094523780446897/legendary, legendary detail 11001139814591062511/default. Generic appearance getters None; one self WeaponRight item, no additional logical parts evidenced.

### E-D14b — repeat preview (not cold-load test)

Same item hash/seed and puppet, fresh entity 10108452; tester sees red Kolac again. Three Extract entries, all native invalid 0:0, none equal to default or expected record. One no-custom group, two matching zero-entity scp_red groups, each 24 components (11 skinned). Programmatic comparison: two extract descriptor multisets exactly identical; ignoring origin and meshResource presence, both 59-row Reassemble descriptor multisets equal 11 AfterAttach rows plus both extract groups. Both reassembly descriptive multisets match each other ignoring origin/presence; 22/22 skinned refs undefined at first, 22/22 defined at second. No inferred universal readiness from callback count. Final entity snapshot 59. No explicit load/eviction by watcher. At earliest captured AfterAttach provider phases seen, both selected mesh phase pairs seen by first Extract. Native provider path 10388207224056884307 produced Load (11 appearances) and PostLoad (12 appearances), both defined appearance resources Rifle Precision/None. Extract wrapper defined, appearance count 12, resolved dependencies count 15. Exact two mesh paths 3346094523780446897, 11001139814591062511 each produced both phases as CMesh. Custom patch path 15559140149244205838 had neither callback: no proof of absence/unloaded resource. The count change is observed; no claim that the exact added appearance is proven by count alone. Native live provider reports scp_red, consistent with applied patch.

Duplicate explanation remains open: Inventory Free View mod was active; tester recalls earlier Glitcher/overlap observations and suggests possible host/mod involvement. No evidence that callback counts prove duplicates, that each candidate independently belongs to one item, that explicit name plus tag is sole cause, or that overlap causes a visual artifact. Multiplicity established by actual descriptor multiset comparisons. No clean-mod A/B performed; not needed to advance value-only discovery. Next separate SSS mesh-only control, no automatic intervention or forced reconstruction.

## E-D15 — SSS housing

2026-12-21, same tester session, after cleanup of E-D14 Kolac and reattachment of original Military Grad preview. No runtime code changes during this experiment. Installed catalogue returns Items.SSS_w_att_scope_sniper_01__sss_custom_matte_black and Items.SSS_w_att_scope_sniper_01_legendary__sss_custom_matte_black, provider w_att__scope_sniper_01, appearanceName None, visualTags sss_custom_matte_black. Consistent with newer naming scheme; installed binary build version not established.

Military Grad preview entity 10108453 / host 10108153, hash 18420524535754705585, seed 2212566548, 57 components, five logical parts. Actual scope slot Items.w_att_scope_sniper_01 hash 7183465157955939711 seed 2040845723. Scope provider 11586683210468222389/pimp2. Exactly one of the two audited candidate housing hashes present/reported: occurrence 49 w_att__scope_sniper_01_010173, CRUID 1934183642611879940, mesh 4782958455151122365, mesh appearance pimp2, enabled, full mask, skinning and parent Scope. Other scope occurrences (including mesh 13507400248056350756/pimp2) were not inferred to be custom housing targets. Live CET c.meshResource.appearances reported 12 names: default, panam, buck, breakthrough, neon1, neon2, military1, military2, pimp1, pimp2, reed, sss_custom_matte_black. No explicit load request during this inspection. This proves exposure of the custom name in the already instantiated native housing mesh; not proof of correct material content or rendering. No custom scope record instantiated. Next controlled one-shot exact housing appearance change and restoration, compare complete value-only snapshots and visual result; no gameplay item or slot changes, no automatic intervention.

### E-D15b/c — one-shot appearance and coverage

Tester supplied before/after screenshots (first custom, second native); visually incomplete finish consistent with prior legacy skinning experiment. User hypothesizes overlapping geometry or conservative layer/component coverage; not established as a cause. Following read-only catalogue shows current pimp2 restored on both observed color-bearing components. Occurrence 49 native default/pimp2 declarations have 8 chunk assignments (including glass/decal/blocker and TPP housing), custom sss_custom_matte_black shows 9 entries (1–8 generated names sss_custom_matte_black_sniper_01_mat_0 through mat_7; entry #9 no resolved text). Unchanged vs replaced underlying material content not inferred from names. Actual chunk geometry and whether #9 is a valid assignment unknown. The observed installed all-generated material names differ from newer compact builder's usual native reuse, but actual build version not established. Occurrence 50 w_att__scope_sniper_01_5183, mesh 13507400248056350756, current pimp2, six chunks, first chunk differs between default (ml_w_att__scope_sniper_01_01_default_masksset) and pimp2 (pimp2); available 11 native appearances, no custom tag. Occurrence 56 mesh 18012601915233063778/default has housing-like material name and glass_inner, only default exposed. Other scope occurrences only default. No blanket scope role, overlap, visible surface, missing custom geometry or multilayer layer claim. SSS mesh coverage is demonstrably incomplete relative to two native pimp2-selectable meshes, but which rows are intended finish targets requires asset/visual validation. Core discovery test passed with visual caveat; defer authored scope coverage improvements separately. No saved data/slot mutations or automated reapplication.
