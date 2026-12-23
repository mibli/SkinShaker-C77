# Controlled appearance lifecycle experiments

This document separates proposed test protocols from recorded experimental evidence. Refer to
[the model](weapon-appearance-model.md), [prior lifecycle/evidence](weapon-appearance-evidence.md),
and [addition/suppression evidence](weapon-appearance-addition-probe.md).
Record actual callbacks and descriptor observations, not inferred rebuilds.
A changed entity ID establishes a different observed assembly, not how the
engine allocates or caches all resources. An unchanged entity ID does not rule
out reassembly or internal replacement. Callback coverage is sampled and
incomplete; no callback observed is not proof that nothing happened.

## L1: survival of separately identifiable render edits

Use the current Military Grad with the one-shot Panam addition and replacement
silencer from E44–E47 if still present. Do NOT rearm the addition probe. Ensure
SkinShaker engine intervention is off. Save a clean unmodified state for cleanup
before any experiment. Do not save an experimental assembly as a clean backup.

Establish four distinct sentinels on one drawn world assembly:
- Added Panam silencer decal present and enabled, restored original mask.
- Standard muzzle component hosts the Panam silencer mesh and default look.
- Standard Grad body component deliberately switches military1 -> military2.
- Original body decal chunkMask -> 0 and RefreshAppearance.
- Optional fifth sentinel: disable original independently installed scope decal
  via Toggle(false), if actually present; leave scope inventory item and
  material untouched. This tests enabled separately from chunkMask.

Capture the original state before the last edits and the fully modified state
afterwards. Do not equate missing output with an accepted edit. If any guard
fails, stop and report rather than silently accepting a different starting
state.

### Sequence and observations

1. While drawn: baseline modified world capture. Open inventory without
   selecting another item. Capture world and puppet explicitly. Exit inventory
   and capture world again. No expectation that the new decal appears on a
   separately assembled preview.
2. Switch weapon slots in-world, then back. Capture world after actual draw.
   Do not assume switching causes reassembly.
3. Unequip Military in inventory, exit, reopen inventory, re-equip Military,
   capture inventory and exit; capture world when drawn. This previously
   produced a new assembly in some trials; require event/entity evidence.
4. Only after inspecting results, consider separate game-save/reload or restart
   experiments. Reload clean before setting new sentinels if required; do not
   silently combine those tests with L1.

Use observer anchors at each stage and targeted snapshots of exact occurrence
names, preserving every matching occurrence (including duplicate preview
provider groups). Compare resource, provider, material, mask, enabled and
presence separately. Do not reduce the report to an item hash or the current
appearance name.

An occurrence may be absent from a preview because that context was never
modified. This is not a loss of world persistence. Record observed entity ID
and context with each sample. If a rebuilt assembly reverts only some fields,
that is a partial reset, not failure of all operations. The underlying TweakDB
record, item and logical slots must remain unmodified. Keep missing mesh and
name matches explicit. Do not enable the regular workers during collection.

## L1a — observed results (2026-12-21)

Evidence: observer report with 172 native events, 17 periodic samples, seven
manual anchors, and zero reported drops. Regular automatic intervention was
false at start and end. The initial world baseline had 39 components, so the
addition sentinel was not present there. The experiment proceeded with four
existing-component mutations instead. No save/reload was included.

Military Grad item hash 18420524535754705585, seed 2212566548, and template
13036079894144937951 remained constant across these snapshots.

| Anchor | World entity | Inventory entity | Count | Observed state |
|---|---|---|---|---|
| Modified baseline | 10105889 | — | 39 | Four mutations |
| Inventory opened / world | 10105889 | — | 39 | Four mutations retained |
| Inventory opened / puppet | — | 10105888 | 58 | Original four fields; added Panam decal |
| Inventory closed | 10105889 | — | 39 | Four mutations retained |
| Slot switch and return | 10105889 | — | 39 | Four mutations retained |
| Re-equipped / puppet | — | 10105933 | 57 | Original four fields; no added decal |
| Re-equipped / world | 10105934 | — | 39 | Original four fields; no added decal |

The four world edits were: base1_015286 mesh appearance military1 -> military2;
muzzle_brake0187 mesh 2464220224391066944/military1 ->
10960403972074090369/default; original body decal mask full -> zero;
original scope decal enabled true -> false. All survived inventory open/close
and slot switching and reverted on the newly observed world entity. The user
visually confirmed the original muzzle geometry was replaced by the Panam
silencer without noticeable overlap in this trial. The old component name,
CRUID, origin and root bindings remained; the separate Mesh2246 child was
still present. This is a mesh replacement, not addition of a silencer.
Scope geometry was unchanged; original scope look pimp2 remained.

