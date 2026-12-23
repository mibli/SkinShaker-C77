# Weapon assembly hosts — E-D16 through E-D36b

2026-12-21. Continuation of [E-D1–15](weapon-appearance-discovery-experiments.md).
Branch `skin-shaker`, base documentation/diagnostic checkpoint
`ed996d9795e7e0e7175a0c90c24a09bdc639c7f5`.
Tester ran public CET/REDscript/Codeware calls manually on Arch Linux.
Automatic engine intervention remained disabled; no new runtime implementation,
automatic refresh, persistence, private addresses or memory manipulation was
used. The newer passive helpers committed at the base checkpoint were not
confirmed installed in the tester's session. Existing observer/model/addition
services produced the reports below. Numeric IDs are observations local to
individual sessions, not fixtures to reuse in live commands.

## Milestone summary

- A temporary, player-owned preview item can be dropped and naturally assembled
  into an independent world weapon. Normal generated data additionally preserves
  actual logical parts. This is viable but has streaming, visibility, loot state,
  and cleanup costs; it is not the preferred default discovery host.
- The Codeware inventory puppet persists into gameplay after inventory has been
  opened. Offscreen assembly, exact donor cleanup, normal item generation,
  cosmetic changes and occupied preview restoration all worked without observed
  alteration of the drawn world weapon.
- Offscreen Panam recipe preparation, donor destruction, then world component
  registration on natural reconstruction and subsequent guarded material/mesh/
  decal changes succeeded. The tester visually confirmed Panam; original
  Military Grad and five logical part identities, including scope, survived.
- A separate, explicitly armed exact-preview addition succeeded on the hidden
  inventory puppet after **delayed** detach/reattach of the same item. Immediate
  detach/reattach had reused the old entity. The new preview acquired the
  component and it was observed enabled without a manual Toggle call; the
  world weapon remained unchanged. No general timing or auto-enable rule proven.
- Calling ItemModificationSystem.InstallItemPart on a normally generated
  offscreen puppet item hung the game and CET. Do not retry that route. The
  cause is unknown. Cosmetic scope finish requires no replacement or actual
  part installation.
- Cold-start host creation, independent invisible item-preview notification,
  photo host outside photo mode, saved descriptor cache validation, and a
  reliable programmatic world reassembly remain open. No architecture refactor
  or automatic intervention was authorized by this milestone.

## Evidence: independent world assembly (E-D16–25)

Quiet-world test settings were verified: Crowd/Enabled=false,
Crowd/EnablePedestrians=false, Crowd/EnableVehicles=false, Traffic/StopSpawn=true,
Crowd/BaseParkedCarProbability=0 (prior true,true,true,false,0.8 respectively).
This does not freeze or eliminate existing world entities.

### E-D16 — native UI drop control

Tester corrected weapon identification to Unity, not Lexington. Native UI drop:
container 10108477, weapon 10108478, Items.Preset_Unity_Default, combined hash
870797199762558432, seed 141756481; five logical parts, 42 live components.
Extraction group counts 5+2+2+9+13=31 plus 11 base, five Reassemble callbacks.
Earlier unrelated initial recording is not used as evidence. Independent
weapon host established by linked drop, not merely a nearby weapon.

### E-D17 — unowned raw ItemID insufficient

LootManager.SpawnItemDrop with unowned ItemID.FromTDBID for Panam or Default
Grad returned false with or without explicit position/rotation. No target
assembly confirmed. CanDrop true for Panam, Default Grad, Unity, native Kolac
and SCP red Kolac; player quantity zero. This does not isolate a canDrop or
iconic duplication restriction.

### E-D18 — temporary preview item then exact-ID drop

TransactionSystem.CreatePreviewItemID(source) and GivePreviewItemByItemID(player,
source) produced a single owned preview item of Default Grad.
Exact preview hash 17629704867771705440, seed 3542543072. SpawnItemDrop returned
false but quantity became zero, and actual linked weapon 10108522 in drop
10108521 was observed attached with matching item hash, 31 components and one
self WeaponRight logical part. Twenty extracted components plus 11 base; native
default body, buck muzzle. Player world weapon unavailable (holstered).
Drop return false cannot be treated as proof of rejection.

### E-D19 — Panam independent drop

Preview hash 10007784503261755191, seed 1246586151; container 10108358, weapon
10108359, 41 components (one 30-component panam group plus 11 base), 13/13
skinned resource handles present in live snapshot. Tester saw the weapon lying
on ground. Drop return not preserved; no claim about that return.

