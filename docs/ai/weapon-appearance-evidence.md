# Weapon appearance investigation — evidence log

Date: 2026-12-20 (user session). Companion: [data-model reference](weapon-appearance-model.md). Scope: exposed CET/REDscript/Codeware interfaces, TweakDB and normal resource tooling. These are user-run experiments from the interactive investigation, transcribed from console captures and reported visual observations, not a fully automated test suite. Numeric values are specific to these specimens/session, not production constants. Game/mod versions were not separately captured for every run. The script-only branch baseline was `814d9654f7b74d58bfbde8ce6ecdcac3d826b177`. SkinShaker refresh was disabled before the E04 world-weapon checks; later all four exposed refresh/decal/geometry/resolver switches were disabled, but other hooks remained loaded. No clean completely-unloaded control was run. Database mutations were made on the test item record and restored; no save/restart persistence test was performed.

Each entry distinguishes observations from what the data *does not establish*. Failed tests are retained. The final state is not a proposed algorithm. See the [subsequent documentation audit](weapon-appearance-documentation-audit.md) for open discrepancies D01–D10; these are not additional experimental results.

## E01 — Inspect weapon, preset and logical part records

Method: CET `TweakDB:GetFlat` / read-only `GetMod("IronFixer").recipe.read(...)`; compare `Items.Base_Grad`, `Items.Preset_Grad_Default`, `Items.Preset_Grad_Panam`, normal sniper scope and dummy scope records.

| Property | Base Grad | Default Grad | Panam Grad |
| --- | --- | --- | --- |
| entityName | weapon_root | weapon_root | weapon_root |
| appearanceResourceName | None | Preset_Grad_Default | Preset_Grad_Default |
| appearanceName | None | None | None |
| visualTags | Default, Neon, Military, Pimp | Default | Panam_Grad |
| itemType | Wea_SniperRifle | Wea_SniperRifle | Wea_SniperRifle |
| blueprint | Items.Base_Power_Precision_Sniper_Rifle_NoMuzzle_Blueprint | same | Items.Iconic_Ranged_Weapon_NoMuzzle_Blueprint |
| slotPartList count | 5 | 5 | 5 |
| slotPartListPreset count | 0 | 7 | 6 |

All three `slotPartList` arrays referenced the same `Items.Base_Grad_inline2`, `inline4`, `inline6`, `inline8` and `Items.GradPossibleScopesList`. The normal and iconic preset entries differed, including external `Items.w_att_scope_sniper_01` versus `Items.Panam_scope`. The normal scope has an appearance alias `w_att__scope_sniper_01`, `AttachmentSlots.Scope`, and a scope item type. Panam's scope uses the same placement slot but has `appearanceResourceName=None`, item type `Gen_Misc`, and `DummyPart`, `HideInUI`, `HideAtVendor` among its tags; it has stat modifiers. The attempted `weaponEvolution` flat returned nil; the reader uses `evolution` instead. A separately printed `Items.w_att_power_01` query yielded nil fields (an appearance alias need not be an `Items.*` record name).

Limit: list counts include record entries, not necessarily installed render parts; blueprint/slots are not a physical attachment graph. A hidden dummy is not the absence of a logical scope slot. No conclusion that every weapon family shares these fields.

**Native follow-up (2026-12-24, game 2.51, RED4ext.SDK `f9b8e142`):** the user tested the reflected getter probe at the main menu. All three records resolved as `gamedataWeaponItem_Record`; `EntityName()`, `AppearanceResourceName()`, `AppearanceName()` and `VisualTags()` returned exactly the corresponding E01 values above. Reflected slot signatures were `SlotPartList(out array:whandle:gamedataSlotItemPartListElement_Record) -> Void` and `SlotPartListPreset(out array:whandle:gamedataSlotItemPartPreset_Record) -> Void`. The first probe inspected these signatures without calling the slot getters; their returned relationships are the subject of the follow-up probe.

**Native slot traversal follow-up (same date/runtime):** the second user-run probe called both slot array getters and successfully locked all 28 returned entries (5/0, 5/7, 5/6). The five list-element IDs in all three records matched the CRC32 and name lengths of E01's named candidate-list records, in the same order. Both linked classes expose `SlotHandle() -> handle:gamedataAttachmentSlot_Record`, `ItemPartList(out array:whandle:gamedataItemPartListElement_Record) -> Void`, and count/index/containment helpers. `gamedataSlotItemPartPreset_Record` additionally exposes `ItemPartPresetHandle() -> handle:gamedataItem_Record`. These child getter signatures were inspected, not yet invoked; candidate selection, slot identity, and preset-item values remain to be tested.

**Native slot/item/candidate traversal (same date/runtime):** the third user-run probe successfully completed all 87 getter calls, locking 560 candidate references (242 distinct candidate record IDs) with no expired handles. All three records shared the same five ordered candidate lists: four single-entry lists and a 142-entry scope list in this installation. The Default preset had five explicit item handles and two null item handles, each paired with a 61-entry candidate list; Panam had six explicit item handles and empty candidate lists in its preset entries. The scope slot matched `AttachmentSlots.Scope` (0x5B386092/21) and the two preset items matched `Items.w_att_scope_sniper_01` (0x7FA7CB5A/27) and `Items.Panam_scope` (0x5DA78E0C/17). RTTI exposed `EntitySlotName() -> String` on the attachment-slot class and `ItemHandle() -> handle:gamedataItem_Record`, `Weight() -> Float` and `StatModifierWeight(out array:whandle:gamedataStatModifier_Record) -> Void` on the candidate class. At this checkpoint `EntitySlotName()`, `ItemHandle()`, and `Weight()` were inspected only; raw weights are not an established selection probability, and stat modifier evaluation is deferred.

**Native candidate-value follow-up (same date/runtime):** the fourth user-run probe read all 28 entity slot names and 560 candidate item/weight pairs. The five common technical slot names were Receiver, Barrel, Magazine, MagazineEmpty and Scope; Default additionally had Power_Precision_Sniper_Rifle_WeaponMod1 and Power_Precision_Sniper_Rifle_WeaponMod2, and Panam had IconicWeaponModLegendary. All 560 raw weights were 1. Nine candidate item handles and two preset item handles were null after successful calls; there were no reported missing getters, invocation failures or expired weak handles. Technical slot names are not localized labels or globally unique identifiers. Preserve native record IDs, ordered relationships and null item handles; no selection probability or stat modifier evaluation was established.

**Native record-view follow-up (same date/runtime, user log at 20:12:32):** the record-view API replaced the diagnostic hierarchy and completed the same read-only traversal in game. After removing timestamps, diagnostic class/signature annotations and combining the slot ID/name lines, all 678 ordered output lines matched the fourth probe exactly (including native IDs, names, candidate order, weights, null handles and relationship counts). Base/Default/Panam yielded 146/268/146 candidate references and 5/12/11 slot entries respectively; no reported warnings or errors. The test validates these three specimens through the production views, not general record coverage, engine-thread safety outside the verified callback, or a performance benchmark.

## E02 — Enumerate resource factories through the depot

User extracted factory CSV resources locally with WolvenKit CLI to identify available paths, then loaded the specific resources in CET using `Game.GetResourceDepot():LoadResource(ResRef.FromString(path))`. After load, `token:GetResource()` returned a `C2dArray`; `headers` and `data` were accessible. Observed counts:

| Factory (under base/gameplay/factories/items/weapons/) | Rows | Headers |
| --- | ---: | --- |
| weapons.csv | 16 | name, path, preload |
| weapons_appearances.csv | 97 | name, path, preload |
| parts_appearances.csv | 282 | name, path, shared |
| weapon_parts.csv | 41 | name, path, preload |

`weapon_root` maps to `base\weapons\weapon_root.ent`. `Preset_Grad_Default` maps to `base\weapons\firearms\rifle_sniper\techtronika_grad\w_rifle_sniper__techtronika_grad.app`. `Preset_Liberty_Rogue` also appeared in the whole weapon table. The Grad alias/parts were absent from the queried `weapon_parts.csv` rows but present in `parts_appearances.csv`.

The user calculated depot hashes using `ResRef.GetHash(ResRef.FromString(row[2]))`:

| Factory alias | Resource hash (uint64) | shared |
| --- | --- | --- |
| w_rifle_sniper__techtronika_grad__rcv1_01 | 18161389699085541234 | false |
| w_rifle_sniper__techtronika_grad__base1_01 | 6100488538727095390 | false |
| w_rifle_sniper__techtronika_grad__mag_std_01 | 9763434339350600801 | false |
| w_rifle_sniper__techtronika_grad__mag_stdr_01 | 3059543384581851843 | false |
| w_att__scope_sniper_01 | 11586683210468222389 | true |

Overall Grad `.app` hash: **18409553461461911675** (from the whole-weapon alias). Scope, generic power attachment and sticky/homing delivery appearance rows were observed with `shared=true`.

Limit: these are factory alias/path associations, not proof of the meaning of `shared`, actual runtime reuse, or data construction order. Factory counts may vary with game/mod version. The user had previously guessed some appearance aliases were item IDs; that assumption is not made here.

## E03 — Enumerate named appearances, not compiled content

Loaded the whole Grad `.app` with the above resource reference. Iterating `resource.appearances` and `appearance.visualTags.tags` gave:

| Name | Visual tag |
| --- | --- |
| default | Default |
| panam | Panam_Grad |
| buck | Buck_Grad |
| military1, military2 | Military |
| neon1, neon2 | Neon |
| pimp1, pimp2 | Pimp |
| scav | Scav_Grad |
| soviet | AirDrop_Weapon |

Grad receiver/base/mag/mag-reload resources listed the same variant names. The sniper scope resource additionally listed e.g. `breakthrough` and `reed`, not the complete same set. Sampled whole Grad/Liberty/Osprey/Katana appearances returned `components=nil`, zero `partsValues`, zero `partsOverrides`; `compiledData` was userdata. The Liberty whole resource listed `dex` with other regular and iconic appearance names.

Limit: a matching tag can have multiple named definitions. A part definition name is not necessarily a mesh material appearance name. Empty exposed tables are not proof that the cooked resource contains no components. No private binary decoding performed.

## E04 — Logical composition, generic appearance getters and visual matching

For the equipped Military Grad, `GetItemQuantity(player,itemID)=1`, `GetItemData` was valid and the item record was `Items.Preset_Grad_Military`. The queried `TransactionSystem.GetItemAppearance(player,id)`, entity `GetCurrentAppearanceName()` and `GetCurrentColorVariantName()` originally returned `None`. All tested visual-tag matches for `Default`, `Military`, `Neon`, `Pimp`, `Panam_Grad`, `Buck_Grad`, `Scav_Grad`, `AirDrop_Weapon` were false through `MatchVisualTagByItemID` and `MatchVisualTag` (both default-appearance flags).

Read-only installed part diagnostic (CET):

```lua
local d=Game.GetPlayer():GetWeaponRight():GetItemData(); for _,v in ipairs(d:GetItemParts()) do print(InnerItemData.GetSlotID(v),ItemID.GetTDBID(InnerItemData.GetItemID(v))) end
```

Five part IDs resolved in `Receiver`, `Magazine`, `MagazineEmpty`, `Barrel`, `Scope`; all `HasPartInSlot` true, no empty slots returned, `UsesVariants=false`, `GetVariant=0`. The five actual part records were `Items.w_rifle_sniper__techtronika_grad__rcv1`, `...__mag_std`, `...__mag_stdr`, `...__base1`, `Items.w_att_scope_sniper_01`. The later `TransactionSystem.GetItemInSlot(w, slot)` check against the weapon object returned nil for all five. Per-part `GetItemAppearance` queried with player and weapon owners returned `None` for each.

Limit: these APIs returned no useful cosmetic identity for this specimen in these contexts; not a claim that they never work on weapons. A logical part ID / occupied slot is not evidence of a separate attached entity.

## E05 — Generic explicit appearance change and failed targeted refresh

On the same owned weapon, user called `ChangeItemAppearanceByName(player,id,CName.new("pimp2"))`, then `ResetItemAppearance(player,id)`. The visible weapon disappeared. The following diagnostic still found five logical parts, 11 components and `GetCurrentAppearanceName()=pimp2`. The 11 components were gameplay/status/vision/slot/effect/projectile/stats/audio/placeholder components, none exposing a mesh in the inspection. Exact intermediate state between change and reset was not recorded.

Attempting `RefreshAttachment(player,TweakDBID.new("AttachmentSlots.WeaponRight"),false)` failed CET argument validation (requires 1–2 inputs); the earlier investigation interpreted the slot parameter as an output parameter (the exact public signature was not independently recovered in the documentation audit; D09). Corrected invocation `RefreshAttachment(player,false)` returned an empty TweakDBID and did not change count or appearance. Normal inventory unequip/reequip returned a 39-component world Grad with `GetCurrentAppearanceName()=None`, five parts, military1 body and a pimp2 scope. Original scope look before this experiment was not captured; do not attribute its pimp2 state to the explicit change. Reset alone was not shown to restore the prior rendered state.

Limit: no supported targeted refresh demonstrated by this call. Generic explicit appearance changes can disrupt firearm composition in this test. No evidence that this operation is appropriate for a production cosmetic setter.

## E06 — Shared record selectors and preview overlap (“Glitcher”)

Backed up `Items.Preset_Grad_Military.visualTags` and `.appearanceName`, set them to `{Neon}` and `neon2`, and later restored `{Military}` and `None`. `SetFlat` returned true; after restoring, fresh reads matched the backup. The world initially retained its appearance. The inventory puppet visibly flickered (body/barrel/magazine, not scope).