Native events #101 Detach, #114 Attach and #115 AfterAttach identify the
same world entity during slot switching. #135 Detach and #136 Uninitialize
identify the old world entity during unequip/re-equip. #140–141 Extract and
#144–145 Initialize identify the new preview/world entities; #158–162
Reassemble on the new preview observed count 57; #163–167 Reassemble on
the new world observed count 39; #168–169 Attach/AfterAttach on the new
world observed 39. The callbacks are observations, not proof of all engine
internals. The five logical world parts and their seeds were unchanged;
the preview Receiver observation instead identifies the weapon preset.

### Unexpected preview addition and next experiment

The initial periodic sample (before the modified-baseline anchor) already
observed inventory entity 10105888 with 58 components, including one Panam
origin occurrence. Its explicit snapshot contains
w_rifle_sniper__techtronika_grad__base1_01_silencer_panam_decal4038,
mesh 16941283158854000379/default, origin 18409553461461911675/panam,
CRUID 2482202771793719300, enabled true, full mask, owner 10105888,
Barrel/Barrel binding. The world initial snapshot had 39 components and
no such occurrence. The new preview 10105933 has 57 and no introduced
decal. This demonstrates context-local presence and non-survival on this
new preview, not world-addition persistence.

Source inspection: IFWeaponAdditionProbe.Matches checks record, combined
item hash and template, not host/context; OnReassemble consumes the first
matching callback. Therefore the preview is an eligible destination despite
arming from a world entity. This explains a possible route for the observed
mis-target, but the observer started after registration; the probe's retained
registration rows are needed to verify the exact callback recipient and order.
Do not infer transfer of a component between world and preview. The enabled
preview occurrence is observed, not an attribution of who enabled it.

Before L1b, record the retained probe report and refine context-specific
targeting/verification. Never toggle an unowned or uninitialized component.
Do not rearm the existing item-only selector and assume the next matching
callback is the world. World addition survival still requires a verified
world addition baseline. Treat context plus observed assembly identity as
distinct from logical item identity when planning reconciliation; the
specific callback-time discriminator and safe execution timing need testing.

### Retained probe report — confirmation (2026-12-21)

TargetBaseline: world entity 10105786, 39 occurrences, no name/CRUID match.
ReassembleBefore: entity 10105888, 57, no match.
ConstructedBeforeRegistration: entity 10105888, resource present, disabled,
owner unavailable. ReassembleAfterRegistration: same entity, 58, one
name and CRUID match, resource present, disabled, owner unavailable.
Explicit world inspection: 10105889, 39, no match. The later L1a snapshot
identifies 10105888 as the inventory preview, with the added occurrence
enabled and owned. No AfterAttach row was retained; who or what enabled
the occurrence is not established by this report. Direct registration on
the preview, not transfer from the world, is confirmed.

### L1b preparation: callback-time context probe (implementation, not yet game-tested)

The explicit addition probe now defaults to world scope. ArmScoped supports
world, inventory and observe; the latter records matching Reassemble and
AfterAttach callbacks without mutation. It records both actual WeaponRight
slot occupants (player and Codeware inventory puppet) at callback time,
and the native ItemID Preview flag separately. Positive entity-ID equality
with exactly one slot classifies context; missing or ambiguous identity
never authorizes registration. A skipped candidate does not consume the
one-shot. No component count or callback order is used to classify context.
The 32-row bound and session-only cleanup remain. No automatic activation,
normal worker changes, DLL, offsets, or save-state changes. Source and
mock/static tests do not establish native callback-time availability or
REDscript compilation; verify the observe mode first. If slot identities
are not available, do not relax the gate: investigate a different exposed
ownership/binding signal or timing.

Future reconciliation may target all positively identified assemblies of
one logical item, but each must independently resolve context, resource
occurrences, readiness, and desired state. The probe remains one-shot in
write mode, not a multi-assembly production worker. No assumptions about
per-entity resource caching are introduced.

### L1b — read-only host-context experiment (2026-12-21)

Observation mode compiled and ran in-game. No new occurrence was registered
(added=false; all names/IDs matched 0/0). Baseline world 10106330, count 39,
world slot confirms identity, Preview flag false. Re-equipped preview entity
10106458: AfterAttach at count 11, then five Reassemble callbacks at count 57;
all positively identified by inventory slot, Preview=true. New entity
10106459: five Reassemble callbacks at count 39, world slot unavailable,
inventory slot still 10106458, Preview=false. Context therefore unknown at
all five callbacks, not world by inference. AfterAttach and manual world
inspection identify 10106459 by the world slot, Preview=false, count 39.
The preview inspection identifies 10106458, count 57. This verifies preview
slot targeting at Reassemble in this trial but not early world slot targeting.