### E-D20 — genuinely custom independent drop

SCP red Kolac preview hash 8203282194036011795; drop returned false, quantity
consumed; container 10108395, weapon 10108396, 59 components with two identical
24-component scp_red extraction groups plus 11 base, both Reassemble snapshots
59. Tester saw red weapon. Duplicate groups therefore do not require the
inventory puppet context in this setup. Inventory Free View was active; it has
not been ruled in or out as a contributing confound. The basic lifecycle
recorder does not sample meshResource at each callback, unlike the targeted
extraction probe; no per-callback readiness claim here.

### E-D21 — adjacent drops did not merge

| Record | Container | Weapon | Exact hash | Components |
|---|---:|---:|---:|---:|
| SCP red Kolac | 10108395 | 10108396 | 8203282194036011795 | 59 |
| Default Grad | 10108428 | 10108429 | 9319884425863336933 | 31 |
| Liberty Dex | 10108442 | 10108443 | 14078900076191220677 | 37 |

Third item requested at Kolac's position (within small positional difference;
physics moved the objects). All three survived nearby as separate
gameItemDropObject containers, each with a single item, matching world
screenshot. A fourth queried entity 10108445 did not exist. No loot merge was
observed. Tooltip for Kolac showed Hypercritical and zero attack speed, damage
and range; synthetic preview data not representative of a normal gameplay item.
Do not infer bag merging rules or absence of loot bags.

### E-D22 — offscreen distance and deferred construction

Near trial: exact Default Grad hash 9774899066885952118, container 10108349,
weapon 10108350. At inspection: horizontal distance 6.6796404664018 m, camera
direction cosine -0.9979779437987, attached, 31 components, 6/6 skinned
resources defined. Requested-distance receipt absent. Behind-camera placement
does not by itself prevent assembly at the observed distance.

Initial 25 m trial near building/window: preview hash 17530298063351410675,
consumed, no target events; terrain unsuitable, inconclusive.
Repeat clear-terrain 25 m request: player (-1486.4844,1261.0197,23.064705),
spawn (-1461.4845,1261.1149,23.564705). Hash 3493258273394297606, false return,
quantity 1 -> 0; first 16.75 s recording no matching weapon. On approach
backpedaling/facing away, at about 1.98 m from requested point (63.81 s recording)
same item was present in container 10108605, weapon 10108606, position
(-1461.5165,1260.9624,23.141594), attached, 31 components, 6/6 skinned references.
Evidence supports deferred construction in this trial; elapsed time and
distance were not independently controlled. No exact LOD/streaming threshold
or resource unload rule inferred.

### E-D23 — separate item removal and entity cleanup

For the clear-terrain donor, exact item removal from its verified one-item
container via TransactionSystem.RemoveItem returned true; container ceased
to exist while weapon 10108606 remained attached, 31 components, item data
available, IsConnectedWithDrop=false, GetConnectedItemDrop=nil,
VisualSpawnAttached=true. Explicit public Entity.Dispose() on that positively
identified orphan (no connected drop, player quantity zero, not held) returned
nil; later exact Detach and Uninitialize and lookup nil. No arbitrary container
disposal, no player weapon disposal. Do not remove a whole bag to remove the
donor; verify exact ownership, remove only the donor first, independently
check empty container and orphan state. Disposal of a residual empty container
was not tested; preserve unrelated loot.

### E-D24 — loading-complete, before world-enter confirmation

Player/transaction system available, player attached, position
(-1437.2683,1341.8585,119.0824), Default Grad quantity zero. Preview generation
hash 17449464199433572013, spawn (-1435.7683,1341.8585,119.5824); false return,
quantity consumed. Observer registered, zero native callbacks and unavailable
world/inventory contexts throughout 51.67 s while the user remained at the
loading-complete confirmation screen. After confirming world entry the *same*
hash appeared in container 10108427, weapon 10108430, 31 components; later
recording had 172 events, zero drops and 719 ignored nonweapon callbacks.
Creation/consumption during this loading phase is not proof of immediate
assembly. Old four-item bag 10108428 at player's position was unrelated
(Lexington 11171735920541649416, Military Grad 3782379185949477887, Neon Grad
818836465756105768, Liberty 16685457235452172547).

### E-D25 — near actual multi-item bag

