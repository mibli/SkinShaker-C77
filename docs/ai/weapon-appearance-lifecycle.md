# Observed natural weapon lifecycle

Scope: original and copied Grad in the installed SkinShaker/IronFixer setup; 2026-12-20. Automatic intervention disabled in E21–E24 and E25–E27 follow-ups, not a mod-free control. This is a descriptive reference, **not a scripted rebuilding recipe**. See the separate [scripted rebuilding trials](weapon-appearance-rebuilding.md) for E25 intervention observations. See [model](weapon-appearance-model.md), [evidence E20–E24](weapon-appearance-evidence.md), [documentation audit](weapon-appearance-documentation-audit.md), and [observer](weapon-appearance-observation.md).

## Separate identities and layers

- Owned item: record and observed ItemID fields, installed logical parts. A combined hash alone is not full equality.
- Runtime world weapon: entity ID, host 1 in these trials, logical data and actual component occurrences.
- Runtime inventory weapon: distinct entity ID and inventory puppet host; may be accessible even after menu closure; Receiver record/seed and combined hash may differ from owned part, and its combined hash changed across preview recreations despite identical exposed record/seed.
- Template and appearance provider: resource metadata, extraction groups, selected definition and component descriptors; not logical slot identity or immutable live component identity.

## Observed transitions

| Natural action | World | Inventory | Evidence |
| --- | --- | --- | --- |
| Switch drawn equipped item and return | Detach/attach already populated entities; respective IDs reused | Previous secondary detached/uninitialized; new 57-component entity on puppet confirmed on return | E21–22 |
| Open/close inventory without changing equipment | Same observed entity and snapshot | Previously prepared preview same ID, remains accessible after closing | E22 |
| Holster/draw same equipped item | Detach, later attach same world ID, identical baseline/end snapshot | Old preview uninitialized; new preview 10 → 11 → 57 | E23 A |
| Unequip from equipment slot, re-equip same item | Old world uninitialized, new world assembled/reassembled at 39 before attach | Old preview uninitialized, new preview initially attaches at 11, reassembles to 57 | E23 B |
| Replace, remove or install scope via equipped item UI | Both old entities Uninitialize; new world 29/39/46 depending on scope | New preview 47/57/64; constant 18 extra occurrences | E24 |
| Unequip/re-equip incomplete world, no intermediate menu exit reported | Incomplete world unchanged | Two preview reconstructions | E27 A |
| Unequip incomplete world, exit with slot empty, reopen/re-equip/exit | Old world uninitialized, new world 39, healthy baseline descriptors restored | Old preview uninitialized, new preview 57 | E27 B |
| Reload save/restart | New IDs, selected component data reproducible for both specimens | Not measured in those passes | E20 |

Uninitialize is a recorded stage, not proof of freed memory. Absence of callback observations is not proof of no underlying engine work or a particular cache lifetime.

## Construction observed in E23

```text
World                                 Inventory
Extract (10 template)                 Extract (10 template)
Assemble (ID zero, 10)                Assemble (ID zero, 10)
Initialize (ID known, 10)             Initialize (ID known, 10)
                                      Attach / AfterAttach (11)
Nearby extracted groups               Nearby extracted groups
 Receiver 2                            None 20
 Magazine 3                            Magazine 3
 Magazine Reload 2                     Magazine Reload 2
 Base 11                               Base 11
 Scope 10                              Scope 10
Reassemble (39; includes placeholder) Reassemble (57)
Attach / AfterAttach (39)
```

This diagram summarizes context-specific observed sequences and candidate group correspondences based on exact name multisets including duplicates, not actual per-thread execution order. In E23 B the two builds interleave, Assemble entity IDs and ten group entity IDs are zero; same-role duplicate extraction descriptors cannot be uniquely assigned. World placeholder first observed in reassembly in that trial; its addition point unknown. Five Reassemble callbacks for each entity have equal observed descriptor multisets, not proof of five separate full builds. E23 A additionally directly samples the preview shell at 11, attached=false, with all five logical parts present, then 57, attached=true, unchanged complete logicalItem observation, 46 additions/zero removals. Early sample after native row 41 is not an atomic event snapshot. The descriptor multiset doesn't prove identical component instances or render visibility.

## E24 contextual ordering correction and optional provider

E23 B describes one order, not a lifecycle invariant. In E24, world Attach/AfterAttach occurs at 11 before Reassemble in all four scope changes; on one reinsertion, preview Reassemble at 64 precedes Attach/AfterAttach. An observed attached world entity at 11 later reports 29, all four logical installed parts already present, 18 descriptor additions and no removals. Attachment stage alone is not a readiness condition. Resolve entity roles by host/EntityID observations; never by callback order alone.

For this Grad, mature world = 29 nonscope + N scope occurrences; preview = 47 nonscope + N. N is 0 for empty, 10 for default scope, 17 for alternative scope. All four UI changes construct new entities despite only scope-origin descriptors changing; Base group and other nonscope descriptors retained. Reassemble callbacks number four without scope or five with scope, same descriptor multiset within each set; no established one-per-provider callback mapping. Scope definition neon1 has meshAppearance neon_1 on two meshes; a provider can include multiple non-mesh components and duplicate names. No independent adapter group observed; user clarified the hypothesis concerns a potential internal assembly helper/refresh condition, not physical geometry (E25). Not tested by visible component absence. Scope default cannot be directly removed per user; alternative replacement/removal may be mod-dependent. See E24 for exact groups and identity changes.

## E27 recovery boundary

The E25 explicit appearance operation damaged only the sampled world assembly. After E26 Reset (no observed effect), same-menu unequip/re-equip did not retire that world entity although it constructed two complete previews. Exiting inventory while slot was empty, then reopening and re-equipping, did retire the old world; recovered new world has full snapshot equality with E25 healthy baseline except entity/owner IDs. The specific causality of menu/equipment reconciliation and any latent Reset effects remain unisolated. No scripted reconstruction route is established.

## Open lifecycle/rebuilding questions

- E24 observes replacement of both entities on ordinary scope changes in this installed setup; other operations or families may differ. In-place scripted composition replacement is still untested.
- Public refresh/rebuild operations: stage, prerequisites, completion and observed postconditions; distinguish attach, component mesh refresh, full composition and item-side selection invalidation.
- Selector persistence, cache scope/eviction and exact seed/flag roles; no rolling formula established.
- Arbitrary definition assembly through supported APIs, including decals/geometry/bindings and integrated attachments; no guaranteed rebuilding algorithm or scripted equipment changes authorized by this document.

Run separate controlled trials with observer and no automatic intervention. Do not equate forced entity appearance with ordinary natural construction simply because both may leave an 11-component shell.