Next experimental selector: exact-nonpreview. This is intentionally distinct
from the strict world and inventory host gates, which remain unchanged.
The operator must arm it explicitly from a positively identified nonpreview
world baseline. At Reassemble, require existing logical record/hash/template
match, full native ItemID equality against that baseline, Preview=false,
and no contradictory/ambiguous host context. An unknown host is accepted
only under this explicitly experimental item-identity selector. Record
exactItem and Preview separately at every row; the selector does not claim
ownership during early assembly. The first accepted candidate consumes the
probe, registers at most one disabled component, and records subsequent
AfterAttach context for that exact entity. Require explicit verification
of world identity, component owner, mesh resource and name/CRUID uniqueness
before manual enable. Do not equate exact ItemID/flag with host identity for
the general case. Unknown ownership, alternate assembly variants and
full-ID stability across reconstruction require further observation.
No change to automatic workers, persistence schema, or binary dependencies.

### L1b — exact-nonpreview registration observed (2026-12-21)

Operator reported three Grad weapons equipped and an additional inventory
exit/enter at the end of the sequence. Retained probe report:

| Phase | Entity | Context | Preview flag | Exact item | Component count | Name/ID matches | Component owner |
|---|---|---|---|---|---|---|---|
| TargetBaseline | 10106252 | world | false | true | 39 | 0/0 | unavailable |
| ReassembleBefore | 10106348 | unknown | false | true | 39 | 0/0 | unavailable |
| ConstructedBeforeRegistration | 10106348 | unknown | false | true | 39 | 0/0 | unavailable |
| ReassembleAfterRegistration | 10106348 | unknown | false | true | 40 | 1/1 | unavailable |
| AfterAttach | 10106348 | world | false | true | 40 | 1/1 | 10106348 |
| inventory inspection | 10106347 | inventory | true | false | 57 | 0/0 | unavailable |
| world inspection | 10106348 | world | false | true | 40 | 1/1 | 10106348 |

The preview slot identifies 10106347 during world Reassemble; the world
slot is unavailable then. AfterAttach and both inspections identify
10106348 as the world slot occupant and 10106347 as preview. The component
is disabled in every recorded row, and no Toggle was issued. Status:
exact nonpreview candidate confirmed world after attach; no toggle issued.
Thus full native ItemID equality against the armed world baseline succeeded
on this reconstructed world entity, but not on the preview. The candidate
registered one occurrence on the intended entity, whose ownership became
available after attachment. The report establishes the result for this
selected item and trial; it does not establish that all other Grad
assemblies were untouched (they were not individually inspected), that
native exact equality alone establishes player ownership, or that all
candidate entities are kept cached.

The extra reported inventory exit/enter is part of the manual sequence;
no separate anchor locates it precisely relative to the inspections.
Continue with fresh snapshots, live resource/owner/uniqueness checks
before manual enable, and independent measurements of added occurrence
survival. The compact summary omits mesh-resource presence, so it is not
by itself sufficient to authorize activation. Keep automatic intervention
off and do not rearm the addition probe for the persistence test.

### L1b — activated component lifecycle (2026-12-21)

Observer: 95 native events, 16 periodic samples, seven manual anchors,
zero reported drops; automatic intervention false at start and end.
The operator reported the final captures were out of order: world then
puppet. The manual anchors confirm both after native #95 (96.262 and
107.417 observer seconds). Analyze by observed entity/context, not assumed
sequence.

| Anchor | Context | Entity | Count | Added occurrence |
|---|---|---|---|---|
| Added component enabled | world | 10106348 | 40 | Enabled, owner 10106348 |
| Inventory opened / world | world | 10106348 | 40 | Preserved |
| Inventory opened / puppet | inventory | 10106347 | 57 | Absent |
| Inventory closed | world | 10106348 | 40 | Preserved |
| Slot switch and return | world | 10106348 | 40 | Preserved |
| Re-equipped / world | world | 10106369 | 39 | Absent |
| Re-equipped / puppet | inventory | 10106368 | 57 | Absent |

Added occurrence is w_rifle_sniper__techtronika_grad__base1_01_silencer_panam_decal4038,
mesh 16941283158854000379/default, origin 18409553461461911675/panam,
CRUID 2482202771793719300, Barrel/Barrel, full mask, enabled=true.
Comparing displayed world descriptor multisets after normalizing only
the owner entity ID: initial four world snapshots are identical; final
world snapshot differs only by the missing added occurrence. Logical
item hash 18420524535754705585, seed 2212566548 and template
13036079894144937951 remain constant. This is descriptor comparison,
not proof of all renderer or engine internal state.