Fresh Grad 9543794417444136542, container 10108488, weapon 10108489,
31 components, position (-1438.4971,1342.4172,119.20958). Bag 10108428 retained
four exact hashes above; donor had separate one-item container. User initially
suspected wall but later found it by turning around. No observed merge for this
controlled sample; do not assume guaranteed separate containers.

## Evidence: logical attachments (E-D26–28)

### E-D26 — standalone SSS scope in loot

Clean earlier save. SSS scope record
Items.SSS_w_att_scope_sniper_01__sss_custom_matte_black, TDBID key
0x313E9021 length 55, item hash 10987773298996803358. Preview drop false/consumed,
container 10108403, GetItemObject=nil, GetItemEntityID=0, exact scope present in
invisible loot. Nearby cigarette entity unrelated. Scope-only drop did not
produce a linked weapon/attachment visual entity in this experiment.
Exact scope removed from container (true); container after removal not checked.

### E-D27 — preview item part installation fails

Temporary preview Grad 3179905545167090488 and SSS scope
9912192040830768466, each quantity 1. Grad logical item only self WeaponRight;
Receiver, Magazine, MagazineEmpty, Barrel, Scope empty. ForcePartInSlot and
ItemModificationSystem.InstallItemPart returned false; quantities unchanged.
Removing the previous scope from the loot first did not alter refusal. Not
evidence of a universal uniqueness restriction. Both exact preview items
removed from player (true), remaining record quantities zero.

### E-D28 — normally generated player items succeed

Normal GiveItemByTDBID on player generated Default Grad 6234147161324520644
and SSS 511171524376158060. Grad had Receiver, Magazine, MagazineEmpty, Barrel
and vanilla Scope. InstallItemPart true; loose SSS quantity 1 -> 0, same exact
511171524376158060 observed in Scope logical slot.
Drop of exact weapon consumed it despite false return. Container 10108487,
weapon 10108488, seed 3843443778. Five extraction groups Receiver 2, Magazine
3, MagazineEmpty 2, Barrel 11, Scope 10 =28 plus 11 base, 39 final; five
Reassemble callbacks. Exact five logical part IDs, including SSS scope,
preserved. Scope provider 11586683210468222389/default; primary housing
4782958455151122365/default exposed custom name; secondary
13507400248056350756/default did not. Actual scope appearance remained default.
SSS item identity does not guarantee selected custom mesh appearance. User
proposed separating cosmetic scope reconciliation after weapon transplantation,
rather than forcing physical scope compatibility or altering gameplay parts.
No proof that world spawning discards artificial item data generally.

## Evidence: persistent inventory host (E-D29–34)

