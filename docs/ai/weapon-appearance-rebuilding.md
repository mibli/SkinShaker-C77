# Scripted appearance/rebuilding trials

Scope: cosmetic-only SkinShaker/IronFixer, script-only investigation. This is a working log of observed operations and prerequisites, separate from [natural lifecycle](weapon-appearance-lifecycle.md). It is **not a validated scripted rebuilding route**. See [evidence](weapon-appearance-evidence.md) for detailed traces and [documentation audit](weapon-appearance-documentation-audit.md) for public interface limits. Automatic intervention remains off during trials; not a mod-free control. Use disposable save, avoid saving experimental state, and isolate operations. No native plugins or undocumented addresses.

| Operation | Baseline / observed effect | Recovery/status | Evidence |
| --- | --- | --- | --- |
| ChangeItemAppearanceByName on player-owned original world, neon2 | Existing world entity 39 → 11, empty Extract, 28 provider components removed, root entity/transaction name neon2, unchanged logicalItem and attached state | Switching away/back retains incomplete world; separately reconstructed preview remains normal (57, military1/pimp2, None root name). Not a viable whole-weapon finish change for this specimen. | E25 |
| ResetItemAppearance | E26 incomplete world 11/neon2 and E28 healthy world 39/None; no target callbacks, exact baseline/end world and preview snapshots in either case | Did not restore providers or clear reported name; no repeated reset | E05/E26/E28 |
| Natural equipment-slot unequip and re-equip | Both entities newly constructed for same owned item in untouched baseline | E27 B recovers healthy world after exiting with slot empty then re-equipping; E27 A preview-only rebuild ineffective | E23/E27 |
| In-place mesh appearance change + LoadAppearance(true) | E09 visual success; E32 one semantic meshAppearance change military1→neon1 on existing attached body, unchanged 39-component world and provider metadata; no target callbacks | Exact baseline restoration; E33 retains material override through cached world detach/reattach, not propagated to new preview. E34 actual world replacement loses override. | E09/E32/E33 |

## E27 natural recovery confirmed

A: unequip/re-equip without intermediate menu closure reported, two new previews and old world remains 11/neon2, exact world snapshot equality. B: middle-click unequip, exit with slot empty, reopen and re-equip, exit; old world receives Detach and Uninitialize, new world reassembles at 39 before Attach. New world full snapshot equals healthy E25 baseline except entity ID and all 39 component owner IDs; original item and all five part identities and root/transaction appearance None restored. Preview 57. User confirms visual recovery. This is a recovery observation on the exact sequence after Reset; latent Reset contribution not isolated, and no scripted trigger demonstrated. E28 separately tested Reset on the recovered healthy populated entity; no target events or changes across both contexts. The third-party game 2.5 RTTI declaration matches our owner/itemID call (no force or return); native semantics still unknown.

## E28 next candidate