`Game.GetPlayerSystem():GetInventoryPuppet()` (Codeware) and `TransactionSystem.GetItemInSlot(puppet, AttachmentSlots.WeaponRight)` exposed the preview weapon. Its 77 components included repeated enabled meshes with identical names/hash and two neon2 groups plus a military1/default group, while the independent scope appeared once. Example base mesh `...base1_015286` and muzzle brake each had two neon2 occurrences and one military1 occurrence. This is compatible with overlapping geometry; visual flicker alone does not establish a thread race or that every listed occurrence renders.

Closing/reopening the menu and restoring selectors left count 77. Complete inventory unequip/reequip then changed the preview weapon EntityID from 10104198 to 10104203, while puppet ID stayed 10103710. Count became 57, flicker stopped, body returned to military1. The normal-looking 57-component preview still had two listed groups with repeated names; the 39-component world specimen isn't a preview baseline. No continued accumulation demonstrated merely by reopening the menu.

Limit: shared record state and instantiated composition are separate; restored DB values did not instantly undo preview geometry. Mod hooks remained loaded, so cause of duplicates not isolated. A `true` setter return is not visual success. This is not a deterministic or per-item application mechanism.

## E07 — Tag-only selection, new item creation and context timing

With refresh/decal/geometry/resolver switches false, a further explicit-name+tag experiment yielded world 39 components military1 and preview 11 components `neon2` / invisible at the inspected sample. User also saw alternating visible/invisible/neon outcomes across constructions and an absent icon; these are reported visual observations, not measured concurrency. Restored selectors -> world 39 and normal preview 57.

Tag-only modification (set `visualTags={Neon}`, leave `appearanceName=None`) on an already-owned unequipped item changed the icon to Neon but inspected world/preview still used military1. Setting the tag, adding a new `Items.Preset_Grad_Military` via `Game.AddToInventory`, and later restoring it produced a second item that visually retained neon2 despite a restored Military icon. User observed a preview update while switching, then world weapon changing after exiting inventory. An initial command showed the same old item hash twice because it sampled the held world weapon in the inventory menu. This explains the misleading first comparison; subsequent runs after leaving the menu used distinct IDs (E08).

Limit: no proof that every icon follows the same mechanism, that appearance is selected only at initial creation or that saved state persists over reload. Different contexts visibly update at different times; identify the actual sampled item and entity. No need to repeat mutation merely to establish this distinction.

## E08 — Two owned items, same record, different resolved appearances

After restoring record tag `Military` and appearance `None`, the two specimens were switched repeatedly outside inventory. Both were `Items.Preset_Grad_Military`, had tag Military in the printed dynamic-tag list, `GetItemAppearance=None`, `GetVariant=0`, 39 world components, same five logical part record references with different part seeds, and pimp2 scope meshes. Body mesh appearance was different and repeatedly retained:

| Specimen | ItemID combined hash | RNG seed | Entity IDs on successive draws | Body look |
| --- | --- | --- | --- | --- |
| Original | 18420524535754705585 | 2212566548 | 10104265, 10104272 | military1 |
| Added during Neon tag | 3782379185949477887 | 3235778058 | 10104259, 10104268 | neon2 |

An additional original/neon/original pass printed each mesh's `appearancePath`, `appearanceName` and `meshAppearance`. The barrel, magazines and scope origin hashes exactly matched E02. Original body groups' `appearanceName=military1`; added item's groups `appearanceName=neon2`; scope group `appearanceName=pimp2` in both. Individual meshes in each group could have `meshAppearance=default` or the selected name. Example: secondary barrel mesh and default decal belong to the selected part appearance but retain default mesh appearance. The same origin hashes were observed across all three passes.

Limit: visual selection survives replacement of the observed entity for these items. It does not establish whether the state is in item data, constituent parts, a cache keyed by identity, a seed-driven resolver, or something else. The two items/part seeds differ, and persistence across restart/save/uninstall was not tested. No claim that `GetItemAppearance` or dynamic tags are an exhaustive cosmetic state representation.

## E09 — Live component refresh/load on a naturally attached mesh

Target: original Military Grad `w_rifle_sniper__techtronika_grad__base1_015286`, mesh hash `14768798123914893417`; preflight showed entity and component owner both 10104280, weapon attached=true, component enabled=true, origin and mesh appearance military1. Loaded mesh resource listed `default, panam, buck, military1, military2, neon1, neon2, pimp1, pimp2, scav, soviet`.

