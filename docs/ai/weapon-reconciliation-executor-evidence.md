# Manual reconciliation executor — runtime evidence

2026-12-21, first live test of the [manual executor](weapon-reconciliation-executor.md)
at d78c65e. Legacy intervention switches remained off. This is a record of
observations, not a definition of engine semantics.

## E-L3: Military Grad -> Overwatch visual reconciliation

World target: Items.Preset_Grad_Military, combined hash 18420524535754705585,
seed 2212566548, entity 10107256 (39 components). Donor:
Items.Preset_Grad_Panam, hash 4508137447811098862, seed 3417559392,
entity 10107259 (41 components). Both reported template 13036079894144937951.

An explicit five-operation plan prepared the resources while the donor was
drawn, armed the exact-nonpreview addition for the target, and allowed a
natural unequip/re-equip reconstruction. New world entity 10107385 had 40
components after the one-shot registration; AfterAttach reported the new
component owned by that entity, meshResourcePresent=true, enabled=false.
The executor then reported all five operations applied on entity 10107385:

| Target occurrence | Operation | Observed state |
|---|---|---|
| base1_015286 | material copy | mesh 14768798123914893417, military1 -> panam |
| muzzle_brake0187 | mesh copy | 2464220224391066944/military1 -> 10960403972074090369/default |
| base1_01_decal_d01_default3123 | hide-mask | original mask -> 0; refresh returned true |
| scope_sniper_01_01_decal_militech7617 | toggle | enabled true -> false |
| base1_01_silencer_panam_decal4038 | add/activate | mesh 16941283158854000379/default, enabled false -> true |

The tester saw the Panam visual result but reported the barrel graphic near
the identification tag missing. This was an intentionally omitted
substitution, not evidence that the registered silencer decal was invisible.
Switching to slot 3 (original Overwatch) and back preserved the modified
appearance; subsequent snapshots still report entity 10107385.

A second explicit copy plan on the already reconciled target replaced the
barrel decal mesh 2352381362644171245 with 4574579374953086221/default.
The original native chunk mask was then restored and RefreshAppearance
called. The final snapshot confirms the restored full mask, same entity and
logical item, 40 components, and unchanged original decal name, CRUID
2049129480487579652, origin 6100488538727095390/military1, and Barrel
skinning and parent. Tester confirmed the missing barrel graphic appeared.

The tester also explicitly confirmed the original Panam graphic visible
on the silencer of the modified weapon. The matching added component is
enabled, with full mask, owner 10107385, origin
18409553461461911675/panam, CRUID 2482202771793719300 and Barrel bindings.
This is the first visual confirmation of the silencer graphic in this
executor experiment. Attribution solely to the added component is not
established without an isolated visibility comparison. The exact mesh
responsible for the identification-tag engraving likewise remains unverified.

Scope material was deliberately left pimp2; the muzzle replacement kept
its original root bindings, and the original Mesh2246 child remained.
The result is a visually satisfactory selected reconciliation, not a
claim that the two assemblies are identical or all donor components
are reproduced. No forced reassembly, inventory write, persistence or
automatic reapplication was tested here.

## E-L4: Inventory overlapping occurrences and identity

The tester's Inventory Free View mod was active. Its effects on assembly
construction, duplicate components, and lifecycle timing are unverified;
repeat with the mod disabled as a controlled comparison in the future.

Inventory host 10107061: Military preview 10107421 (57 components), Panam
preview 10107438 (41). Both use the same weapon template as E-L3. The target
contains two occurrences of the body, barrel decal and muzzle, with equal
names and CRUIDs but different reported providers (18409553461461911675 and
6100488538727095390). Nine overlap candidates were reported. The donor
has one body, decal and silencer occurrence from its monolithic provider.

After switching back from the donor, target preview 10107440 still had
57 components and the same weapon record/hash/seed, host and four nonreceiver
part identities. The Receiver record and seed stayed the same, but its
combined hash changed from 11182783976407603124 to 6554480042933915288.
Both initial executor plans returned target-changed with zero native calls.
The strict logical-parts guard includes combined hashes. Recapturing the
current target and rebuilding the plan allowed the single body copy to
succeed, then the coordinated pass returned unchanged for #21 and applied
for #39 on the same entity. This observation does not establish why the
Receiver hash changed; do not globally discard part identity.