`ChangeItemAppearanceByItemID(owner,itemID,newItemID)` is listed in the [REDnode TransactionSystem RTTI index](https://edgemodders.github.io/REDnode/game/t/gameTransactionSystem.html). A controlled test can compare the known owned Neon copy as candidate source against original healthy Military target; same record but different observed IDs. Validate ownership and exact held item values, isolate one call, do not infer transfer semantics from name, use disposable save.

## E29 same-record donor trial

Intended candidate donor was existing Neon Grad sharing Items.Preset_Grad_Military, distinct observed hash and internal neon2 but root/transaction None. User reports same appearance in hand and menu. Observer shows original world 10105527 at 39 and preview 10105534 at 57, all snapshots exactly equal across direct call and menu opening, no target event. Donor argument verification print not supplied. Neither explicit name nor ItemID transfer has demonstrated a viable composite cosmetic route in these trials (the former strips providers; the latter no observed effect). Next compare a verified distinct stock Neon preset donor, if present, with same healthy target using disposable save and separate capture; no assumption about transfer mechanism.

## E30 distinct candidate donors: open discrepancy

User reports Neon success and Panam no effect. Both captures show no target callbacks and exactly unchanged target snapshots within each trial (39 world, 57 preview, None root/transaction, military1/pimp2). World entity 10105527 and full snapshot match E29; preview IDs differ between captures, not within. Actual donor arguments and visual context/timing not independently captured. Do not declare a successful transfer or Panam-specific incompatibility; repeat once with verified donor/target, mark visible outcome and any subsequent menu/equipment actions before observer stop. See E30 evidence.

## E31 repeat distinct stock Neon donor with switch/return

Actual Neon and Military specimens directly captured, both root/transaction None; stock Neon internal neon1, scope pimp1. No target lifecycle callbacks between marked request and subsequent switch mark (~89 s), user reports no visible change. Both world assemblies reused with exact unchanged snapshots; previews constructed around switching as in E23. E30 initial visual success remains uncorroborated, not reproduced. ItemID transfer is not a validated rebuild route for these cases. Move to instrumented E09 attached single-mesh appearance load with donor-derived neon1, then restore, keeping scope untouched and distinguishing material changes from composition.

## E32 in-place material refresh demonstrated

Single checked attached main-body component on original Military world 10105527/39. Change meshAppearance military1→neon1 and LoadAppearance(true); user confirms visual change. Observer shows only that semantic property changed; provider appearanceName military1, resource/mesh hashes, other components and logical item unchanged. Restore military1 and load, exact full baseline world snapshot and visible restoration. Preview baseline/end exact, no changed inventory sample. No target lifecycle events, no dropped observations. Next examine persistence on same entity across menu access and switch/return, with actual preview IDs and descriptor comparison, before restoring. This is a material reload route for the tested component, not a component/geometry reconstruction recipe.

## E33 cached world persistence, separate preview

After E32-style change, user observes default inventory appearance and Neon world after slot switch/return. Original world 10105527/39 exact modified snapshot before and after switch, Attach descriptor military1/neon1. New inventory preview 10105614 goes 11→57 with both body components military1/military1; no observed propagation. World restored exactly, preview unchanged from mature sample. This establishes persistence on reused world entity, not actual entity replacement. Next test natural equipment-slot removal with exit while empty then re-equip same logical item (E27 B route), inspect before restoring, without record mutation.

## E34 actual replacement resets live override

Apply E32-style change, unequip/exit empty/re-equip original. Old world and preview Detach/Uninitialize and unavailable samples; new world 10105620/39 and preview 10105619/57 both naturally military1. New world exact unmodified baseline except entity and 39 owner IDs; logical item/parts stable. E33 retained override on same cached entity, E34 did not carry to new assembly. Proposed design: durable desired appearance separate from per-assembly reconciliation; verify component occurrence and actual populated state, not just Attach or item ID. Next isolate duplicate preview occurrences using provider resource and attached owner validation. No geometry/rebuild mutation recipe demonstrated.

## E35 independent preview occurrences reproduce Glitcher

Same attached preview 10105619/57 with overall and Base body occurrences, same name/mesh and distinct provider resources. Independently changing either meshAppearance to neon1 while other military1 produces user-confirmed glitching; each restoration produces exact original snapshot and glitch disappears. Only one semantic field changed per trial, no target callbacks (zero native events), no observed world changes. Supports visual conflict between occurrences without reconstruction or repeated mutation; exact renderer mechanism not verified. E36 coordinates same-material updates on both occurrences, stable visual Neon and exact restoration; no target events. Do not deduplicate by names or drop occurrences.

## E36 coordinated preview material route confirmed

Both checked body occurrences of preview 10105619/57 (same name and mesh, distinct overall/Base providers) receive neon1 in sequential calls then military1 restoration. User reports Glitcher absent; exactly two semantic meshAppearance changes with all other captured fields unchanged, exact restoration, world baseline/end unchanged, zero native events. E35/E36 matrix supports coordinating material intent across these known occurrences, not dropping one or assuming a general rule for duplicate names. Submesh/renderer cause and atomicity unverified; geometry/decal replacement not demonstrated. Proposed next refactor read-only donor/target planning and material reconciliation, retaining identity, ownership/readiness and independent visual parts; automatic intervention stays off until tested.

## E37 iconic reference boundary

Actual Overwatch both world/preview 41 components, 30 origin-bearing occurrences overall panam, same descriptors except owner IDs. Dummy logical scope has actual ID and seed but no independent appearance alias/visual tags; scope visual origin overall weapon. Preview Receiver record/seed differs vs world; remaining five logical parts identical. Compare Military world mesh occurrences: 12 exact name+mesh candidates, 5 Overwatch-only and 4 Military-only, three common material name changes. Diagnostic only; material planner should preserve independent scope identity and integrated geometry; next guarded material-only body test on Overwatch and restore. Composition and geometry transfer still unvalidated.

## E38 integrated iconic material route confirmed

Original Overwatch world 10105627/41, body provider panam, change only meshAppearance panam→military1 and load on live attached mesh. User confirms visual change, exact single-property change, restoration exact baseline and no target lifecycle callbacks. Preview baseline/end identical. No geometry, decal or logical part changes. Material route applies to tested integrated and modular bodies; actual composition substitution remains a separate problem.

## Contrasting the paths

Natural original world construction normally produces 11 shell occurrences and 28 provider occurrences through extraction/reassembly. E25 direct named appearance request yields a zero-template extraction with no custom groups, then strips all 28 provider occurrences on existing world entity. The five installed logical part entries remain unchanged. The callback has zero entity ID; causal implementation details and reason for missing groups not established. An explicit name can be reported while all provider components are absent. A newly constructed preview remains visually distinct and is not an authoritative world readiness indicator.

E26 exact before/after observations: Reset did not clear entity or transaction appearance neon2, repopulate missing components or change preview. No target events in the sampled window. Do not assume a hidden clear or retry it in a loop. E27 A/B confirms natural recovery only in the tested sequence with actual world retirement. Pre-experiment save reload remains safer fallback if instability is suspected. No crash through completed report; no safety guarantee for further operations.

Do not infer that manually attaching parts, changing global record selectors, setting name or applying mesh refresh alone reconstructs a complete definition. A natural reconstruction path observed with default state does not establish a safe scripted trigger or selector invalidation. An adapter-like internal helper or readiness condition, cache/availability scheduling and early builder ownership remain hypotheses, not facts. Evaluate supported exposed operations individually, validate logical identity and all provider descriptors, and test recovery before choosing any production API.