#3 Detach world 10106348; #4–5 attach Neon world 10106254; #24–25
attach Panam world 10106255; #36–37 attach/after-attach same Military
world 10106348 with count 40. Preview switches produced new entities,
including Military preview 10106366, 57, with no added occurrence.
#63–64 detach/uninitialize old Military world 10106348; #83–87
Reassemble new Military world 10106369 with 39; #88–92 Reassemble
new preview 10106368 with 57; #93–94 world attach/after-attach 39.
In this trace world Reassemble preceded preview Reassemble, unlike
previous trials; do not rely on relative callback order.

The user did not notice the Panam silencer appear on slot 1. This was
an addition-only experiment of the Panam silencer *decal* occurrence,
not the silencer geometry replacement from E46/L1a; the standard
muzzle remained unchanged. Enabled/owned component presence is
verified, but the decal's individual visual contribution was not
established in this trial. Do not equate addition with visible geometry.

Conclusion for tested case: the initialized, enabled addition is
retained across inventory open/close and ordinary slot switching on
the same world entity; a new assembled entity lacks it with probe
disarmed. Separate preview has no added occurrence. No evidence of
transfer between contexts or of save/reload behavior. Combined with
L1a, this provides the observed reconstruction boundary for all
five tested runtime operations; future reconciliation must inspect
each context's live occurrences and plan independently.

## L2 — proposed combined render edit save / load / restart experiment

First preserve a separate clean backup save. Recreate the L1a four existing
component edits and the L1b world addition on a single verified Military
Grad entity; use a fresh explicitly armed exact-nonpreview probe, verify
registration and post-attachment ownership, then disarm. Keep regular
intervention disabled throughout. Verify all five sentinels by snapshot,
including distinct original muzzle replacement and additional decal.
Create a separate experimental manual save without overwriting the clean
backup; capture immediately after save (draw again if necessary and record
entity identity). Load that exact experimental save in the same game
process and capture the item, logical parts, world and preview assemblies.
Then fully exit the game and load the same experimental save again;
reinitialize diagnostics, confirm intervention remains disabled, and capture
both contexts. Do not write a replacement experimental save between loads,
or reapply any mutations after saving. Record any missing/changed entity,
item hash, context or sentinel rather than assuming reset. Session-scoped
observer/probe reports and Lua globals may not survive loading/restarting:
export the baseline immediately, and treat these as separate observations.
Use the clean backup for recovery. No claims of persistence before results.

Clarification to L1b: the user performed the final steps out of order
(world capture before puppet). The different observed callback ordering
was under different/manual action sequences, not a controlled demonstration
of nondeterministic callback order under identical conditions.

### L2 — observed save / reload results (2026-12-21)

World baseline and immediately-after-save snapshots: entity 10106386,
40 components, all five sentinels present (body military2, muzzle mesh
10960403972074090369/default, original body decal mask 0, original scope
decal disabled, added Panam silencer decal enabled). Complete reports
are identical apart from heading: no observed save-induced descriptor
change.

The same-process reload and cold restart reports labeled / puppet both
show inventory host 10106570, entity 10106766, 57 components, base
military1 weapon descriptors, original muzzle, full body decal mask,
enabled scope decal and no added decal. They differ in preview Receiver
part combined hash (7596800559439849276 vs 15285096325229557776).
Matching entity IDs across process/session observations are not proof of
same live object or cache. No separately labeled same-process world
snapshot was provided. Operator reported that modifications appeared
not to survive same-session reload; record this as operator observation,
not a verified same-process world descriptor comparison.

Follow-up world snapshot after reported restart: entity 10106765,
39 components, original body military1, muzzle 2464220224391066944/military1,
full body decal mask, enabled scope decal, no additional Panam decal.
World logical item hash 18420524535754705585, RNG seed 2212566548,
template 13036079894144937951 and all five logical attachment hashes/seeds
match original world baseline. Normalizing owner entity ID only, the
39 displayed descriptors equal the reconstructed world snapshot from L1a;
versus pre-save modified world there are five removed descriptors and
four added descriptors (four restored fields and one absent occurrence).
No save-induced loss observed; no runtime edit retained in observed
post-restart world. The operator initialized lifecycle capture near end
of loading; initial callbacks may have been missed. Snapshot establishes
resulting state, not exact assembly callback ordering/timing on load.
No claim about persisted engine internals beyond these observations.

For reconciliation design: persist desired appearance intent independently
of transient entity identities/handles. Re-resolve live occurrences on
each reconstructed assembly and after reload, keep world/preview
independent, inspect before acting, and preserve the already-correct
state on slot switching. Startup/restore must handle already-assembled
entities; a late observer cannot assume it received every Reassemble
callback. Correct registration/activation route for missing additions on
already assembled objects remains a separate problem; do not treat unsafe
orphan activation as a fallback. No automatic executor authorized by
this evidence alone.
