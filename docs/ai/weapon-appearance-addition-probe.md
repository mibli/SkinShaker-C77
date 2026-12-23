# Explicit component addition probe

## Operation contract

The script-only `IFWeaponAdditionProbe` service is dormant until manually armed
through `GetMod("IronFixer").additionProbe`. It is independent of SkinShaker's
saved preferences and automatic engine-intervention switch. Do not use it as
part of normal reconciliation. No DLL, addresses, memory writes, debugger,
patching, new native API or automatic refresh is used.

`prepare(name)` reads exactly one named skinned mesh from the currently drawn
donor, captures scalar recipe fields, and starts explicit mesh and reported
appearance resource depot requests. It uses the existing IronFixer constructor
recipe-shape check: a refusal is a limitation of this experimental constructor,
not a reason to discard a desired appearance. The donor itself is unchanged.
The first return is status text, the second is a caller-owned token pair.
Pass those tokens to `arm(tokens)` while the intended target is drawn. Loaded
resource tokens must match the captured resource hashes. The target template
must match the donor. An already-present name or CRUID refuses registration.
The target ItemID record and combined hash and template are checked again at
the first matching Reassemble. This may be a world or inventory assembly;
the event does not distinguish them by host. The first matching callback is
consumed even on rejection; there is no retry or automatic enable.

The service constructs one disabled component with independent bindings,
loaded mesh handle and appearance provenance, and appends it during the
documented Codeware Reassemble callback. Before/constructed/registered/
AfterAttach rows record counts, matching identity multiplicity, owner and
loaded-resource observations. AfterAttach may not occur for this assembly.
`inspect("world"|"inventory")` is read-only and records a specific subsequent
observation for a matching target item; entity IDs distinguish contexts/
instances. `report()` returns plain values with observation status.
`disarm()` unregisters callbacks and releases service-owned tokens, but
does NOT remove the added component. The service is cleared on session end.
Caller-owned tokens should also be discarded. Save clean BEFORE the test and
do not save the modified assembly. Reload to clean up. No Toggle is issued,
including if the component acquires an observed owner. Rendering is not
expected or promised. The next experiment can inspect whether owner, resource
and disabled state are valid before deciding on activation.