Public Codeware PlayerSystem getters are weak-reference accessors, not factory
calls. See [PlayerSystem.reds](https://github.com/psiberx/cp2077-codeware/blob/main/scripts/Player/PlayerSystem.reds).
Codeware populates inventory/customization references at preview initialization
and photo reference in photo setup. Public SetInventoryPuppet,
SetCustomizationPuppet and SetPhotoPuppet are candidate passive observation
points (CET ObserveAfter); callbacks not yet runtime-validated. Do not manually
set those references. Older item-preview notification worker in
`IronFixer/appearance_resolver.lua` used InventoryItemPreviewData,
ShowGameNotification, DisableCamera, ClearPreview and marker-scoped controller
observations; it was restricted to menu readiness. Historical loading crash
cause is unconfirmed; faster callbacks are not proof of invisibility/safety.

### E-D29 — lifetime and availability

| Context | Inventory | Photo | Customization |
|---|---|---|---|
| Fresh gameplay, before inventory | absent | absent | absent |
| Inventory open | 10108109, attached | absent | absent |
| Inventory closed | same | absent | absent |
| Photo mode open | same | 10108466, attached | absent |
| Photo mode closed | same | absent | absent |
| Safe zone | same, no WeaponRight | absent | absent |
| Wardrobe | same, no WeaponRight | absent | absent |
| Mirror | same, no WeaponRight | absent | absent |
| Change appearance | same, no WeaponRight | absent | 10108802, attached |

Inventory entity 10108305 with 57 components retained across first inventory
close and photo mode transitions. Photo weapon 10108484, 39 components. Photo
getter absent after exit does not prove the engine destroyed every related
object. Customization weapon absent; ability to host a weapon not tested.
No invisible factory/independent photo mode host established.

### E-D30 — safe-zone empty offscreen slot

Offscreen host 10108109, distinct from player (no menu/photo/customization;
WeaponRight empty). Generate preview Default Grad, exact hash
15855627676516186502, seed 3726416650, entity 10108916, attached with 31
components, one self logical part. Generation true, quantity 1, AddItemToSlot
accepted. Lifecycle Extract, Assemble 10, Initialize 10, Attach 11,
AfterAttach 11, Extract, Reassemble 31. Resource inspection 6/6 skinned
resources defined. 27 recorder events, zero dropped, 120 ignored; unrelated
ambient callbacks not attributed. Safe-zone weapon restrictions prevented
visual drawn-weapon comparison. Exact detach and removal true; slot empty,
donor quantity zero on host and player.

### E-D31 — occupied offscreen slot, ordinary gameplay

World Military Grad 10108304, 39 components, and inventory 10109117,
57 components, both combined hash 18420524535754705585 (seed 2212566548).
Preview substitution SCP red Kolac 7512395550121396856, seed 3493626572,
entity 10109133, 59 components, origin 10388207224056884307/scp_red and
two duplicate extraction groups. Original inventory entity Detach/Uninitialize;
new Kolac Attach/AfterAttach, two Extract and two Reassemble 59. 41 native
events, zero dropped, 173 ignored. World 10108304/39 and item hash unchanged,
tester still held Grad and saw no noticeable gameplay change. This is a
limited visual observation, not proof of all UI invisibility.

Exact original preview ID saved before detach; restore accepted, donor
RemoveItem true, donor quantity zero host/player. Restored inventory
10109143/57; world still 10108304/39, same original identity. Occupied-slot
substitution and round trip successful without opening inventory. Native
references from prior sessions never authorize transactions.

### E-D32 — normal item generation succeeds, installation hangs

Offscreen normal Grad 11136323770074955805, initially encountered Lua error
because gameItemData uses GetID(), not ItemObject.GetItemID(). Earlier record-only
GetItemQuantity(ItemID.FromTDBID(record)) returned zero despite
GetItemDataByTDBID retrieving the generated item; exact GetID() quantity 1.
Do not use the record-only quantity alone to prove absence or cleanup on this
host. Normal generation produced five logical parts including vanilla scope;
normal SSS scope 7276374705434175543, exact quantity 1. Both player exact
quantities zero. Original attached preview undisturbed.

Attempt to InstallItemPart(h, exact weapon, exact scope, AttachmentSlots.Scope)
hung game and CET. No return/report or crash stack; report directory empty.
Tester corrected original CTD description to hang. Restart/reload clean save
required. Do not repeat this operation on the preview puppet. Possible
owner-dependent gameplay systems or wait/deadlock are hypotheses only. Not
same established cause as earlier loading or orphan-component failures.
No need to install actual SSS item for cosmetic finish; actual player
attachment compatibility and identity should be preserved.

### E-D33 — normal donor assembly, no attachment installation

After restart, world Military Grad 10108301/39, inventory 10108302/57,
host 10108109, original scope 7183465157955939711. Normal Default Grad
GiveItemByTDBID on puppet, exact hash 10962920194620479907, seed 1068218007,
generation true, five logical parts; original preview detached, donor attached
entity 10108430/39. Five Extract groups and five Reassemble 39 callbacks after
base 11; 40 native events, zero dropped, 98 ignored. World entity unchanged.
Donor native scope hash 3951226050149261764, seed 1357508249, provider
11586683210468222389/neon1; primary and secondary housing neon1, Mox decal
10007596649556405890/default. Native generation can pick independently tagged
attachment finishes; donor attachment appearance is not the target's desired
scope finish. 39 versus 57 occurs on same host; cannot attribute multiplicity
to host alone.

### E-D34 — mesh-only finish on existing normal scope

Exact donor 10108430/10962920194620479907; unique primary housing
w_att__scope_sniper_01_010173, mesh 4782958455151122365, observed loaded
CMesh exposes sss_custom_matte_black. IronFixer.core.applyComponent (public
ChangeAppearance wrapper) returned changed, neon1 -> sss_custom_matte_black.
Secondary not touched; E-D15 coverage limitation remains. Final report: same
entity, 39 components, five logical parts, same scope hash 3951226050149261764,
provider still neon1. Field observation, not a visual coverage assertion.
Restore original preview accepted; donor removed true, exact quantity 0,
GetItemData nil, player quantity 0. No scope replacement, installation or
automatic reconciliation needed.

## Evidence: donor destroyed before transfer (E-D35)

This is the principal milestone. World target Military Grad initially
10108301, hash 18420524535754705585, five parts, 39 components. Temporary
Panam preview generated only on offscreen inventory host 10108109, donor
10108479, hash 11445523008873356438, seed 1927567125, one self logical part and
41 components, template 13036079894144937951, provider 18409553461461911675/panam.
Value-only donor and target snapshot retained; selected mesh/body/decal
descriptors correspond to [E-L3](weapon-reconciliation-executor-evidence.md).
Existing executor forbids cross-context plans; manual exact guarded operations
used, not a bypass presented as supported executor behavior.

| Selected source occurrence | Observed mesh | Desired look |
|---|---:|---|
| w_rifle_sniper__techtronika_grad__base1_015286 | 14768798123914893417 | panam |
| w_rifle_sniper__techtronika_grad__base1_01_silencer_panam2521 | 10960403972074090369 | default |
| w_rifle_sniper__techtronika_grad__base1_01_decal_d01_panam5230 | 4574579374953086221 | default |
| w_rifle_sniper__techtronika_grad__base1_01_silencer_panam_decal4038 | 16941283158854000379 | default |

Addition decal CRUID 2482202771793719300, skinning/parent Barrel, mask
18446744073709551615, origin 18409553461461911675/panam. Prepare with
`additionProbe.prepare(name,"inventory")` succeeded (first confirmed
cross-context source preparation); mesh and appearance tokens loaded.
Explicit ResourceDepot requests for muzzle and barrel decal loaded.
Original preview restored; first cleanup receipt missed, independent later
verification showed donor entity lookup nil, exact host quantity zero,
GetItemData nil, player quantity zero, original preview correct. All four
resource requests loaded after donor destruction. No live donor entity
references retained; resource tokens are session-only, not a persistent cache.

Arm target `additionProbe.arm(tokens,"exact-nonpreview")` -> armed. First
unequip/re-equip report showed same world 10108301/39 and no new candidate.
User later acknowledged skipping part of instructions; do not infer general
reuse behavior from an incompletely performed cycle. Subsequent old entity
lookup false, world unavailable until proper re-equip/draw. Successful retry:
five inventory ReassembleCandidate rows for 10108532, previewFlag=true,
exactItem=false, 57 components, excluded by exact-nonpreview gate. New world
10108533: ReassembleBefore 39, constructed, registered 40,
owner absent/disabled; AfterAttach same world, exactItem=true, Preview=false,
owner 10108533, disabled. Final status exact nonpreview candidate confirmed
world after attach; no toggle issued. Scope and four other logical parts
unchanged.

Guarded manual batch on new owned/initialized world components, after
`additionProbe.confirmed`:

| Target occurrence | Operation | Final observed state |
|---|---|---|
| base1_015286 | material | 14768798123914893417/panam |
| muzzle_brake0187 | normalize then ChangeResource | 10960403972074090369/default |
| base1_01_decal_d01_default3123 | ChangeResource | 4574579374953086221/default |
| base1_01_silencer_panam_decal4038 | Toggle(true) after confirmation | 16941283158854000379/default, enabled |

Batch completed true, no error, same world entity 10108533/40 and original
Military Grad hash/seed. All five logical part hashes unchanged:
Receiver 10847173063999092988; Magazine 3755810583337211553;
MagazineEmpty 4664115159292613482; Barrel 17258591397005457617;
Scope 7183465157955939711. Both color-bearing scope meshes still pimp2 and
scope decal left unchanged, consistent with independent attachment cosmetics.
Tester visually recognized Panam. Selected transplantation, not claim of
identical full donor topology: retained target root/root muzzle binding and
existing child, preserved independent scope. No forced reassembly or automatic
intervention. Manual batch not transactional; stop on unconfirmed call/state
rather than blindly retrying. This proves selected material, geometry, decal
and new-component transfer using a destroyed offscreen donor and naturally
reconstructed world target, not a general automated implementation.

## Evidence: offscreen target reconstruction (E-D36/36b)

World remains Panam-skinned Military Grad 10108533/40. To avoid retesting
world holster, tester requested inventory-only route. Consumed E-D35 one-shot
cannot be reused; new addition recipe prepared from the already installed
owned/initialized silencer decal on world target (not a fresh Panam donor).
Exact-preview arm verified inventory baseline 10108532, 57 components,
Preview=true, full native ItemID exact (despite same combined hash as world).
Immediate detach and reattach both accepted, but same entity 10108532/57,
no registration; probe still armed. No assumption of fresh assembly from
acceptance alone.

Separate detach, close CET, wait several seconds, reattach exact saved ID:
old lookup false (attachment nil because absent), attach accepted.
ReassembleBefore new inventory entity 10108589/57 exactItem=true,
previewFlag=true, positively resolved inventory host; after registration
58, one matching name/CRUID, owner absent, disabled. Subsequent inventory
inspection same entity 10108589/58, owner 10108589, enabled=true.
No AfterAttach reported for this assembly; no manual Toggle issued.
Public additionProbe.confirmed(tokens,"10108589",name,"2482202771793719300",
"inventory") = true, entity attached true, disarm true. This confirmation
requires registered same exact-preview occurrence, positive inventory
inspection, matching owner, defined meshResource. No claim about mechanism
or when engine enabled it. World entity 10108533/40 unchanged including enabled
silencer decal and original scope. No menu opened, no player holster,
no equipment changes. Delayed offscreen reconstruction succeeded; exact
delay threshold, asynchronous cache behavior, and whether rendering affects
events are unresolved. Do not replace delay with a fixed unverified constant.

## Proposed next experiments (not architecture approval)

1. Retain the successful inventory-host backend as a candidate. Investigate
   independent item preview notification: does the documented/native hosted
   controller permit invisible, marker-scoped, bounded assembly while the
   actual inventory is visible? Never spawn during loading merely because a
   player or UI object exists. Separately investigate photo host if a public,
   non-disruptive construction context is available. Do not change Codeware
   puppet getters/setters to fabricate readiness.
2. Cold startup: separate session readiness, puppet availability, weapon
   attachment, and mesh-resource initialization. Test public availability
   signals and when recipes/resources can safely be prepared, including
   loading-complete awaiting manual world entry. Cached (including save-backed)
   **value-only** verified descriptors remain a viable fallback. Do not store
   native entities, resource handles, session IDs, tokens, or unverified
   recipes in a save. Cache schema, fingerprint/invalidation on installed
   resources/mod changes, and startup scheduling need agreement/test.
3. For live target, material/mesh replacement need not force reconstruction.
   Missing component registration requires actual natural Reassemble under
   tested gates. A scripted world holster -> same-slot EquipItem -> draw
   helper exists but was proposed, not run in E-D36. Reevaluate only if
   needed; user prefers avoiding unnecessary holstering and flashing. Do not
   conflate inventory refresh with world refresh.
4. When ready, discuss architecture with user *before* refactoring: separate
   donor discovery, detached descriptors and resource requests, independent
   target context/attachment identity, reconciliation policy, execution,
   and cache lifecycle. Preserve multiplicity and distinguish identity/
   readiness/visual observations. Existing executor intentionally restricts
   same-context plans; this manual cross-context evidence motivates a proposed
   design, not blanket removal of its guards.

## Reproduction / current handoff

The tester's last reported session had world Military Grad 10108533/40
with selected Panam cosmetics and the original scope pimp2; hidden inventory
10108589/58 with added enabled silencer decal, otherwise not fully reconciled.
Addition probe explicitly disarmed, automatic intervention off. Do not save
the modified experimental state; restart/load the clean backup before cold
start and verify live context/IDs. Prior CET globals and numeric entity IDs
cannot be assumed to survive. E-D35 temporary donor already removed and
entity lookup nil. Session-only tokens and scalar snapshots can be cleared or
discarded on restart; no pending additions should be left armed.

Known read-only CET report (single line):
```lua
local m=GetMod("IronFixer").model; print(RedFunc.SetClipboardText("Intervention: "..tostring(GetMod("SkinShaker").engine_intervention_status()).."\n\n"..m.summary(m.capture("world",false)).."\n\n"..m.summary(m.capture("inventory",false))))
```

Recipe operations are explicitly caller-owned and one-shot. Guard puppet and
world identities, menu/session state and exact quantities, read GetItemData
and GetID() for logical data, never confuse with ItemObject:GetItemID().
Restore the exact original preview ID only if the expected host and empty
slot are verified; delete only the exact temporary donor and confirm data
absence and quantities; compare subsequent live world/preview snapshots.
No gameplay scope item installation required for cosmetic scope finish.
Stop observer before clipboard report. Separate observed return, entity/part
identity, initialization, visible result and hypothesis.