The Codeware developer reports that `LoadAppearance` and `RefreshAppearance` on detached components can cause crashes ([issue #51](https://github.com/psiberx/cp2077-codeware/issues/51)); no detached or cloned component was used. Component was reacquired from the live drawn weapon with owner checks for each call. Exposed method declarations: [IComponent.reds](https://github.com/psiberx/cp2077-codeware/blob/main/scripts/Entity/IComponent.reds).

| Operation | Return | Observed visual/state result |
| --- | --- | --- |
| `c:RefreshAppearance()` | true | unchanged military1 |
| `c:LoadAppearance(true)` | true | unchanged military1 |
| `c.meshAppearance=CName.new("neon2"); c:LoadAppearance(true)` | true | body/barrel neon; origin appearance still military1, meshAppearance=neon2 |
| set meshAppearance back to military1; load | true | original restored visually |
| set only `c.appearanceName=neon2`; load | true | part appearance metadata neon2, meshAppearance military1; no visible change reported |
| restore appearanceName=military1; load | true | metadata restored |

Limit: successful on one existing naturally initialized component, no proof of reassembly, decal injection, arbitrary resource replacement, refresh on detached objects, or higher-level part selection. `true` did not imply a visual change in the metadata-only test.

## E10 — Overwatch provenance and integrated scope

World Overwatch component diagnostic queried `ResRef.GetHash(c.appearancePath)`, `c.appearanceName`, `c.meshAppearance`. All 17 listed visual occurrences (including appearance proxy) had the *overall* Grad resource `18409553461461911675`, selected `panam`. These included both magazine meshes, common barrel, Panam decal, suppressor and suppressor decal, six `w_att__scope_sniper_01_...` meshes and proxy. Scope housing mesh appearances were panam, others default. Ordinary Grad scope meshes originated in distinct shared scope resource `11586683210468222389` (E02/E08), including its Militech scope decal not in the Overwatch list.

Limit: an integrated scope can be visually represented by the overall appearance despite its name resembling an external part. Identical name does not imply identical origin. Do not equate part alias, mesh geometry resource, appearance resource or `shared` behavior. Integrated/independent providers in this example are supported by this observation plus E01, not a universal rule for all weapons.

## E11 — Observe extraction callbacks, not game code

Using existing read-only `SSWeaponAssemblyProbe` and `SSWeaponExtractionIdentityProbe` (in `runtime/r6/scripts/ironfixer/WeaponProbes.reds`), armed explicitly via `Game.GetScriptableServiceContainer():GetService(CName.new(...))`, disarmed after capture. They observe Codeware `Entity/Extract` and emit text for component groups; no composition replacement was performed. Some repeated equipment operations and an intermediate neon Grad were included in first capture; group repeats are not independent finished-entity counts. Filtered identity capture used `ArmDetails(CName.new("w_rifle_sniper__techtronika_grad__base1_015286"),false)`.

- Ordinary Grad aggregate visual group included magazine, barrel, standard decal, standard muzzle brake and AppearanceProxyMesh. Separate extraction events included magazine, reload-magazine, barrel and scope groups (with repeated captures).
- Overwatch aggregate group included magazine/barrel, Panam decal, suppressor, suppressor child mesh/decal, six scope components and AppearanceProxyMesh. No separate independent scope extraction in this capture.
- Root builder request record was empty and appearance `None` in both. Matched wrapper definition names were **military1** (5 lines; dependency counts 8/9) or **panam** (3 lines; 8 dependencies). The printed identity-probe `group components: 1` is the count in those individual matched callbacks, not the total weapon or full appearance definition. Do not reconcile it by summing unrelated captures. Root type was also `None` in these lines.

Limit: wrapper definitions can reveal selected appearance even when early builder selectors are absent. Exact correspondence from every extraction callback to final entities and safe mechanics for replacing a group remain unknown. Codeware [releases](https://github.com/psiberx/cp2077-codeware/releases) document fixes for potential `Entity/Extract` crashes; no assumption that all callback stages/versions are safe for mutating components. No game code inspection or new native instrumentation used.

## E12 — Compare structural bindings and providers

After exiting inventory, user queried `c.skinning.bindName` and `c.parentTransform.bindName` for mesh components. An earlier accidentally repeated Overwatch sample was corrected. Relevant observed examples:

| Component/group | Ordinary Grad origin | Ordinary binding (skinning / parent) | Overwatch origin | Overwatch binding |
| --- | --- | --- | --- | --- |
| standard magazine | 9763434339350600801 | Magazine / Magazine | 18409553461461911675 | Magazine / Magazine |
| empty magazine | 3059543384581851843 | MagazineReload / MagazineReload | overall | MagazineReload / MagazineReload |
| base1_015286 and base1_6836 | 6100488538727095390 | Barrel / Barrel | overall | Barrel / Barrel |
| Mesh8082 | barrel | no skinning / base1_015286 | overall | same |
| default decal / Panam decal | barrel | Barrel / Barrel | overall | Barrel / Barrel |
| muzzle_brake0187 / silencer_panam2521 | barrel | root / root | overall | Barrel / Barrel |
| Mesh2246 / Mesh2816 | barrel | no skinning / muzzle_brake0187 | overall | no skinning / silencer_panam2521 |
| scope meshes | 11586683210468222389 | Scope / Scope | overall | Scope / Scope |

Magazine child Mesh7641 parent is the standard magazine mesh in both cases. Overwatch AppearanceProxyMesh has no skinning and parent MagazineReload. The normal scope also has an independent scope decal; Overwatch did not list it. Actual detailed names are available in the user console captures. Repeated names from distinct contexts do not establish uniqueness.

Limit: structural bindings establish meaningful relationships, not universal visual-role classifications. Scope conflict can be detected as a candidate relationship here by combining binding group + provenance + logical recipe, but a general rule for replacing or hiding providers was not tested. The muzzle/suppressor example is evidence against classifying everything by direct binding alone.

## E13 — First live observation-model baseline: same world item, distinct preview receiver

Date: 2026-12-20. Runtime commit `61e9668db9542a30a7903dfff827fa3b2df74ca1`. User supplied the world and inventory `model.summary` outputs and the world-to-world `model.compare` output. Source captures: `Pasted text(20261220-182118).txt` (world), `Pasted text (2)(3).txt` (inventory), and the pasted comparison in chat. No new resource request, selector modification or scripted refresh was part of the prescribed baseline; the captures do not independently establish the full loaded-mod state. Version numbers were not separately captured.

| Observation | World A | Inventory A | World B (natural rebuild) |
| --- | --- | --- | --- |
| Host EntityID | 1 | 10104522 | 1 |
| Weapon EntityID | 10104673 | 10104674 | 10104743 |
| Combined ItemID hash | 18420524535754705585 | same | same |
| Item RNG seed | 2212566548 | same | same |
| Logical slots | 5 | 5 | same logical observation as World A |
| Listed component occurrences | 39 | 57 | 39 |

All three reported the same root item record where present (`Items.Preset_Grad_Military`, TweakDBID hash 714530034 / length 26). World A and Inventory A also reported the same template hash 13036079894144937951, generic entity and transaction appearance `None`, variant 0 / UsesVariants false. Counter and flags were unavailable in the new reader; do not claim a complete independently checked ItemID equality. World A → World B reported zero descriptor additions/removals and `logicalItemComparison=same-observation`. This is a new entity identity carrying equivalent *observed* composition, not proof of cache reuse, an engine reconstruction ordering or unchanged visual rendering. The comparator excludes component owner from its multiset fingerprint by design.

**Context-specific receiver divergence (D09/D10):** The world Receiver slot contained `Items.w_rifle_sniper__techtronika_grad__rcv1`, combined part hash 10847173063999092988 and seed 1814658263. In the inventory weapon's own item-data view that slot instead contained `Items.Preset_Grad_Military`, part hash 10224939814638413193 and seed 2212566548 (the root seed). The other four observed slot/record/hash/seed combinations matched exactly. This is a discrepancy between the sampled item-data views, **not** evidence that the actual owned inventory item was changed. Verify the player-owned transaction item data against the preview weapon's item data in the same inventory context before interpreting the receiver as a proxy/substitution.

**Component provenance:** Counts below are from the compact summaries and include non-mesh components.

| Reported appearance origin | World A | Inventory A |
| --- | ---: | ---: |
| Receiver resource 18161389699085541234 / military1 | 2 | 0 |
| Overall Grad 18409553461461911675 / military1 | 0 | 20 |
| Barrel 6100488538727095390 / military1 | 11 | 11 |
| Magazine 9763434339350600801 / military1 | 3 | 3 |
| Reload magazine 3059543384581851843 / military1 | 2 | 2 |
| Scope 11586683210468222389 / pimp2 | 10 | 10 |
| Zero origin / None | 11 | 11 |
| Total | 39 | 57 |

Comparing the summary descriptor lines while omitting ordinal and owner yielded 20 additional and 2 absent descriptors (not a claim about event order). The two absent world-origin descriptors were the Receiver animated component and AnimationController1721; counterparts in the overall appearance group retained the same printed names and CRUIDs. That overall group contained 16 repeated names (including animated, mesh, light, FX and slot components), the two receiver/controller counterparts, AppearanceProxyMesh and AppearanceVisualController. The scope group remained unchanged in the summary descriptors. The world had 16 mesh-bearing occurrences and the preview had 26 (including the proxy); all exposed masks were 18446744073709551615 and all listed components reported enabled in both contexts. This does not establish which components actually render.

**Identifier collision evidence (D07):** In World A, three distinct named animated components (Barrel, MagazineReload, Magazine) shared the same printed CRUID 2008606090538815488, but had different reported origins and structural parents. In Inventory A the same reported CRUID occurred six times across the separate-part and overall appearance groups. Thus even a world entity's CRUID is not a sufficient occurrence key in this specimen. Preserve class/name/origin/bindings and multiplicity; do not turn these into a universal stable instance identifier.

**Validation boundary:** Live world/inventory summary capture and world-to-world comparison worked for this specimen. Full record graph, factory loading, resource definitions, provider joins, actual render visibility and all other weapon families remain to be live-validated. Do not equate this successful observation pass with a validated refresh or rebuilding route.

**Next read-only test:** While the Grad is selected in inventory, obtain the preview weapon's ItemID, read `TransactionSystem.GetItemData(player,id)` and `preview:GetItemData()` separately, and format each via `model.item`. Record item quantity, host/weapon identity, and Receiver slot records/seeds; repeat after closing inventory/drawing the original. This isolates ownership/data-view differences without new record mutations or depot loads.

## E14 — Preview ownership/lookup discrepancy reproduced after reboot

Date: 2026-12-20. Follow-up to E13. In the first inventory-only check, the preview weapon's ItemID was passed to `TransactionSystem.GetItemQuantity(player,id)` and `GetItemData(player,id)`. Quantity returned 0 and the player item-data view was unavailable, while `preview:GetItemData()` returned five parts. The preview Receiver again referenced `Items.Preset_Grad_Military` with seed 2212566548; this time its combined hash was 12500433689408836098 rather than the earlier 10224939814638413193. The other receiver identity fields remained unavailable in the reader. Source: `Pasted text(20261220-182715).txt` and the user-reported quantity.

The user then rebooted due to unrelated desktop/window glitches. In the new game session, the native value of the naturally held original Grad ItemID was saved outside inventory, then compared with the preview weapon's native ItemID from the inventory puppet's right-hand slot. No global TweakDB writes, explicit appearance changes, or resource loading were requested for this check.

Owned and preview debug representations (identical printed fields, confirmed by the follow-up):

```text
ToItemID{ id = ToTweakDBID{ hash = 0x2A96DCF2, length = 26 --[[ Items.Preset_Grad_Military --]] }, rng_seed = 2212566548, unknown = 0, maybe_type = 0 }
```

| Native ItemID supplied | Owner supplied to GetItemQuantity | Combined hash | Quantity |
| --- | --- | --- | ---: |
| Saved owned ID | Player | 18420524535754705585 | 1 |
| Preview weapon ID | Player | 18420524535754705585 | 0 |
| Preview weapon ID | Inventory puppet | 18420524535754705585 | 1 |
| Saved owned ID | Inventory puppet | 18420524535754705585 | 0 |

**Observed:** identical printed combined hashes do not imply interchangeable native ItemIDs in these transaction lookups, even when the owner argument stays the player. The preview ID returned quantity one with the puppet as owner. This reproduces the preview/player quantity discrepancy in a new session and separates logical inventory identity/ownership from assembly observation. It does not establish a general engine equality contract, exact hash composition, how the preview ID differs from the original, or persistence of the prior session's cache. The follow-up confirmed the two printed debug representations were identical, including `unknown=0` and `maybe_type=0`, and the saved owned ID queried on the puppet returned 0. Thus the complete matrix is diagonal for the tested native values. This establishes that even the full *printed* representation is insufficient to identify interchangeable lookup inputs in this case; it does not establish that all native fields are equal or explain the discrepancy. The debug labels `unknown` and `maybe_type` are labels only; do not identify them as counter/flags without verification. The reboot is a session boundary, not a continuation of the E13 entity lifetime.

**Next read-only check:** the four quantity combinations and printed representations are now captured. Query player-owned item data with the saved owned ID, puppet transaction item data with the preview ID, and the preview entity's own item-data view independently. Retain the native values for the queries rather than reconstructing them from a hash. Compare the Receiver slot and actual assembly in each view. No mutation or new depot requests needed.

## E15 — Owner-scoped transaction views agree with the preview's substituted Receiver

Date: 2026-12-20. Follow-up to E14 in the post-reboot session. The user reinitialized the passive model reference and captured the three logical item-data views while the original Grad was selected in inventory. Source: `Pasted text(20261220-184337).txt`. The inputs were the original native ID retained from the world and the preview's own native ID, not reconstructed IDs.

| View | Receiver record | Combined part hash | RNG seed |
| --- | --- | --- | --- |
| Player transaction (original native ID) | Items.w_rifle_sniper__techtronika_grad__rcv1 | 10847173063999092988 | 1814658263 |
| Puppet transaction (preview native ID) | Items.Preset_Grad_Military | 10224939814638413193 | 2212566548 |
| Preview entity GetItemData() | Items.Preset_Grad_Military | 10224939814638413193 | 2212566548 |

The complete formatted puppet transaction and preview entity logical snapshots were identical. Comparing the complete player transaction and puppet transaction text showed only the Receiver record identity (hash/length/label), combined part hash, and RNG seed differing. The four remaining logical part observations, used/empty slot observations, dynamic tags and variant observations matched. ItemID counter/flags remained unavailable. The observed four common part identities were:

| Logical slot | Combined part hash | RNG seed |
| --- | --- | --- |
| Magazine | 3755810583337211553 | 805549411 |
| MagazineEmpty | 4664115159292613482 | 859047387 |
| Barrel | 17258591397005457617 | 4038501758 |
| Scope | 7183465157955939711 | 2040845723 |

**Interpretation boundary:** The preview-specific Receiver discrepancy is present in the puppet's transaction data, not solely the weapon entity's item-data getter. The player-owned logical Receiver remains the separate Receiver part in the tested view. Together with E13's observation that preview receiver/controller components report the overall weapon appearance origin rather than the independent Receiver origin, this supports a relationship between the preview logical Receiver and the overall appearance provider. It does not prove a causal assembly algorithm, that one record is substituted by a particular engine operation, that both preview getters return the same native object, or that this arrangement is universal. No mutation was needed. The E14 receiver hash variation is still unexplained.

**Model implication:** Preserve the queried native ID, owner/context and data source as separate facts. Entity item-data and transaction-owned item-data may be equivalent observations, but must not be blindly substituted across owners. Keep the existing renderer/refresh path unchanged. The next factory/resource observations can proceed independently: compare exact installed record aliases and the whole-weapon appearance alias with the factory catalogue and loaded definition metadata.

## E16 — First live factory/record/provider joins (inventory context)

Date: 2026-12-20. After E13–E15's baseline, the user explicitly requested the four factory depot resources through the passive observation API, then polled their states. All four were available: entities 16 rows, partEntities 41, weaponAppearances 97, partAppearances 282. The counts agree with the earlier E02 direct resource reads. This is a separate resource-loading experiment, not part of the cache-neutral baseline. Source: `Pasted text(20261220-184656).txt` (formatted `model.links` output) and user-reported factory states.

The observed root item was `Items.Preset_Grad_Military`, combined hash 18420524535754705585, RNG seed 2212566548. No record/item mutation was requested. The model followed the effective record aliases and compared the exact 64-bit resource hashes of the enumerated factory rows with the reported entity template and component origin groups. All candidate/unmatched lookups below reported incomplete=false; that is scoped to the sampled table rows, not proof of exhaustive game registration.

| Logical provider | Effective appearance alias | Factory scope / row | Resource hash | Reported origin group |
| --- | --- | --- | --- | --- |
| Root | Preset_Grad_Default | weaponAppearances / 41 | 18409553461461911675 | 5 |
| Receiver | Preset_Grad_Default | partAppearances / not-observed | — | none via scoped lookup |
| Magazine | w_rifle_sniper__techtronika_grad__mag_std_01 | partAppearances / 169 | 9763434339350600801 | 4 |
| MagazineEmpty | w_rifle_sniper__techtronika_grad__mag_stdr_01 | partAppearances / 170 | 3059543384581851843 | 3 |
| Barrel | w_rifle_sniper__techtronika_grad__base1_01 | partAppearances / 168 | 6100488538727095390 | 2 |
| Scope | w_att__scope_sniper_01 | partAppearances / 145 | 11586683210468222389 | 1 |

The root `entityName=weapon_root` matched entities row 1 and observed template hash 13036079894144937951. The preview Receiver, whose logical item record is the whole preset (E15), reported the same appearance alias `Preset_Grad_Default` and entity alias `weapon_root` as the root. Neither alias matched the respectively scoped partAppearances/partEntities lookup. This is not a missing-resource result: those exact aliases were positively observed in the weapon-level factories for the root. The other four installed parts matched their respective reported origin groups.

**Interpretation boundary:** The data-driven join reproduces the earlier manual conclusions, including the scope's separate provider and the preview Receiver's root-record relationship. The scoped lookup deliberately leaves the Receiver unresolved instead of automatically treating it as an ordinary part or assigning a fallback provider. We have evidence for a cross-factory alias relationship, not yet proof of a universal cross-factory resolution rule or the engine's assembly algorithm. Row and origin group ordinal numbers are local observations, not stable keys. We have not yet sampled the world join with this catalogue or loaded an appearance definition via the new API.

**Next read-only control:** Use the same already-loaded catalogue, exit inventory, draw the same original Grad and capture a world join. Compare the independent Receiver's alias/part resource and whether the whole-weapon resource has a reported origin in this context. Then inspect the exact whole and part appearance paths from the catalogue. Continue to separate resource requests from natural lifecycle sampling.

## E17 — World factory joins before and after the normal equipment sequence

Date: 2026-12-20. Follow-up to E16, using the same already-loaded catalogue. User provided `Pasted text (2)(4).txt` (original world weapon, explicitly no redraw/switch before capture) and `Pasted text(20261220-185034).txt` (after normal unequip → exit inventory → enter inventory → equip). Both formatted provider-join outputs were byte-for-byte identical. They show the same reported root item record/hash/seed as E16, resolving the root's entity alias to the same template candidate. The join output does not include host/weapon EntityIDs; do not claim a new entity instance was measured in this particular comparison, or that menu closure/switching determines reconstruction timing.

| Provider | Factory row | Resource hash | World reported origin group |
| --- | ---: | --- | --- |
| Root, whole Grad appearance | 41 (weaponAppearances) | 18409553461461911675 | none |
| Independent Receiver | 167 (partAppearances) | 18161389699085541234 | 5 |
| Magazine | 169 (partAppearances) | 9763434339350600801 | 4 |
| MagazineEmpty | 170 (partAppearances) | 3059543384581851843 | 3 |
| Barrel | 168 (partAppearances) | 6100488538727095390 | 2 |
| Scope | 145 (partAppearances) | 11586683210468222389 | 1 |

All six appearance aliases resolved to factory candidates with incomplete=false. The whole-weapon alias `Preset_Grad_Default` resolved even though no matching component origin was observed. The world Receiver was `Items.w_rifle_sniper__techtronika_grad__rcv1`, alias `w_rifle_sniper__techtronika_grad__rcv1_01`, seed 1814658263 and combined part hash 10847173063999092988. Its factory row was found and joined to the independent Receiver origin group, unlike the preview result E16. The four remaining provider relationships matched E16. The root entity alias `weapon_root` joined to the observed template candidate in both output files.

**Interpretation boundary:** The predicted world/preview provider distinction was observed, and the world joins remained equivalent across the user's normal equipment sequence. This is stronger evidence for context-specific effective composition than comparing component names alone. It does not show the engine's resolution order, prove that every world item behaves this way, or establish cache invalidation or visual rendering. In particular group index 5 denotes different reported resources in E16 versus E17 and is not a stable global provider identity.

**Next read-only experiment:** request the exact overall Grad and independent Receiver appearance resources via the positively matched factory row paths, then compare their public definition metadata (including any exposed preset/baseEntity/partType fields, names/tags, exposed component arrays). Do not interpret nil/opaque fields as absent authored content. These resource loads are distinct from a natural lifecycle baseline.

## E18 — Runtime-visible whole Grad and Receiver definition catalogue

Date: 2026-12-20. Follow-up to E16/E17. The user requested the exact two factory row paths via the passive model's resource interface and supplied the formatted resource views in `Pasted text(20261220-185443).txt`. Both resources were available. No appearance mutations were requested.

| Public resource field | Overall Grad | Independent Receiver |
| --- | --- | --- |
| Requested resource hash | 18409553461461911675 | 18161389699085541234 |
| baseEntity | 0 | 0 |
| baseEntityType | Rifle Sniper | Rifle Sniper |
| partType | None | Receiver |
| Resource-level preset | userdata exposed; hash/length unavailable | userdata exposed; hash/length unavailable |
| Number of listed definitions | 11 | 11 |
| Resolved dependency count per listed definition | 8 | 1 |

All eleven definitions in each resource had the same names in the same order. Their observed visual-tag arrays differed:

| Definition | Overall Grad visual tags | Receiver visual tags |
| --- | --- | --- |
| default | Default | empty |
| panam | Panam_Grad | empty |
| buck | Buck_Grad | empty |
| military1 | Military | empty |
| military2 | Military | empty |
| neon1 | Neon | empty |
| neon2 | Neon | empty |
| pimp1 | Pimp | empty |
| pimp2 | Pimp | empty |
| scav | Scav_Grad | empty |
| soviet | AirDrop_Weapon | empty |

For all 22 listed definitions: parentAppearance was None, counts of partsValues, partsOverrides and looseDependencies were zero, definition-level preset and components were unavailable, and compiledData was exposed as opaque userdata. Unavailable components are not evidence of an empty authored collection, and dependency counts are not component counts. Resource-level preset was exposed but its type/contents and meaning were not established beyond the userdata observation; the model did not decode it. The zero baseEntity value was actually read, not an unavailable field. This distinguishes the loaded resource view from the authoring workflow discussed in D01/D03.

**Interpretation boundary:** partType provides a direct reported resource-level role for this Receiver. The whole Grad resource has tag-based candidates; the Receiver has corresponding names with empty tag arrays. This supports investigating a whole-definition → named part-definition relationship (consistent with E08/E13), but neither tag propagation, name-based part selection, precedence, shared-part behavior nor a universal role taxonomy is established. Empty tags are not a missing definition; no direct selection rule was tested. Do not equate partType with a semantic classification for all the components inside a provider.

**Next read-only experiment:** compare the same metadata on the independent barrel, magazine/reload magazine and shared scope appearance resources already identified by E16/E17. Determine whether partType, name coverage and tag arrays differ between these providers. The resource-level preset userdata remains a separate public-schema question; do not infer a TweakDB reference from its name alone.

## E19 — Independent Grad part and scope definition catalogues

Date: 2026-12-20. Follow-up to E18. The four exact appearance resource aliases from E16/E17 were requested through the observation model; all four public resource views were available. Source: user-provided `Pasted text(20261220-190254).txt`. No record/appearance mutations requested.

| Resource alias | Requested hash | baseEntityType | partType | Definitions | Resolved dependency counts |
| --- | --- | --- | --- | --- | --- |
| w_rifle_sniper__techtronika_grad__base1_01 | 6100488538727095390 | Rifle Sniper | Base | 11 | 8–11 |
| w_rifle_sniper__techtronika_grad__mag_std_01 | 9763434339350600801 | Rifle Sniper | Magazine | 11 | 5 each |
| w_rifle_sniper__techtronika_grad__mag_stdr_01 | 3059543384581851843 | Rifle Sniper | Magazine Reload | 11 | 4 each |
| w_att__scope_sniper_01 | 11586683210468222389 | Attachment | Scope | 11 | 7–8 |

The three internal providers expose the same eleven definition names in the same order as the whole Grad and Receiver in E18. The scope exposes default, panam, buck, breakthrough, military1, military2, neon1, neon2, pimp1, pimp2, reed; scav and soviet are absent from this enumerated scope resource. All 44 definitions expose empty tag arrays, None parentAppearance, zero partsValues/partsOverrides/looseDependencies counts, unavailable components and definition-level preset, and opaque compiledData userdata. All four resources report zero baseEntity and opaque resource-level preset userdata with hash/length unavailable. The observed Base role corresponds to the provider linked to the Barrel inventory slot in E17; Magazine Reload corresponds to MagazineEmpty. This is a specimen-specific correlation, not role/slot name equality. Dependency counts are not component counts.

**Interpretation boundary:** named appearance coverage and explicit provider roles are suitable for diagnostics; do not assume an independent attachment shares the weapon's selection domain or supports every whole-weapon definition. Empty tags in an independent resource do not establish where its selectors are evaluated. Scope role does not distinguish an integrated scope from an independent scope on its own; use provenance and logical composition as well.

**Hypothesis (not a result):** the item's RNG seed, and possibly inner part seeds, could participate in reproducible selection from candidates supplied by selectors/records/definitions. A modulo-based selection is one illustrative possibility only. E08 shows repeated appearance choices with retained item/part seeds across new entities but does not isolate seed causality or distinguish deterministic selection from retained choice/cache. E04's empty shell with a forced entity appearance is consistent with missing composition context, but missing seed, missing assembly inputs and other causes are not established. Do not implement or document a rolling formula. A read-only session-boundary comparison of the same distinct owned items, with exact IDs, part identities/seeds, record selector values and component appearances, could test reproducibility without altering seeds, records or attachments.

## E20 — Save reload and process restart: two Grad instance observations

Date: 2026-12-20. Follow-up to E08/E13/E19. User ran three passes with a dedicated manual save: A baseline, B loading the save in the same process, C full game restart and loading the same save. Capture world-held weapons outside inventory using `model.capture("world",true)`; no explicit resource request, appearance/attachment mutation or scripted refresh was requested. Four SkinShaker pipeline switches were instructed to be disabled and selectors checked, including after restart; their console replies and saved-finish diagnostic were not supplied in these dumps. This is not a mod-free control. Source dumps, identified by internal phase labels: A `Pasted text(20261220-191156).txt`, B `Pasted text (2)(5).txt`, C `Pasted text (3)(1).txt`. The latter contained the original Grad twice; reject its copy entry. User confirmed slot 2 had not been selected and supplied a corrected C copy capture in `Pasted text(20261220-191808).txt` with expected hash and seed. Both weapons report host EntityID 1 and record Items.Preset_Grad_Military.

| Specimen | Combined hash | Root RNG seed | A entity | B entity | C entity | Internal provider definition (all passes) |
| --- | --- | --- | --- | --- | --- | --- |
| Original | 18420524535754705585 | 2212566548 | 10104882 | 10105271 | 10105265 | military1 |
| Copy | 3782379185949477887 | 3235778058 | 10104876 | 10105273 | 10105267 | neon2 |

Each specimen's five installed part records, hashes and seeds, dynamic tags (including Military), variant state, template, effective record graphs, component list and groups remained identical across A/B/C except for its entity ID and 39 component owner IDs. This was checked by parsing the formatted value-only snapshots and comparing all fields, not just component names or counts. Both specimens have appearanceName=None and visualTags=[Military] in the observed effective root record; the root entity and transaction appearance observations are None. Each has 39 components: 11 Barrel-origin, 3 Magazine-origin, 2 MagazineReload-origin, 2 Receiver-origin (18 internal provider occurrences combined), 10 scope-origin with pimp2, and 11 with zero appearance resource and None appearance name. Component origins, names, order, mesh hashes, mesh appearances, bindings and masks are unchanged for each specimen across the three passes. Both retain distinct observed logical identities; flags and uniqueCounter remain unavailable.

A cross-specimen difference: `w_rifle_sniper__techtronika_grad__base1_6836` has chunkMask 18446744073709551615 (0xFFFFFFFFFFFFFFFF) on the original and 18446744073709551613 (0xFFFFFFFFFFFFFFFD, bit 1 cleared) on the copy, unchanged across A/B/C. The actual chunk's geometry/visibility semantics were not identified. The copy has four mesh appearance selections of neon2 where the original has two military1 and two default; the independent scope stays pimp2. This is a distinction in observed component data beyond mesh material name, not proof of actual draw submission.

**Result:** the previously observed neon selection is reproducible across natural entity replacement, same-process save reload and full game restart for this specimen, despite unchanged effective Military selectors. A purely transient state tied solely to one entity or solely to one process cannot by itself explain the observed repeatability. Persistence/reconstruction of a chosen value, deterministic derivation from persistent inputs (including but not limited to seeds), mod-side restoration or another mechanism remain possible. No seed formula, precise storage location, cache key, serialized save content or actual rebuild implementation is established. This result is scoped to the sampled installed setup with earlier TweakDB experiments, not vanilla or universal behavior. Entity IDs are sampled per session, not a global persistent identity.

**Next experiment:** separate natural lifecycle/assembly correlation, with ordered exposed event observations and before/after model captures. Do not mix selection mutation or rebuilding methods into this baseline. A clean mod-free control, save/uninstall behavior and specific refresh/reassembly API trials remain open.

## E21 — Live observer validation: world hand switch and secondary assembly

Date: 2026-12-20. First successful live run of the opt-in lifecycle recorder after the boolean-comparison compiler fix (4edaf76). Three representations of the same trace: compact `Pasted text(20261220-194259).txt`, event details `Pasted text (2)(6).txt`, full `Pasted text (3)(2).txt`. User reports switching equipped weapons. Automatic intervention flag false at start, end and sampled points; not a mod-free control. All nine configured callback registrations reported success. 72 native rows (58 Extract, 1 Assemble, 1 Initialize, 2 Attach, 2 AfterAttach, 5 Reassemble, 2 Detach, 1 Uninitialize), 212 ignored non-weapon lifecycle callbacks, five context samples, zero dropped events/samples/marks and zero truncated event rows. Extract is deliberately unfiltered; 52 of 58 Extract rows are other or non-target observations. The world switch was first sampled at elapsed 7.950s, after native row 24. Manual mark "Switched to slot 2" at 22.723s after row 60 is a delayed action annotation, not an engine timestamp.

| Native row | Event | Entity ID | Item / count |
| --- | --- | --- | --- |
| 17 | Detach | 10105272 | Original Grad hash 18420524535754705585 |
| 18 | Detach | 10105273 | Same observed original item hash, different entity |
| 19–20 | Attach / AfterAttach | 10105274 | Copied Grad hash 3782379185949477887, 39 components at both |
| 21 | Uninitialize | 10105273 | Original item hash; not the world-held entity from row 17 |
| 22 | Extract | 10105378 | Root template 13036079894144937951, 10 template components, record invalid |
| 23 | Assemble | 0 | Weapon type, 10 components, invalid record/item; adjacent but not proven same entity |
| 24 | Initialize | 10105378 | 10 components, invalid item/record |
| 25–26 | Attach / AfterAttach | 10105378 | Copied Grad hash, 11 components at both |
| 27–31 | Extract | 0 | Five custom appearance groups, same reported template, item/record not identified |
| 32–36 | Reassemble | 10105378 | Copied Grad hash, 57 components at all five callbacks |

Initial world sample entity 10105272 with 39 components, original Grad seed 2212566548 and military1 internal providers. Subsequent world samples 10105274 with 39 components, copy seed 3235778058 and neon2 internal providers. Scope pimp2 in both. The switch comparison has 18 removed and 18 added descriptor occurrences; a specimen change rather than an observed reassembly. Final world sample after row 72 retains the same entity and descriptor multiset as after row 24. Inventory sample unavailable both at baseline and end. No recorded build/reassembly events for entity 10105274 in this interval; already populated at Attach. This supports reuse, not a proven cache lifetime. The independent 10105378 entity shares the observed copied item identity but is not the sampled world-held entity; its role and owning context are unknown. Do not equate it with the inventory puppet based on component count alone.

The 10 template component descriptors at row 22 match row 23/24 descriptors; row 25/26 adds entPlaceholderComponent. At rows 27–31 the extraction group observations are respectively None/neon2 (20), Magazine/neon2 (3), Magazine Reload/neon2 (2), Base/neon2 (11), Scope/pimp2 (10). The 11 components at row 26 plus the five groups (46 occurrences total) exactly match the multiset of component names at row 32, including duplicates. All five Reassemble callbacks list 57 occurrences, 41 distinct names; the full recorded textual descriptor multisets (name/class and exposed skinned appearance fields) are equal but ordering differs. No claim that no work occurred between callbacks, or that descriptors constitute complete component identity. For the extracted skinned mesh occurrences, appearanceName is None and selected meshAppearance is already exposed; in the matching reassembled names meshAppearance is unchanged while appearanceName becomes neon2 or pimp2 (19 skinned occurrences across the five groups). No direct extraction owner identity was exposed, so the exact name multiset and sequence corroborate composition but are not an identity join.

**Next experiment:** in a quiet location, record one short direct slot 2 → slot 1 → slot 2 switch without inventory access, using marks immediately before actions if desired. Check whether each previously drawn entity reattaches or a different entity appears, and whether distinct secondary entities are built/retired. Separately record opening/closing inventory without equipping or modifying anything; compare actual inventory puppet observation and native IDs. Keep these contexts separate. Current observer is live-validated for this trace only; registration is not exhaustive delivery, periodic samples can miss short-lived entities and other unidentified callbacks are possible.

## E22 — Return switch and inventory correlation: retained world and preview entities

Date: 2026-12-20. Follow-up to E21, in the same game session. Full observer reports: A `Pasted text(20261220-195152).txt` (direct switch from slot 2 to slot 1), B `Pasted text (2)(7).txt` (open/close inventory without changing equipment). Intervention false at baseline, end and sampled points; not a mod-free control. Both reports have zero dropped rows, samples or marks and zero truncated event rows. A: 71 native rows, 57 Extract (51 other/non-target), 1 Assemble, 1 Initialize, 2 Attach, 2 AfterAttach, 5 Reassemble, 2 Detach, 1 Uninitialize; 214 ignored nonweapon lifecycle callbacks, five context samples. B: 20 Extract (13 NPCPuppet, 6 vehicleCarBaseObject, 1 gameItemObject), no recorded weapon lifecycle callbacks, 79 ignored nonweapon callbacks, five context samples. Annotations are user action anchors, not engine timestamps.

| A row | Event | Entity ID | Observed item/count |
| --- | --- | --- | --- |
| 19 | Detach | 10105378 | Copy hash 3782379185949477887 (E21 secondary) |
| 20 | Detach | 10105274 | Copy world entity |
| 21–22 | Attach / AfterAttach | 10105272 | Original hash 18420524535754705585, 39 components |
| 23 | Uninitialize | 10105378 | Copy secondary |
| 24 | Extract | 10105422 | Template 13036079894144937951, 10 components |
| 25 | Assemble | 0 | Weapon type, 10 components, invalid item; adjacency only |
| 26 | Initialize | 10105422 | 10 components, item unavailable |
| 27–28 | Attach / AfterAttach | 10105422 | Original hash, 11 components |
| 29–33 | Extract | 0 | Same template, five groups, item unavailable |
| 34–38 | Reassemble | 10105422 | Original hash, 57 components at each |

A mark "Switching to slot 1" at 12.194s after row 14. Baseline world 10105274 (39, neon2); first changed world sample at 14.370s after row 38, original 10105272 (39, military1), 18 added/18 removed descriptor occurrences (different specimen), scope pimp2 both. End sample at 38.097s after row 71 shows zero descriptor difference from the changed sample. Both world IDs were already observed in E21; no build callbacks for either reused world entity during the two switch intervals. No claim about eviction/lifetime, or all paths. Inventory context unavailable in A.

A repeats E21's 10 → 11 → 57 sequence: groups None/military1 (20), Magazine/military1 (3), Magazine Reload/military1 (2), Base/military1 (11), Scope/pimp2 (10). Row 28 names plus rows 29–33 group names equal row 34 name multiset exactly (57 occurrences, 41 distinct names); all five Reassemble textual descriptor multisets are identical. Nineteen extracted skinned descriptors differ in appearanceName (None before, selected name after), with meshAppearance retained. Group extraction IDs remain zero; this is not a direct owner join. The early 11-component stage is consistent with E04's empty shell, not evidence that forcing an entity appearance creates the same request or that adding parts alone repairs it.

B mark "Opening inv" at 8.873s after row 11; first available inventory sample at 10.473s, after row 11, host 10105060 and held weapon **10105422**, 57 components, original item hash/seed 18420524535754705585/2212566548. All 57 names including multiplicities match A row 34. This is a direct same-session entity ID correlation to the inventory puppet and not an inference from component count. It identifies A's newly built entity; E21's previous secondary 10105378 was not itself sampled on the puppet, although its matching lifecycle is consistent with the same role. B mark "Closing inv" at 23.948s, after row 11; end at 31.191s after row 20, inventory snapshot identical to earlier inventory sample including host/weapon ID, and world baseline/end snapshots identical (10105272, 39). A final world and B baseline world snapshots also equal. Menu visibility isn't sampled independently; the user marks report the actions, and the final reachable inventory entity does not prove the menu remained open. No target build/reattachment was observed during B. In this case the preview entity is prepared during the switch before inventory opening and remained reachable after reported closure; opening/closing alone did not require an observed rebuild.

**Next isolated natural trials:** holster/redraw the same weapon outside inventory; separately remove/re-equip the same owned weapon via equipment UI with distinct marks and verify ID/seed before/after. Record whether world or preview entity IDs change, which callback stages appear, and group/descriptor changes. These distinguish a normal attachment change from equipment-driven replacement before introducing targeted appearance operations. Keep automatic intervention off; no scripted appearance or part mutations in this phase.

## E23 — Holster/redraw and equipment-slot removal/reequip

Date: 2026-12-20. Same session and original Grad as E22. Full traces A `Pasted text(20261220-200114).txt` (holster/redraw), B `Pasted text (2)(8).txt` (inventory middle-click unequip, exit, reopen, re-equip via character weapon selection, exit/draw). Automatic intervention false at start/end and all samples. Both have zero dropped rows/samples/marks and zero truncated event rows; not mod-free. A: 60 rows (46 Extract, 40 other/non-target; 1 Assemble, 1 Initialize, 2 Attach, 2 AfterAttach, 5 Reassemble, 2 Detach, 1 Uninitialize), 175 ignored nonweapon callbacks, 9 samples. B: 62 rows (40 Extract, 28 other/non-target; 2 Assemble, 2 Initialize, 2 Attach, 2 AfterAttach, 10 Reassemble, 2 Detach, 2 Uninitialize), 124 ignored callbacks, 8 samples. Root record Items.Preset_Grad_Military, combined hash 18420524535754705585, RNG seed 2212566548 in both contexts when available. Scope pimp2, internal military1.

### A — Holster and draw

Marks Holstering 5.276s after row 7, Redrawing 18.919s after row 33. At baseline world 10105272/39, preview 10105422/57, host 10105060. Rows 18–20 detach preview 10105422, detach world 10105272, uninitialize preview. At 10.828s after row 20 both host lookups lack a held weapon. Rows 37–38 attach/afterattach world 10105272 already at 39. Row 39 Extract preview 10105472, 10 template occurrences; row 40 Assemble entity 0 at 10; row 41 Initialize 10105472 at 10. At 21.884s (sample anchor after row 41), world 10105272 observed at 39, and inventory host 10105060 directly reports weapon 10105472 with 11 components, attached=false, root item and all five installed parts available. This independent periodic observation is not an atomic callback snapshot. Its component name multiset matches row 43 AfterAttach exactly.

Rows 42–43 Attach/AfterAttach preview 10105472 at 11. Rows 44–48 extract the same five groups as E22 (None/military1 20, Magazine/military1 3, Magazine Reload/military1 2, Base/military1 11, Scope/pimp2 10). All names plus row 43 names exactly match each of rows 49–53 Reassemble 10105472 at 57; all five full textual descriptor multisets equal; 19 extracted skinned descriptors acquire appearanceName while retaining meshAppearance. At 22.137s after row 53, independent sample of same preview ID/host/root item has attached=true, 57 components, exactly 46 added descriptor occurrences and zero removed; its entire logicalItem observation equals the earlier 11-component sample. Approx 253ms between sample timestamps is not a measured build duration. End at 29.532s after row 60; world baseline/end snapshots exactly equal (all fields), preview baseline/end equal except entity ID, 57 component owner IDs, and Receiver part combinedHash (below).

### B — Remove from equipment slot then re-equip

Marks: opening 10.032s after row 7; unequipping 21.950s after row 7; reopening 41.169s after row 23; reequipping 52.499s after row 25; exiting after equipped 70.226s after row 53. These are action anchors, not engine timestamps.

| Row(s) | Event | Entity ID / observation |
| --- | --- | --- |
| 8–9 | Detach / Uninitialize | Old preview 10105472 |
| 10–11 | Detach / Uninitialize | Old world 10105272 |
| 26–27 | Extract | New preview 10105493 and new world 10105494, 10 template occurrences each |
| 28–29 | Assemble | Entity 0, 10 each; exact pairing unavailable |
| 30–31 | Initialize | 10105493, 10105494, 10 each |
| 32–33 | Attach / AfterAttach | Preview 10105493, 11 |
| 34–43 | Extract | Ten interleaved groups, entity IDs zero |
| 44–48 | Reassemble | World 10105494, 39 each |
| 49–53 | Reassemble | Preview 10105493, 57 each |
| 54–55 | Attach / AfterAttach | World 10105494, 39 (after reported exit) |

At 26.072s after row 9 preview has no held item; world missing at 31.667s after row 11. At 58.866s after row 53 new preview 10105493/57 sampled on same host 10105060, and at 72.770s after row 56 new world 10105494/39 on host 1; end 80.533s after row 62, both unchanged. Preview and world snapshots match respective native reassembly name multisets. Both old entities received Uninitialize; no claim about memory destruction. World reassembly occurs before recorded world Attach, unlike preview's initial Attach before reassembly. Both new entities already built before inventory exit annotation. At world Attach the textual descriptor multiset exactly matches Reassemble. All five callbacks for each entity expose equal descriptor multisets, not proof of no work.

Ten extraction rows have one Receiver/military1 (2), one None/military1 (20), two each Magazine/military1 (3), Magazine Reload/military1 (2), Base/military1 (11), Scope/pimp2 (10); paired same-role descriptors equal exactly. Candidate world composition: 10 initialization names + Receiver 2 + Magazine 3 + Magazine Reload 2 + Base 11 + Scope 10 + one entPlaceholderComponent observed in final reassembly = 39 (39 distinct names). Its placeholder addition stage is not observed directly. Candidate preview composition: 11 afterattach + None 20 + Magazine 3 + Magazine Reload 2 + Base 11 + Scope 10 = 57 (41 distinct names). Both multisets match respective final names exactly. World has 13 skinned descriptor occurrences added from groups which differ by appearanceName, preview 19. Both common group copies are indistinguishable by these textual descriptors; do not assign their exact extraction rows to an owner. The None group's names minus Receiver group names exactly equal the 18 additional name occurrences in preview relative to world. This corroborates E15's differing Receiver view, not an instruction to manually add/remove components.

World baseline/end snapshots in B equal except entity ID and 39 component owner IDs; all item and part observations retained. Preview baseline/end equal except entity ID, 57 owner IDs, and Receiver part combinedHash: E22/A baseline 192723905145056108, A redraw 8109870325972365001, B re-equip 11699069619656553021. That slot reports Items.Preset_Grad_Military and seed 2212566548 in each preview, whereas world Receiver record Items.w_rifle_sniper__techtronika_grad__rcv1 has seed 1814658263 and hash 10847173063999092988 throughout. Remaining four part identities equal world/preview and across both trials. Optional item flags and counter are unavailable; do not infer why hash changes despite record/seed equality.

**Result:** equipment-slot unequip/re-equip is a natural route observed to retire and reconstruct both entities for the same owned item, unlike holster/redraw which reuses world entity and reconstructs preview. Not yet a supported scripted refresh or reconstruction API, not evidence that any particular selector is invalidated. Preview assembly has the same logical parts before and after the observed visual population. Next isolate an ordinary UI removal/reinstall of the same independent scope if the equipment UI permits it, with no global selectors/explicit script operations, observing whether logical part change is accompanied by in-place component reassembly or entity replacement. See [natural lifecycle](weapon-appearance-lifecycle.md).

## E24 — Scope replacement, empty slot, reinsertion and default restoration

Date: 2026-12-20. Same original Grad as E23; user reports default scope cannot be removed directly in their current setup, but can be replaced; an installed alternative can be removed. User suspects other mods enable this interaction. Do not generalize to vanilla, infer slot permissions from logical part presence, or infer physical adapter classification from slot names. Two full observer traces: A `Pasted text(20261220-201844).txt` (default → alternative → empty → alternative); B `Pasted text (2)(9).txt` (freshly drawn empty Grad → open inventory → install default). User removed alternative between captures; no trace of that intervening operation. Intervention false at start/end and all samples. Both have zero dropped rows/samples/marks and zero truncated event rows. A 98 rows (34 Extract, 28 Reassemble, 6 each Assemble, Initialize, Attach, AfterAttach, Detach, Uninitialize), 0 ignored callbacks, 11 samples. B 56 rows (34 Extract, 10 Reassemble, 2 each Assemble, Initialize, Attach, AfterAttach, Detach, Uninitialize), 100 ignored callbacks, 6 samples, 22 unrelated Extract rows. Root combined hash 18420524535754705585, RNG seed 2212566548 unchanged; record Items.Preset_Grad_Military. All four nonscope world part identities unchanged; preview Receiver combined hash changes as in E23.

| Stage | World entity/count | Inventory entity/count | Scope |
| --- | --- | --- | --- |
| A baseline | 10105494 / 39 | 10105493 / 57 | default |
| A replace | 10105499 / 46 | 10105500 / 64 | alternative |
| A remove | 10105501 / 29 | 10105502 / 47 | empty |
| A reinsert | 10105503 / 46 | 10105504 / 64 | alternative |
| B baseline | 10105505 / 29 | 10105506 / 47 | empty |
| B restore | 10105510 / 39 | 10105511 / 57 | default |

A marks at 8.883s after row 0, 20.110s after row 34, 29.384s after row 64. Changed mature samples at 11.714s after row 34, 22.669s after row 64, 35.187s after row 98. End at 43.910s after row 98. B marks 16.930s after row 20, 46.777s after row 22; changed sample 50.089s after row 56, end 56.438s. Exact action times and menu visibility not independently measured.

Every captured change rebuilds both entities (old IDs detach/uninitialize, two new IDs extract/assemble/initialize and reassemble). A rows 1–34 replacement, 35–64 removal, 65–98 reinsertion; B rows 23–56 restoration. A removed scope's world entity 10105501 sampled at 22.408s after row 50 with 11 components, attached=true and all four remaining logical parts; at 22.669s after row 64 same entity and item, 29 components with exactly 18 descriptor occurrences added and zero removed. This independently observes world population analogous to preview in E23; timestamps are sample intervals, not engine build timing.

**Correction to context-specific ordering inferred from E23 B:** in all four E24 operations, the *world* entity receives Attach/AfterAttach with 11 before its first Reassemble: A rows 8–9 before 18–22, 42–43 before 51–54, 72–73 before 87–91; B rows 30–31 before 40–44. In A reinsertion the *inventory* entity 10105504 receives all five Reassemble callbacks at 64 before Attach/AfterAttach at rows 97–98. In the other E24 operations the inventory entity attaches at 11 before its reassembly. Context is joined by sampled EntityID and host, not by attach ordering or component count. Therefore neither the E23 order nor the E24 order is a universal context invariant; no operation may assume an Attach callback always sees a fully populated weapon.

| Logical scope | Record | Combined hash | Seed | Provider hash / definition | Extracted occurrences |
| --- | --- | --- | --- | --- | --- | --- |
| Default, A baseline and B restored | Items.w_att_scope_sniper_01 | 7183465157955939711 | 2040845723 | 11586683210468222389 / pimp2 | 10 (B) |
| Alternative, first A install | Items.w_att_scope_short_02 | 852697260477275750 | 100047514 | 6275425201187524435 / neon1 | 17 |
| Alternative, A reinsert | Items.w_att_scope_short_02 | 14719806543116553471 | 100095028 | 6275425201187524435 / neon1 | 17 |
| Empty | No installed Scope entry | — | — | No scope extraction/group observed | 0 |

Alternative scope first and second observed item IDs differ despite same record and same appearance; cannot conclude original physical item instance was reinserted. Default restoration matches original observed identity fields. Alternative provider includes 9 skinned mesh occurrences, two select meshAppearance neon_1 (not neon1), seven default; also slot, stats, scanning, vision, widgets, animation and workspot components. Names overlap with other providers, so a name or mesh prefix alone cannot isolate every component in a scope provider. All mature scope-origin components report the provider definition name. No scope adapter-named component or separate adapter extraction group observed; visual rendering/hidden integrated geometry not independently verified. All eight Base extraction textual descriptor multisets are identical. In B empty→default both mature snapshots add exactly 10 scope descriptor occurrences, zero removed; A replacement adds 17, removes 10; reinsertion adds 17, removes zero relative to mature empty. The intermediate A removal comparison is 35 removed (11-component shell), not final 35 removed; comparing mature descriptions by origin gives only 17 scope occurrences absent. The mature non-scope component descriptors are unchanged in these transitions including observed masks and mesh appearances. A empty snapshots match B fresh empty in all world fields except entity/29 owner IDs and preview except entity/47 owner IDs and Receiver combined hash. A baseline vs B restored similarly equal except world entity/39 owner IDs and preview entity/57 owner IDs/Receiver combined hash. A alternative first vs final equal except entity/owner IDs and changed scope combined hash/seed (plus preview Receiver hash).

Candidate name multiset correspondence (overlapping provider names not unique occurrences): world 11 + Receiver 2 + Magazine 3 + Magazine Reload 2 + Base 11 + scope N = 29 + N; preview 11 + None 20 + Magazine 3 + Magazine Reload 2 + Base 11 + scope N = 47 + N. Exact multisets checked for all eight assembled entities against nearby groups and initial component names (A reinsertion preview initialized at 10 and final includes additional entPlaceholderComponent). Paired common-role groups indistinguishable by textual descriptor; early group entity IDs zero. Within each assembly there are four Reassemble callbacks if no scope, five if scope present (28 in A, 10 in B); textual descriptor multiset equal across each set. Correlation with observed group count is not proof of one callback per part or execution order. No partial in-place replacement observed via these UI actions; new entity per context each time even when only one provider's final descriptors differ. No scripted refresh tested. Next: investigate supported appearance operation separately with observer, same controlled specimen and reversible recovery; confirm actual adapter visuals if relevant. [Natural lifecycle](weapon-appearance-lifecycle.md).

## E25 — Explicit ChangeItemAppearanceByName and natural switch follow-up

Date: 2026-12-20. Source `Pasted text(20261220-202746).txt`. User performed CET `local p=Game.GetPlayer(); Game.GetTransactionSystem():ChangeItemAppearanceByName(p,p:GetWeaponRight():GetItemID(),CName.new("neon2"))`, then switched to slot 2, switched back to slot 1, opened/closed inventory and reports default original Grad appearance in inventory. Initial mark "ChangeItemAppearanceByName neon2" at 4.113s after row 2; later actions unmarked (reported order, not measured timestamps). No return value captured. Intervention false at start/end and all samples; not mod-free. 68 rows (39 Extract, 26 unrelated; 11 Reassemble, 4 each Detach/Attach/AfterAttach, 2 each Uninitialize/Assemble/Initialize), 125 ignored nonweapon callbacks, 9 samples, no drops/truncation.

Baseline world entity 10105510, 39 components, item hash 18420524535754705585/seed 2212566548, entity appearance and transaction appearance None, military1 internal providers, pimp2 scope. Preview 10105511, 57, same root observed item, host 10105060. Row 3 Extract reports template hash 13036079894144937951, definition neon2, entity ID 0, type None, invalid request record, no item; sole line "template | count=0", no custom groups observed. Row 4 Reassemble reports existing world 10105510 with 11 components; no new entity or attach callback in this direct-operation interval. At sample 8.393s after row 4, world same entity/host/root item and attached=true, both entity and transaction appearance neon2, complete logicalItem observation identical to baseline including all five installed parts; 28 descriptor occurrences removed, zero added. Removed provider distribution Receiver 2, Magazine 3, Magazine Reload 2, Base 11, Scope 10. Remaining 11 have resource zero/appearance None, same descriptor multiset as baseline non-appearance shell. Thus the transaction name change did not reconstruct provider components and included scope removal from component collection without removing the logical part. Empty Extract request is temporally correlated, not an identity join; exact failure reason unknown.

| Rows | Event | ID / count |
| --- | --- | --- |
| 18–22 | Detach original preview and world; attach/afterattach copy; uninitialize original preview | Old preview 10105511, world 10105510; copy world 10105274 / 39 |
| 23–37 | Construct copy preview | 10105515, 10 → 11 → 57; groups None/neon2 20, Magazine 3, Magazine Reload 2, Base 11, Scope/pimp2 10 |
| 41–45 | Detach copy preview and world, attach/afterattach original; uninitialize copy preview | 10105515, 10105274, original 10105510 / 11 |
| 46–60 | Construct original preview | 10105516, 10 → 11 → 57; groups None/military1 20, Magazine 3, Magazine Reload 2, Base 11, Scope/pimp2 10 |

At 27.701s after row 38 copy world and preview sampled at 39 and 57, internal neon2 and scope pimp2. At 29.770s after row 60 original world 10105510 still at 11, entity/transaction appearance neon2 and its complete snapshot identical to post-operation sample. Original preview 10105516 at 57, entity/transaction appearance None, internal military1 and scope pimp2. End at 39.884s after row 68: both snapshots identical to after row 60. Original preview baseline/end equal on all fields except entity ID, 57 owner IDs, and preview Receiver combined hash 11732164227326917297 → 6129526381072409046. User-observed default preview agrees with descriptors. No target build after row 60; exact menu timing not sampled. Switching back reattaches the existing damaged world assembly and does not repair it; new preview remains unaffected by observed world-scoped explicit name. Not proof that other transaction operations are context-local or that explicit name cannot persist across save or equipment replacement. No storage location or cache key inferred.

**User clarification:** E24's "adapter" hypothesis concerns a possible internal assembly helper/refresh condition, not a physical rail/mesh; absence of adapter-named components does not test this. User suggests differing load/availability of components could explain interleaved extraction/callback order; candidate hypothesis only. No queue implementation or scheduling mechanism established.

**Next isolated operation:** while original world still at 11, call the previously used ResetItemAppearance once under observer, no switching/menu operations. Check whether names reset, whether an empty or populated extraction occurs, world ID and provider counts, preview state, and actual visual outcome. If still incomplete, separately record natural equipment-slot removal and re-equip of same owned item, with reset having been observed, or reload the disposable save if needed. Avoid saving experimental state. See [scripted rebuilding trials](weapon-appearance-rebuilding.md).

## E26 — Isolated ResetItemAppearance on incomplete world assembly

Date: 2026-12-20. Source `Pasted text(20261220-203626).txt`. Follow-up to E25, same original drawn Grad, no further switch/menu operation instructed. CET operation `local p=Game.GetPlayer(); Game.GetTransactionSystem():ResetItemAppearance(p,p:GetWeaponRight():GetItemID())`; mark "ResetItemAppearance only" at 4.695s after row 3. No return value captured. All nine callback registrations reported success, capture stopped normally. Automatic intervention false baseline/end/all samples; 28 Extract rows (14 vehicleCarBaseObject, 7 NPCPuppet, 6 vehicleAVBaseObject, 1 gameItemObject), all outside target; 123 ignored nonweapon lifecycle callbacks; four samples, zero dropped/truncated records. No observed weapon Extract/Assemble/Initialize/Attach/AfterAttach/Reassemble/Detach/Uninitialize callbacks. End 22.774s after row 28.

World baseline and end snapshots exactly identical in every field and both match E25 final world snapshot: 10105510 on host 1, same owned item hash 18420524535754705585/seed 2212566548, entity appearance and transaction appearance neon2, attached=true, 11 non-appearance shell components, all five logical installed part identities unchanged. Inventory baseline/end likewise exactly identical and match E25 final inventory snapshot: 10105516 on host 10105060, same observed root, 57 components, entity and transaction appearance None, military1/pimp2 providers. Both model comparisons zero additions/removals. No changed intermediate periodic snapshot was emitted. Exact equality refers to available observations, not underlying hidden state or component instance identity.

**Result:** Reset did not clear either reported appearance name or repopulate the world providers in this observation window, and no relevant callback was observed. No proof that it performed no internal work or that its behavior generalizes. Earlier E05 paired Change/Reset experiment was ambiguous, now isolated for this specimen. No crash observed through report completion; no guarantee future operations on this incomplete assembly are safe. Do not retry Reset in a loop or proceed with arbitrary direct component/slot mutation. If user chooses further testing on disposable save, natural equipment-slot unequip and re-equip of same owned item is the next separate experiment (E23 normal baseline, recovery not yet demonstrated under E25/E26 state). Alternatively reload the pre-experiment save, especially if unstable; no save in experimental state. See [scripted rebuilding trials](weapon-appearance-rebuilding.md).

## E27 — Recovery from incomplete world entity: inventory-only vs exit with empty equipment slot

Date: 2026-12-20. Following E25/E26, same original Grad and session. User supplied two full traces: A `Pasted text(20261220-204043).txt` (unequip/re-equip without separately reported menu closure between actions), B `Pasted text (2)(10).txt` (unequip, close inventory, reopen, re-equip, exit; user confirms restored game-held appearance). User also proposes testing Reset on a populated assembly; neither supplied trace contains a Reset mark or an observed Reset call, so do not treat these as that separate test. Automatic intervention false baseline/end/all samples, not mod-free. A: 45 rows (23 Extract, 11 unrelated; 10 Reassemble, 2 each Detach, Uninitialize, Assemble, Initialize, Attach, AfterAttach), 52 ignored callbacks, 8 samples. B: 49 rows (27 Extract, 15 unrelated; 10 Reassemble, 2 each Detach, Uninitialize, Assemble, Initialize, Attach, AfterAttach), 70 ignored callbacks, 8 samples. Both zero dropped/truncated records.

A baseline world 10105510/11, explicit neon2 entity/transaction, original item hash 18420524535754705585/seed 2212566548, preview 10105516/57. Marks "Unequipping incomplete Grad" 12.598s after row 3, "Reequipping original Grad" 23.829s after row 5. Rows 4–5 old preview detach/uninitialize, absent sample at 15.326s after row 5. Rows 6–20 new preview 10105523, template 10, Attach at 11, five groups None/military1 20, Magazine 3, Magazine Reload 2, Base 11, Scope/pimp2 10, five Reassemble at 57. At 27.454s after row 15 sample 10105523 attached=true, 11, all five parts; at 27.706s after row 20 57, exact logicalItem equality, +46 descriptor occurrences, zero removed. Rows 22–23 detach/uninitialize that preview; rows 24–38 new preview 10105524 (same five groups, 57). 32.372s after row 38 preview sample; end 49.948s after row 45. World baseline/end **exactly equal on all fields** (old 10105510/11/neon2), no world detach/uninitialize or construction observed; preview baseline/end equal except entity, 57 owner IDs and preview Receiver combined hash. Cause of two separate preview builds not isolated (no independent menu-selection/visibility events). This is not a successful world recovery. A and B adjoining end/baseline snapshots equal for both contexts.

B marks: middle-click unequip 10.446s after row 2, exiting inventory 21.086s after row 4, reopening 31.024s after row 10, re-equip 41.502s after row 10, equipped/exiting 53.229s after row 38. Rows 3–4 old preview 10105524 detach/uninitialize, inventory missing at 12.169s. Rows 5–6 old incomplete world 10105510 detach/uninitialize, world missing at 23.288s after row 6. Rows 11–16 template Extract and Initialize of new 10105526 and 10105527, both 10, Assemble IDs zero. Rows 17–18 Attach/AfterAttach preview 10105526 at 11. Rows 19–28 ten groups, one Receiver/military1 2, one None/military1 20, two each Magazine/military1 3, Magazine Reload/military1 2, Base/military1 11, Scope/pimp2 10. Rows 29–33 Reassemble world 10105527 at 39; rows 34–38 Reassemble preview 10105526 at 57. At 45.807s after row 38 preview sampled at 57. Rows 39–40 world Attach/AfterAttach at 39, sample at 55.846s after row 40; end 62.141s after row 49 both unchanged. User-observed recovery agrees with descriptors. Group events have zero entity IDs; no exact per-provider ownership join.

B recovered world full snapshot compared to E25 healthy baseline (before explicit name change) is **identical except entity ID and 39 component owner IDs**; all other sampled fields including root appearance and transaction appearance None, full logicalItem, root/part identities, masks, provider/mesh appearance, component order and other descriptors equal. Preview baseline/end relative to E25 healthy preview likewise equal except entity ID, 57 component owner IDs and preview Receiver combined hash 11732164227326917297 → 8362211410551456709. No evidence that named appearance state persisted into new world construction. This does not isolate whether Reset had a latent effect, prove a cache eviction mechanism, or establish that arbitrary scripted equipment operations can safely perform the same recovery.

**Result:** confirmed natural recovery in this specimen following E25 Change and E26 Reset when the old incomplete world entity actually uninitializes and a new one is constructed. A preview-only rebuild is insufficient. Leaving inventory while equipment slot empty is an observed difference in user procedure, with world uninitialization then observed; exact menu/equipment reconciliation implementation not established. Do not equate menu closure alone with a world rebuild. Next isolated test: ResetItemAppearance once on the now populated healthy original world, capture no other operation; optional distinct populated Neon copy only if necessary. Do not save an experimental state. See [scripted rebuilding trials](weapon-appearance-rebuilding.md).

## E28 — ResetItemAppearance on healthy populated world assembly

Date: 2026-12-20. Source `Pasted text(20261220-204811).txt` and user screenshot `image(20261220-204847).webp` showing exact CET call and start/mark/stop successful, and user reports no visible change. Isolated `local p=Game.GetPlayer(); Game.GetTransactionSystem():ResetItemAppearance(p,p:GetWeaponRight():GetItemID())`; mark "ResetItemAppearance on populated Grad" at 4.439s after row 7. End 22.784s after row 17. Intervention false baseline/end/all samples; 17 Extract (7 NPCPuppet, 6 vehicleAVBaseObject, 3 vehicleCarBaseObject, 1 gameItemObject), all nontarget; 93 ignored callbacks, four samples, zero drops/truncation. No observed target lifecycle events.

World baseline/end snapshots exactly equal and equal E27 B final healthy world: entity 10105527, host 1, 39 components, attached=true, entity/transaction appearance None, original root and five part identities, military1/pimp2 groups. Inventory baseline/end likewise equal and equal E27 B final: entity 10105526, host 10105060, 57 components, entity/transaction appearance None. No descriptor changes or changed intermediate sample. No observed reconstruction, no visible change reported. E26 incomplete named state and E28 healthy None state both unchanged by Reset in their respective observation windows. This does not establish no internal work, general behavior, reason for no observed changes, or a latent Reset effect on E27 recovery.

**Signature audit follow-up:** [REDnode TransactionSystem RTTI index](https://edgemodders.github.io/REDnode/game/t/gameTransactionSystem.html), labeled game 2.5 RTTI, lists `ResetItemAppearance(obj: ref<GameObject>, itemID: ItemID)` with no return/force and `RefreshAttachment(obj: ref<GameObject>, out slotID: TweakDBID, opt keepWorldTransform: Bool)`. E05 CET argument-count observations thus have independent declaration support; exact installed game build signature and native behavior not independently proven by third-party index. [REDnode World API test notes](https://edgemodders.github.io/REDnode/world.html) report a worn clothing archive swap case in which Reset shows refreshed appearance; different context, not evidence for assembled weapons. [Equipment-EX source](https://github.com/psiberx/cp2077-equipment-ex/blob/master/scripts/Overrides/EquipmentSystem.reds) wraps a separate equipment-area ResetItemAppearance with optional force; its feet-specific reattachment workaround is not the transaction system method or a weapon reconstruction recipe. No evidence that it is appropriate to invoke clothing-specific path for weapons.

**Next candidate:** documented transaction signature `ChangeItemAppearanceByItemID(obj: ref<GameObject>, itemID: ItemID, newItemID: ItemID)`. The known two distinct owned Grad specimens provide a controlled candidate source and target; no assumption that the function copies composite definitions rather than just a name or other state. Verify held item IDs from actual player-held weapons and item data ownership (not preview IDs), use original healthy Military as target and existing Neon copy as candidate source, no record changes, one call under observer; record root/part identities, groups, entity/transaction names, component changes and visual outcome. Do not retain native entity/part handles. Use disposable save, natural recovery or pre-experiment save reload if needed. No evidence of safety/effectiveness before test.

## E29 — ChangeItemAppearanceByItemID with same-record candidate donor

Date: 2026-12-20. Source A `Pasted text(20261220-205300).txt`, B `Pasted text (2)(20261220-205439).txt`. User reports no visual change after using proposed `ChangeItemAppearanceByItemID(p,p:GetWeaponRight():GetItemID(),ifNeonID)` with Neon Grad candidate donor and no Neon on subsequent inventory inspection. Intended donor (E20/E25) hash 3782379185949477887, same Items.Preset_Grad_Military record and observed root appearance None as target, different RNG seed and internal provider neon2. Actual donor hash/lookup console printout and native return not provided; observer records target snapshots, not transaction arguments. Do not treat donor verification as directly captured. A mark "ChangeItemAppearanceByItemID using Neon Grad" 4.585s after native row 1; end 23.606s after row 11. B mark "Opening inventory" 12.730s after row 19; end 25.114s after row 20. Both automatic intervention false baseline/end/all samples; 4 samples each, zero drops/truncation. A 11 Extract (6 vehicleCarBaseObject, 3 NPCPuppet, 2 gameItemObject), 62 ignored nonweapon callbacks. B 20 Extract (10 NPCPuppet, 7 vehicleCarBaseObject, 3 vehicleAVBaseObject), 74 ignored callbacks. All unrelated; no target lifecycle events.

All four world snapshots across both reports exactly equal (same target item 18420524535754705585/seed 2212566548, entity 10105527, host 1, 39 components, attached=true, entity/transaction appearance None, military1 internal providers and pimp2 scope, unchanged logicalItem and component descriptors). All four inventory snapshots likewise exactly equal (10105534 on host 10105060, 57, entity/transaction appearance None, military1/pimp2). Zero descriptor changes, no changed intermediate sample. Existing preview accessed after reported opening, no observed new preview construction. User visual observation agrees. This differs from E25 name-based operation which removed 28 provider occurrences. No observed effect with this candidate source/target in the sampled intervals; not proof of no internal work, or that different-record donors fail.

**Interpretation / next controlled case:** the intended source and target have same record, same effective selectors and both report root/transaction appearance None (E20/E25), despite distinct provider selections. E29 cannot distinguish a same-record/name short-circuit from lack of supported composite transfer or other behavior. If a distinct stock Neon preset Items.Preset_Grad_Neon is present in user's installed database (community [item-code list](https://steamcommunity.com/sharedfiles/filedetails/?id=2845966920) lists this identifier; verify local record and selectors before use), add a disposable specimen or use an existing item with verified distinct preset. Capture actual drawn donor ID, record, root/transaction name, internal definition and verify player ownership before testing; otherwise stop. Hold healthy original Military as target, use one same documented transaction call. No global TweakDB edits or further speculative mutation; use disposable save. This changes donor record context (and may change other item/part seeds or names); do not infer isolated record causality. If no effect, move to supported component/assembly mechanisms rather than repeatedly testing identical calls.

## E30 — Distinct Neon and Panam candidate donor trials: visual/report discrepancy

Date: 2026-12-20. Source A `Pasted text(20261220-205950).txt`, B `Pasted text (2)(20261220-210239).txt`. User reports Neon worked and subsequent Panam trial did not. Observer marks identify intended distinct preset donors, not actual native arguments; exact donor IDs, ownership/selector printouts, and whether reported Neon change was on the original world model, preview, or icon (and when relative to stop) are not yet supplied. Do not equate reported result with observed composite transfer.

A mark "ChangeItemAppearanceByItemID using distinct Neon preset" at 4.478s after row 3; end 18.245s after row 11. 11 unrelated Extract (6 NPCPuppet, 5 vehicleCarBaseObject), 56 ignored callbacks. B mark "ChangeItemAppearanceByItemID using distinct Panam preset" at 10.531s after row 7; end 42.896s after row 35. 35 unrelated Extract (16 vehicleCarBaseObject, 11 NPCPuppet, 6 vehicleAVBaseObject, 2 gameItemObject), 181 ignored callbacks. Both four samples, zero dropped marks/samples/native rows, no truncation, automatic intervention false at start/end. No observed target lifecycle events.

All four world snapshots exactly equal and equal all E29 world snapshots: original item 18420524535754705585/seed 2212566548, record Items.Preset_Grad_Military, entity 10105527, 39 components, all five parts, military1/pimp2 groups, root/transaction appearance None. Within each report inventory snapshots exactly equal: A entity 10105543, B 10105560, 57 components, military1/pimp2, root/transaction None. Compared with prior E29 preview and each other, changes between captures are entity and 57 component owner IDs plus preview Receiver combined hash only. No observed target descriptor changes within either trial. Preview replacements occurred outside the captured intervals; trigger not established.

**Open discrepancy:** user-reported Neon visual success is not corroborated by the target observations in A or B. Possible observation context/timing, actual donor/target arguments, or an unobserved visual state require discrimination; no mechanism inferred. Panam no-effect report agrees with captured target state but does not establish a general incompatibility. Next capture verified actual player-owned donor and target IDs, selectors, visual context and any following equipment/menu actions under one observer interval; keep the observer running until visible outcome and mark it, with explicit target verification. Do not classify the API as a demonstrated rebuild or discard the visual observation. No runtime changes from this documentation entry.

## E31 — Repeat distinct stock Neon donor trial including switches

Date: 2026-12-20. Source `Pasted text(20261220-211021).txt`. User reports no repeat of the earlier perceived visual change. Observer starts with actual stock Neon held: Items.Preset_Grad_Neon, hash 2014836016112815861, seed 1429676015, world 10105564/39, preview 10105565/57. Root and transaction None, internal provider neon1 (not neon2), scope pimp1. At 7.385s world original Military 10105527/39 (hash 18420524535754705585/seed 2212566548), preview 10105569/57, military1/pimp2, both None. Mark "ChangeItemAppearanceByItemID using distinct Neon preset" at 21.744s after row 35; mark "Change of appearance not observed this time, switching to slot 3" at 110.659s after row 117; mark "switching to slot 1" at 129.817s after row 159. Native argument values themselves still not recorded by observer, though actual held source and target specimens directly observed. End 142.542s, after 186 rows; 10 context samples, 687 ignored nonweapon callbacks, zero dropped marks/samples/native rows, no truncation, automatic intervention false at start/end.

Between call mark and switch mark, rows 36–117 contain no weapon lifecycle events or zero-ID custom extractions. Switch to Neon rows 126–145: old world/preview Detach, existing Neon 10105564 attaches at 39, prior preview Uninitialize, new 10105576 assembles 10, attaches 11, five custom groups, reassembles 57. 114.414s sample confirms same Neon world snapshot as start and new preview. Return rows 162–181: Neon world/preview Detach, existing original Military 10105527 attaches at 39, old preview Uninitialize, new 10105579 assembles 10, attaches 11, five custom groups, reassembles 57. 131.953s and end samples: Military world exactly equal to pre-call and E30/E29 snapshots; preview remains 57 military1/pimp2. All observed world switch events are reattachment of existing populated assemblies; preview replacements observed around switches, not transfer mark. Thus no reproduced visible transfer or observed target changes in the longer repeat, including switch-away/return. E30 first visual report remains uncorroborated, not retroactively disproven. No demonstrated composite transfer with ItemID on these specimens.

**Data for next component trial:** both naturally assembled body components w_rifle_sniper__techtronika_grad__base1_015286 use provider 6100488538727095390 and mesh 14768798123914893417, and the same full chunk mask. Body and muzzle brake differ in meshAppearance (neon1 vs military1); matching magazine/reload/default body decal use meshAppearance default in both despite differing provider name. Stock donor scope is independently pimp1 and has a different decal component/mesh than target pimp2 (w_att__scope_sniper_01_01_decal_laser3640 / 8228189106269784867 vs w_att__scope_sniper_01_01_decal_militech7617 / 760721385040848331). Do not copy separate scope or equate matching counts with matching composition. Next instrument E09 verified single attached body mesh operation using the actual donor meshAppearance neon1 and restore, validating owner/identity before each call, then distinguish data-based material refresh from geometry/decals and reconstruction. No detached or cloned component operations; no automatic intervention changes.

## E32 — Instrumented live body material appearance change and restoration

Date: 2026-12-20. Source `Pasted text(20261220-212202).txt`. User confirms visible body changed to Neon and restored successfully. Repeats E09 on original Military with E31 stock donor's observed meshAppearance neon1. Proposed guarded accessor reacquires held entity/component each invocation, asserts attached/enabled, original combined hash, component owner and mesh hash. Proposed operation changes only body meshAppearance then invokes LoadAppearance(true), later restores military1 and loads again. Native return print not supplied with report; visual confirmation plus sampled postconditions are evidence, not proof of all renderer state.

Mark "E32 applying neon1" 10.775s after row 1; changed world sample 10.959s, same row count; mark "E32 visual change confirmed" 16.919s after row 5; mark "E32 restoring military1" 22.688s after row 13; restored world sample 22.922s, same row count; end 28.980s after row 18. Six samples, 18 unrelated Extract (6 vehicleCarBaseObject, 6 vehicleAVBaseObject, 5 NPCPuppet, 1 gameItemObject), 80 ignored callbacks, zero dropped marks/samples/native rows or truncation, automatic intervention false at start/end. No observed target lifecycle callbacks.

World entity 10105527, original root item 18420524535754705585/seed 2212566548, 39 components, root/transaction None throughout. At changed sample exactly one semantic property differs from baseline: component w_rifle_sniper__techtronika_grad__base1_015286 meshAppearance from military1 to neon1 (four serialized leaf differences: label, key, high/low hash words). Provider appearanceName remains military1, appearanceResource 6100488538727095390, mesh 14768798123914893417, all other descriptor fields and all logicalItem observations unchanged. At restored sample and end full world snapshot exactly equals baseline. Inventory entity 10105579, 57 components, both body occurrences military1/military1, full baseline and end snapshots exactly equal; no changed inventory sample, no menu access reported in this isolated operation. This supports an in-place material reload of an initialized attached component with no observed assembly rebuild, not proof of whole-weapon appearance transfer, new geometry, permanent persistence or hidden internal work.

Scope identity clarification from E31: stock Neon scope record Items.w_att_scope_sniper_01 hash 10127167950300582695/seed 3134694426 and original Military scope same record hash 7183465157955939711/seed 2040845723, different observed definitions pimp1 and pimp2. Separate logical identity and seed directly observed; selection formula and causal dependence on seed not established. E01 Panam dummy scope record has HideInUI/DummyPart/HideAtVendor tags and no appearance resource alias, while E10 observed integrated scope meshes from overall resource. Actual instantiated inner ItemID/seed for Panam dummy not verified here; logical versus visual representation remains separate.

Next: isolated persistence/propagation trial with same checked body only, mark apply, inspect actual inventory puppet, then switch away/back with observer running and compare both contexts before restoring same original target. Do not equate retained material state with new entity reconstruction. No production intervention or runtime changes.

## E33 — Material refresh persistence across cached world switching and preview construction

Date: 2026-12-20. Source `Pasted text(20261220-212622).txt`, including user annotation for default inventory appearance and Neon after return to slot 1. Same guarded E32 original body-only operation (meshAppearance neon1 and LoadAppearance(true)); no intended record changes or preview writes. Mark apply 6.086s after row 3; changed world sample 6.120s. Open inventory mark 11.662s after row 7, close mark 43.475s after row 8 ("default appearance observed"); no target events or changed periodic samples in this interval. Closing/opening state itself not independently sampled as a field. Switch away mark 53.419s after row 16, switch back mark 72.912s after row 50, Neon on slot 1 observed mark 101.454s after row 74, restore mark 115.161s after row 77. End 123.055s after row 79. 11 samples, 217 ignored nonweapon callbacks, zero dropped marks/samples/native rows or truncation, automatic intervention false at start/end.

Baseline original world 10105527/39 and preview 10105579/57; changed world differs in exactly E32 meshAppearance field (four serialized leaves). Rows 24–43: old original preview/world detach, Neon world 10105564 attaches 39, original preview uninitializes, new Neon preview 10105613 assembled 10→11→57; sampled at 61.688s. Return rows 53–72: Neon preview/world detach, original world 10105527 attaches 39, Neon preview uninitializes, new Military preview 10105614 constructed 10→11→57. Row 55 Attach descriptor for original body w_rifle_sniper__techtronika_grad__base1_015286 explicitly reports appearance military1 and meshAppearance neon1. At 78.546s original world snapshot exactly equals modified pre-switch snapshot; original preview sample has 11 components, at 78.805s same preview has 57, with both body occurrences military1/military1 (overall and independent Base providers). New mature preview compared to old mature preview differs only entity ID, 57 component owner IDs and preview Receiver combined hash. No observed transfer of live world mutation to independently built preview. 115.294s restored world and end world exactly equal baseline; final preview equals mature new preview sample.

This confirms observed persistence across the same world entity's detach/reattach and no propagation to the independently assembled preview in this case. No general persistence across entity retirement/save/reload established. Next test apply then actual natural equipment-slot removal and exit while slot empty, re-enter and equip original, sample both new entities, observe whether material change survives true world reconstruction; restore only if needed. No automatic intervention or runtime changes.

## E34 — Live material override is lost on true world assembly replacement

Date: 2026-12-20. Source `Pasted text(20261220-213014).txt`. User reports modification did not survive. E32 guarded original body-only operation (meshAppearance neon1 and LoadAppearance(true)); then equipment-slot removal and exit while empty followed by re-equip of same original. Mark apply 4.567s after row 2, changed world sample 4.617s; unequip mark 13.845s after row 5; re-equip mark 41.540s after row 12; end 87.415s after row 51. Ten samples, 92 ignored nonweapon callbacks, zero dropped marks/samples/native rows or truncation, automatic intervention false at start/end. No record edits intended; no restoration mark, newly constructed sample already military1 prior to optional restore.

Original world 10105527/39 and preview 10105614/57. Changed world sample military1 provider/neon1 mesh, matching E32. Rows 6–9 Detach/Uninitialize old preview and world; directly sampled preview unavailable at 15.935s and world unavailable at 32.005s. After re-equip, two root extracts, two 10-component Assemble, Initialize world 10105620 and preview 10105619; preview Attach 11, ten custom-group extractions, world reassemble 39 rows 31–35, preview reassemble 57 rows 36–40. Preview sampled 11 at 46.262s, 57 at 46.515s, both matching body occurrences military1/military1. World Attach 39 at rows 41–42, sample 57.390s reports body military1/military1. Final world 10105620/39 exactly equals original unmodified baseline except entity ID and 39 component owner IDs; original item and all five part identities preserved. Final preview 10105619/57 differs from old baseline only by entity ID, 57 component owner IDs and preview Receiver combined hash. Root/transaction appearance None in all populated snapshots. Thus E33 persistence on reused world entity does not extend to actual world replacement; no observed carryover of the live material override to new assemblies. This supports an assembly-local state model in this test, not a general persistence guarantee or proof of internal storage implementation.

**Design implication (proposal):** separate durable cosmetic intent from live assembly identity and reconciliation status. Observe and validate populated component occurrences for each context; avoid reloading those already matching, invalidate observations on actual replacement/composition changes, do not treat attachment alone as readiness. Geometry/decals and supported composition replacement remain separate unvalidated work. Next compare two preview body occurrences distinguished by provider resource (overall 18409553461461911675 vs Base 6100488538727095390), same mesh 14768798123914893417 and component name, enabled and owned by preview. Test only naturally attached preview with verified ownership, one occurrence at a time, restore each; no assumption of which is rendered or whether both are required. No runtime changes.

## E35 — Glitcher reproduced by independently changing either preview body occurrence

Date: 2026-12-20. Source `Pasted text(20261220-213422).txt`. User reports visible glitching during both separate material changes, removed by each restoration. Preview original Military item 18420524535754705585/seed 2212566548, entity 10105619/57. Same body name w_rifle_sniper__techtronika_grad__base1_015286 and mesh 14768798123914893417, both enabled and full chunk mask, separate providers overall 18409553461461911675 and independent Base 6100488538727095390. Proposed accessor reacquires attached preview, verifies observed root hash, unique name+provider occurrence, enabled, owner, mesh. Intended mutation only meshAppearance and LoadAppearance(true), no geometry/record changes. Return values not supplied in report; user visual observations and samples are evidence.

Marks: independent provider neon1 at 7.034s, restore 17.875s, overall provider neon1 26.818s, restore 38.344s. Samples 7.299s and 27.035s each differ from baseline by exactly one semantic meshAppearance field (four serialized leaves), on independent component occurrence 39 and overall occurrence 21 respectively. Other body still military1, both provider appearanceName military1; user reports glitching in both cases. At 17.925s and 38.394s both military1, each complete preview snapshot exactly baseline; user reports glitching gone. End 44.609s same complete baseline preview. World baseline/end exactly equal, 10105620/39 military1. Eight samples, zero native events, one ignored nonweapon callback, no dropped observations, intervention false at start/end. No observed reconstruction or continuous state oscillation necessary for this reproduced phenomenon.

**Interpretation:** independent occurrence-specific material variation is visually significant in both directions. The visual conflict with two different material appearances and disappearance after each restoration is experimentally corroborated. Overlapping geometry/depth fighting is plausible, but exact rendered visibility, depth mechanism or renderer submission not independently inspected. Do not equate this controlled reproduction with proving the exact cause of the earlier E05 Glitcher experiment; a race is not needed to explain E35. Provider name or component name alone insufficient for unique occurrence identity. Do not discard one of these occurrences just because it has a duplicate name. Next change both checked occurrences to same donor material using one console invocation and observe whether stable Neon results, then restore both; no assumption of atomic engine work or general duplicate matching policy. No runtime changes.

## E36 — Coordinated body occurrence material refresh removes Glitcher

Date: 2026-12-20. Source `Pasted text(20261220-213832).txt`. User reports stable appearance (Glitcher defeated); body including folded front support seemed changed, but exact rendered geometry unclear, no observed magazine or scope change. Same E35 guarded preview occurrences, same invocation sequential calls independent provider then overall provider, meshAppearance neon1 and LoadAppearance(true), later both military1 with LoadAppearance(true). Not an atomic engine/material transaction; transient intermediate state not independently sampled. Native return print not supplied.

Mark "E36 coordinated neon1" 5.173s, changed inventory sample 5.206s; restoration mark 30.814s, restored inventory sample 30.914s; end 35.773s. Six samples, zero recorded native rows, zero ignored callbacks, zero dropped marks/samples/native rows, automatic intervention false at start/end. Inventory original Military item 18420524535754705585/seed 2212566548, entity 10105619/57 throughout. Exactly two semantic fields change (eight serialized leaves), meshAppearance of body occurrences 21 (overall provider 18409553461461911675) and 39 (Base provider 6100488538727095390), both military1→neon1. Both provider appearanceName military1 unchanged. All other component, logicalItem and root/transaction appearance observations unchanged, including magazine, muzzle brake and scope. No changed world sample; world baseline/end exactly equal (10105620/39). Restoration and final preview snapshots exactly baseline.

Combined E35/E36 controlled matrix: overall/independent military1/military1 stable, military1/neon1 and neon1/military1 glitching, neon1/neon1 stable, exact restoration each time. This supports coordinated material reconciliation of these specific overlapping occurrences without removing either or rebuilding. Exact renderer/depth mechanism and geometry submesh mapping remain unknown; cannot classify all duplicate names or meshes as equivalent. No geometry change or decal injection demonstrated. For production design, plan material operations from observed/verified donor and target descriptors, retain provider-aware occurrence identities and only coordinate explicitly compatible overlapping occurrences (preserve independently selected scopes, default mesh appearances, and integrated geometry); validate entire group before mutation, verify afterward, do not claim atomicity. Separate durable cosmetic intent from live entity readiness and application state per E34. Keep automatic intervention disabled until implementation tested. No runtime changes.

## E37 — Overwatch paired world/preview reference, actual dummy scope identity

Date: 2026-12-20. Source `Pasted text(20261220-214927).txt`. Read-only paired model.capture(context,true), not observer interval. Items.Preset_Grad_Panam combined hash 4508137447811098862/seed 3417559392, world 10105627 host 1 and preview 10105626 host 10105060, attached, 41 components each, entity/transaction None, 11 origin-zero and 30 from overall resource 18409553461461911675 definition panam. 17 mesh-bearing occurrences each; ordered component descriptors match exactly except 41 owner IDs. No observed independent Base-provider duplicate body.

Six used slots, emptySlots none, UsesVariants false/variant 0. Receiver world Items.w_rifle_sniper__techtronika_grad__rcv1 hash 15004560688617715379/seed 858951261; preview Items.Preset_Grad_Panam hash 18157892945337249262/seed 3417559392 (same exposed root record/seed, different hash). Other five inner ItemID observations equal: IconicWeaponModLegendary Items.PanamWeaponMod 1176750404040823518/2075298765, Magazine 13916864382510449326/2347875350, MagazineEmpty 1589190831177614524/2135963759, Barrel 13795158270792246458/1886682283, Scope Items.Panam_scope 474860163743540513/657265337. Instantiated dummy scope ID and seed directly observed in both contexts. Scope graph appearanceResourceName None, appearanceName None, visualTags empty, type Gen_Misc, tags itemPart/WeaponMod/SniperScope/AirDropReward/DummyPart/HideInUI/HideAtVendor. Root graph visualTags Panam_Grad, dynamic/ordinary tag Grad_Panam, resource alias Preset_Grad_Default, appearanceName None. Scope geometry uses overall provider and Scope bindings, not independently observed scope app. This strengthens E01/E10 separation of logical part and visual provider; exact selection algorithm and part-to-provider causality still unknown.

Compare E36 original Military baseline world by exact mesh-bearing name + mesh hash (candidate relation, not inferred interchangeability): Overwatch 17, Military 16, common 12. Three common meshAppearance differences: main body military1→panam, two scope housing occurrences pimp2→panam; nine common material names equal. Five Overwatch-only: AppearanceProxyMesh 10094986496341345144, Mesh2816 17396918980243768878 (child of suppressor), Panam body decal 4574579374953086221, suppressor 10960403972074090369, suppressor decal 16941283158854000379. Four Military-only: Mesh2246 11320056360742553901, Militech scope decal 760721385040848331, default body decal 2352381362644171245, muzzle brake 2464220224391066944. Retain origin and structural relationships; no automatic replacement of functional logical parts or external scope. Next guarded material-only test on actual Overwatch body (shared mesh 14768798123914893417, overall provider 18409553461461911675) using observed Military donor military1 then restore panam, leave all other visuals/logical parts untouched. Actual composition substitution remains unvalidated. No runtime changes.

## E38 — Selective material refresh on integrated Overwatch body

Date: 2026-12-20. Source `Pasted text(20261220-215359).txt`. User confirms body material changed. Guarded live attached original Overwatch 4508137447811098862/seed 3417559392; world 10105627/41, inventory 10105628/41. Main body mesh 14768798123914893417, overall provider 18409553461461911675, intended meshAppearance military1 then restore panam using LoadAppearance(true). Native return print not supplied. Mark apply 5.647s after row 12; world changed sample 5.714s, exactly one semantic meshAppearance field panam→military1 (four serialized leaves), appearanceName panam and all other descriptors and six logical parts unchanged; root/transaction None. Mark restore 12.604s after row 14; 12.771s restored world exactly baseline, final 17.695s world and inventory each exactly their respective baseline. Six samples, 21 unrelated Extract (8 vehicleCarBaseObject, 6 vehicleAVBaseObject, 5 NPCPuppet, 2 gameItemObject), 94 ignored callbacks, zero dropped marks/samples/native rows or truncation, automatic intervention false at start/end. No target lifecycle event or observed propagation to preview; no geometry substitution. User reports material change; complete snapshot supports successful selective refresh and restoration in integrated icon as well as regular modular Grad. No general geometry replacement or resource swap route established.

## Open experiments (not results)

- Clean control with SkinShaker entirely unloaded, then repeat minimal preview/selector observations if needed.
- Determine how to retrieve complete target definition component descriptors from supported resource/assembly interfaces or authored export, without decoding opaque cooked data; donor preview remains possible fallback.
- Correlate item identity, context, lifecycle events, origin/definition, component occurrences, and before/after snapshots across a small controlled case. Distinguish menu refresh, reattachment, entity replacement and composition changes.
- Evaluate simple component operations independently (success return plus observed postconditions), then supported composition replacement at the appropriate lifecycle stage. No whole-player slot clears, private addresses or late detached-component initialization.
- Verify Generality against an independently selected regular Liberty vs Plan B (Dex), and other families only as needed. Dex was not tested in this final data-based extraction/provenance series.
- E20 observes same-save reload and process-restart reproducibility for two Grad specimens; mechanism, mod-free/uninstall behavior, selector-cache invalidation keys and concurrent global record effects remain unverified. Do not ship temporary global TweakDB mutation as a production policy based on these experiments.

External reference links: [CET documentation](https://wiki.redmodding.org/cyber-engine-tweaks), [NativeDB](https://nativedb.red4ext.com/), [Codeware lifecycle and interfaces](https://github.com/psiberx/cp2077-codeware/wiki), [Codeware player-puppet access](https://github.com/psiberx/cp2077-codeware/blob/main/scripts/Player/PlayerSystem.reds), [TweakXL/weapon appearance authoring](https://wiki.redmodding.org/cyberpunk-2077-modding/modding-guides/items-equipment/adding-new-items/weapons/standalone-weapon-appearance). Public API documentation is background, not independent confirmation of the user-run observations above.