The Codeware source differentiates
[AddComponent](https://github.com/psiberx/cp2077-codeware/blob/main/src/App/Entity/EntityEx.hpp)
(array insertion) from
[Reassemble](https://github.com/psiberx/cp2077-codeware/blob/main/src/App/Callback/Controllers/EntityReassembleHook.hpp)
(forwards appended occurrences to incoming component array).
[Assemble](https://github.com/psiberx/cp2077-codeware/blob/main/src/App/Callback/Controllers/EntityAssembleHook.hpp)
is after the underlying assembly call and
[Extract](https://github.com/psiberx/cp2077-codeware/blob/main/src/App/Callback/Controllers/EntityExtractHook.hpp)
is before extraction. Source inspection is not proof of game behavior for the
installed version. The probe tests the Reassemble route only.

## Experiment evidence following E38

- E39: live reconciliation matched all standard Grad mesh occurrences
  (world 12 unchanged, 4 material; preview 20 unchanged, 6 material, 9 overlap
  groups). Explicit world two-material and preview four-material proposals
  passed; isolated overlapping preview body selection blocked. No mutation.
- E40: standard Grad body decal mesh hash 2352381362644171245 changed to
  Panam decal 4574579374953086221; visually confirmed next to identification
  tag. Same 39 components, item, entity, name, CRUID, observed provenance and
  bindings; restored with empty descriptor difference. Accidental holster was
  not separately observed and does not establish persistence.
- E41: standard muzzle brake normalized military1 -> default; mesh
  2464220224391066944 -> 10960403972074090369. Correctly placed silencer visible
  despite retained root/root rather than donor Barrel/Barrel binding. Same 39
  components, only mesh field changed in replacement phase; restored. This
  is resource replacement, not component addition.
- E42: Clone of original decal retained name, CRUID, binding, mask and mesh
  look but mesh reference and appearance resource zero, appearance name None,
  owner unavailable. Appending disabled clone increased 39 -> 40, no removed
  descriptor or logical change. Duplicate name and CRUID coexist. An initial
  handle-comparison attempt did not establish execution; direct retained
  handle call returned false yet populated mesh reference, owner unavailable.
  Distinguish return value from mutation and resource reference from loading.
- E43: Fetched Panam decal mesh via resource depot; clone mesh reference was
  assigned despite false return, meshResource nil while original had one.
  Toggle(true) on empty clone changed enabled false -> true but no graphic.
  Depot token loaded independently. Disabled clone then received loaded
  meshResource handle; user confirmed assignment completed. Subsequent
  Toggle(true) caused game crash. No post-crash snapshot; cause not isolated.
  Do not repeat populated orphan activation. Ownership, provenance and proper
  initialization remained missing; no evidence that one alone caused crash.

## CET workflow

Save clean (really) and initialize:
```lua
ifAdd=GetMod("IronFixer").additionProbe; ifModel=GetMod("IronFixer").model; print(GetMod("SkinShaker").engine_intervention_enable(false))
```
Draw Overwatch in world:
```lua
ifAddStatus,ifAddTokens=ifAdd.prepare("w_rifle_sniper__techtronika_grad__base1_01_silencer_panam_decal4038"); print(ifAddStatus)
```
Check both tokens loaded:
```lua
if ifAddTokens then print(ifAddTokens.mesh:IsLoaded(),ifAddTokens.appearance:IsLoaded()) end
```
Draw standard Military Grad outside inventory, then arm:
```lua
ifAddTarget=ifModel.capture("world",true); print(ifAdd.arm(ifAddTokens))
```
Only if armed, unequip, exit inventory, reopen, re-equip and exit. It may
consume the first matching inventory or world reassembly. Never enable the
addition. Collect live world and inventory snapshots separately:
```lua
print(ifAdd.inspect("world")); ifAddWorld=ifModel.capture("world",true)
```
Open inventory, confirm target held by puppet:
```lua
print(ifAdd.inspect("inventory")); ifAddInv=ifModel.capture("inventory",true)
```
Stop and copy:
```lua
print(ifAdd.disarm()); print(RedFunc.SetClipboardText(ifModel.format({probe=ifAdd.report(),world=ifModel.compare(ifAddTarget,ifAddWorld),inventory=ifAddInv}))); ifAddTokens=nil
```
If no callback matched, record it; do not keep an armed probe running.
Disarm/clear and reload clean after the result.

## Quiet-world debug helper

`GetMod("SkinShaker").debug_test_environment("quiet")` explicitly disables
engine intervention and attempts CET GameOptions writes to Crowd/Enabled,
Crowd/EnablePedestrians, Crowd/EnableVehicles, Traffic/StopSpawn, and
Crowd/BaseParkedCarProbability (zero). The option names are listed in
[ROOT'PUNK game options](https://rootpunk.com/gameoptions). The
[CET GameOptions implementation](https://github.com/Cyberpunk2077-Mods/CyberEngineTweaks/blob/master/src/scripting/GameOptions.cpp)
returns empty string for missing options; the helper checks readback and
keeps the first observed baseline for the session.
`"status"` reads only; `"restore"` restores previous values when the
current value still matches our override, preserving external changes.
Restoration does not re-enable intervention. No writes on load, no actor
deletion, no TweakDB edits, no persistence. Already spawned or scripted
entities may remain; option acceptance is not evidence of immediate despawn.

## E44–E47: result of the one-shot probe and suppression experiments

These are live game observations, distinct from the operation contract above.
The user reported visual outcomes; the descriptor comparisons do not constitute
a renderer draw-call inspection.

- **E44 – ownership during Reassemble:** Military item combined hash
  18420524535754705585, baseline world entity 10105696, callback entity
  10105796. At ReassembleBefore 39 components, zero matching name/CRUID.
  Constructed component: mesh handle present, appearance resource
  18409553461461911675, appearance panam, mesh look default, CRUID
  2482202771793719300, Barrel/Barrel, disabled, owner unavailable.
  Immediately after registration 40 components, one matching name/CRUID,
  resource present, owner still unavailable. At AfterAttach and a later
  world observation the same component had owner 10105796, remained
  disabled and had a resource present. The world comparison reported
  exactly one added descriptor (mesh 16941283158854000379), no removals and
  unchanged logical item data. Inventory entity 10105795, 57 components,
  zero name/CRUID matches: the one-shot world injection did not occur there.
  This confirms owner establishment between these observations, not the
  precise internal initialization function or all possible insertion points.
- **E45 – activation after owner established:** guarded Toggle(true) on
  the new silencer decal succeeded without a crash. Before/after comparison
  on entity 10105796: 40 components, same logical item, only enabled false
  -> true changed among compared descriptor fields. Resource, name, CRUID,
  appearance provenance and Barrel/Barrel bindings unchanged. This tests
  activation for the adopted component, not orphan activation.
- **E46 – replacement mesh visibility:** standard muzzle component was
  normalized and switched to Panam's silencer as in E41. User observed
  Toggle(false) hide this geometry and Toggle(true) restore it.
  Setting its chunkMask to zero alone did not visually hide it; calling
  RefreshAppearance did. Restoring previous mask and refreshing restored
  the visual. This establishes a rendering effect of component refresh in
  this case, not an item-wide appearance rebuild.
- **E47 – suppression of the introduced occurrence:** initial visual
  inspection of Toggle and Toggle+RefreshAppearance was inconclusive
  because the difference was subtle. Repetition confirmed Toggle+Refresh
  and subsequently Toggle alone hide the same visible muzzle-like overlap.
  Assigning chunkMask=0 and RefreshAppearance also hid that overlap, leaving
  the Panam silencer visible. The mask comparison shows one changed
  descriptor only: component name
  w_rifle_sniper__techtronika_grad__base1_01_silencer_panam_decal4038,
  mesh 16941283158854000379, CRUID 2482202771793719300; mask
  18446744073709551615 -> 0; enabled remained true. Same entity, 40
  components, unchanged logical item. User reported restoration with the
  original mask. Do not equate name/mesh role or observed enabled state
  generically with rendering visibility. The user identified the disappearing
  shape visually as an overlapping base muzzle, but neither a mesh inspection
  nor a draw-call trace has identified the shape's source. The original muzzle
  component currently hosts the silencer resource, and a separate original
  child mesh (Mesh2246, historically mesh 11320056360742553901, parent old
  muzzle component) remains a candidate for further investigation. Its actual
  visible contribution has not been isolated. Only the introduced descriptor
  changed in the mask comparison; this is correlation, not proof that it is
  literally the old muzzle or that the renderer never changes other state.

### Consequences for planning (not execution authorization)

Keep component enable and chunk mask as separate observed properties. Two
reversible visual suppression routes were verified on these specific
initialized occurrences: Toggle and chunkMask + RefreshAppearance. Do not
generalize to every component class, every resource, or all dependants.
Resource replacement, material replacement, component addition, and
suppression are distinct operation categories. Physical removal is still
unverified. Reassembly persistence, inventory synchronization and save/reload
behavior are separate questions; no automatic executor is enabled.

Next: [controlled lifecycle persistence protocol](weapon-appearance-lifecycle-experiments.md).