Coordinated copies of both muzzle and barrel decal occurrences succeeded
on entity 10107440. Both body occurrences reported panam, both muzzle
occurrences mesh 10960403972074090369/default, both barrel decal occurrences
mesh 4574579374953086221/default. The tester observed the Panam visual result
including body stickers and identification detail, no obvious flicker
(single or coordinated; subtle color differences may make flicker difficult
to see), and reported uncertainty about the absent silencer sticker.
No silencer decal component was present in that snapshot. Temporarily
disabling the selected separate barrel-provider body, muzzle and decal
occurrences produced no visually noticeable difference according to the
tester. This is not a general proof that all overlapping components can
be suppressed, nor that all occurrences were rendered.

## E-L5: Inventory natural reconstruction and addition

Using the original Panam world donor's silencer decal, called the existing
native ArmScoped API against the actual selected Military preview, with
scope inventory. Baseline preview 10107448: Preview flag true, exact native
item equality true, 57 components, no matching addition. The world entity
remained 10107385. Closing/reopening inventory alone yielded the same preview
entity and no recorded matching Reassemble callback. Switching to Overwatch
and opening inventory, then switching back to Military and opening inventory,
yielded new preview 10107453. ReassembleBefore reported inventory context,
Preview flag true, exact native item equality true, and 57 components.
Registration increased the count to 58, matching name and CRUID once,
owner unavailable, enabled false.

At later explicit inventory inspection (no AfterAttach row was recorded)
the new component had owner 10107453, meshResourcePresent=true, enabled=true.
No explicit activation was called. Native probe status still read
registered disabled; initialization unverified. Distinguish this status
from the positively observed later fields. The operation or lifecycle stage
responsible for enabling the component is not established.

The fresh target capture showed six original selected body/muzzle/decal
occurrences still in their Military state. Reapplying the six explicit
copy choices produced the desired meshes and looks on entity 10107453, with
58 components. Both overlapping body occurrences were panam, both muzzle
occurrences were Panam silencer mesh, and both barrel decal occurrences
were Panam decal mesh. The added component (#58) remained enabled,
full mask, Barrel/Barrel, mesh 16941283158854000379/default, appearance
origin 18409553461461911675/panam and CRUID 2482202771793719300. The tester
confirmed the complete visual result; no added-component activation call
was needed. Scope appearance and attachment identity were not changed.
The world entity was unchanged during the registration observations.
No forced reassembly or automatic reapplication has yet been established.

These experiments used the manual executor and the existing explicit
native addition probe directly for inventory. Inventory addition is not
yet implemented as an executor operation. The evidence supports a
context-aware registration/verification workflow, not an unconditional
assumption that inventory AddComponent will always become initialized
or enabled without intervention.

## E-L6: Integrated exact-preview executor and fresh intent binding

Live validation on cc97ecb after restart. The Military target preview
10107926 held 57 components and the Panam donor preview 10107929 held 41;
host 10107618, shared template 13036079894144937951. Prepared the donor's
selected resources directly in inventory using the integrated executor, held
the seven-operation desired intent, bound to the current target and armed
exact-preview. Native target baseline 10107931, inventory scope, exactItem
true, Preview flag true, 57 components. Normal switch/open cycle produced
10107934, again positive inventory context, exactItem true, Preview true.
Registration count 58, matching name/CRUID once, mesh resource present,
owner unavailable, enabled false. Native status remained registered disabled;
initialization unverified (no AfterAttach row). This status is not a report
of the final live descriptor.

Fresh binding reported ready for the six copy operations and unchanged for
the desired addition. Executor report: all six copy operations applied and
the addition unchanged with no native calls for that operation, on entity
10107934. Added component before-state: enabled true, full mask, desired
mesh 16941283158854000379/default. Tester reported the result worked
perfectly. This validates the tested inventory-origin donor preparation,
exact-preview registration, binding to a new assembly, reuse of prepared
resource ticket and application in the integrated manual workflow. The
Receiver-hash exception was explicitly allowed for the new binding; the
report supplied does not identify whether the exception was required this
time. Still no evidence of automatic startup readiness, support for
other preview hosts, persistent intent, reliable forced reconstruction,
or reconstruction without a donor.
