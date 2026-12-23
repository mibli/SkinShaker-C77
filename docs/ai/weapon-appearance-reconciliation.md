# Observation-based reconciliation planner (first pass)

This is the passive successor candidate for the existing mesh-key reconciliation
route, not a replacement for the active SkinShaker worker yet. Engine intervention
remains disabled by default. See [model](weapon-appearance-model.md),
[evidence](weapon-appearance-evidence.md) and
[documentation audit](weapon-appearance-documentation-audit.md) for definitions,
experiments and unresolved discrepancies. This module is independent of CET
native APIs and does not request, refresh, load or mutate an engine object.

## Input and output contract

`GetMod("IronFixer").reconciliation.plan(targetSnapshot, donorSnapshot[, options])`
consumes the value-only output of `model.capture("world"|"inventory", true)`.
Target is the assembly to investigate; donor is the source observation.
Capture each only after the actual desired weapon has settled in that context.
An inventory selection is not the world weapon. Snapshot indices are local
occurrence addresses, not persistent IDs, attachment order, or component keys.

The report keeps the two assembly identities (host, entity, item, record and
seed), installed logical part observations (slot, record, seed and item), and
rendered mesh occurrence comparisons distinct. No logical slot-to-mesh or
provider-to-record relation is inferred from a name, suffix, hash or binding.
The full input snapshots remain the source of effective TweakDB record graphs
and authored resource relationships; this pass does not resolve them to live
components. Provider means **reported appearance resource**, not immutable
lineage. Provider appearance and mesh appearance are different fields.

Structural comparison uses the exact observed component name/class keys, mesh
hash, skinning binding, parent binding, chunk mask and alwaysVisible observation
state. Unavailable binding/visibility observations remain explicitly unavailable,
not an inferred value. Match unique same-resource occurrences first; then
unique equal-structure cross-resource candidates. Do not select among ambiguous
multiplicities by order. CRUID is reported, not used as cross-assembly identity.
No hash is converted to a Lua floating-point number.

| Result | Meaning |
| --- | --- |
| unchanged | Same observed structure, known same resource, same mesh appearance; not proof of identical visual state. |
| material | Different observed mesh appearance with matching tested structural descriptors and known same resource. |
| unresolved | Missing evidence, untested descriptor, cross-resource candidate, or ambiguous multiplicity. |
| composition | Unmatched observed mesh occurrence on either side. Not an instruction to add, delete or replace anything. |

Counts are pair/group counts except composition, which counts unmatched
occurrences. Nonmesh and unavailable-mesh components are separately reported;
a missing observation is not proof of invisibility. An incomplete snapshot
cannot produce a material proposal. The full report preserves matched and
unmatched occurrence descriptors; `summary(report)` provides a short
clipboard view including differing pairs, ambiguity and overlap candidates.

## Explicit material proposals

By default **zero material requests** are produced, including when a scope looks
different. Supply `{pairs={{target=21, donor=21}}}` using indices from the current
captured report, never a hard-coded index from another session. Selection requires
complete observed component descriptors, an attached entity with known identity,
same context and weapon template, exact structural equality, known source
resource and appearance, an enabled component owned by the captured entity,
and named skinning/parent binding on an entSkinnedMeshComponent. Cross-resource
pairs require the same explicit selection and are not auto-authorized. A change
requires all target occurrences sharing component name/class/mesh to be
explicitly selected with the same desired mesh appearance. This is a conservative
overlap screen, not proof of geometric overlap or the absence of other overlaps.
Any failed check blocks the whole proposal.

`materialRequests` are data only. They are **not executable commands**. No
freshness/revalidation, mesh appearance catalogue, ownership lock, actual visual
success, rollback, persistence or refresh route is promised by this API. A future
executor must separately establish these. In particular a refreshed or rebuilt
entity invalidates the assumption that an old occurrence index still addresses
the same object. The planner intentionally does not modify the old worker or
install a new worker. It does not change item identity, tags, icons, geometry,
decals, slots or cache state. Both native and Lua intervention switches stay off.

## Regression evidence

The test fixture is a value-only projection of E31 (standard Grad world and
preview), E36 (coordinated preview materials before and after), E37 (Overwatch
world and preview). It retains occurrence order and exact observed identifying
fields, not native objects or all record graphs.

- E31 world: 11 unchanged pairs, four differing materials (body, muzzle and
  two independent scope mesh occurrences), two unmatched occurrences.
- E31 preview: 19 unchanged pairs, six differing materials, two unmatched
  occurrences, nine potential overlap groups. Picking one body occurrence is
  blocked; selecting both with a common appearance is permitted.
- E36: both observed body occurrences changed to neon1; a two-occurrence
  proposal is allowed, but conflicting desired looks are blocked.
- E37 Overwatch vs standard Grad world: 12 cross-resource candidates and nine
  unmatched occurrences; six vs five logical parts. An explicitly selected
  body-only pair can propose military1, consistent with the separate E38
  experiment; independent scope pairs and composition changes are not selected.
  Inventory topology is compared separately. No inferred silencer or scope
  replacement.

These are captured fixture comparisons, not evidence that a new runtime
executor works. Dex has not yet been classified by this planner. Collect its
actual world and inventory topology before deciding whether any material,
composition, decal or refresh operation is appropriate.

## Manual CET checks

Initialize once after installing the new module:
```lua
ifModel=GetMod("IronFixer").model; ifPlan=GetMod("IronFixer").reconciliation; print(GetMod("SkinShaker").engine_intervention_enable(false))
```

With a donor Grad drawn outside inventory:
```lua
ifDonorWorld=ifModel.capture("world",true); print(ifModel.summary(ifDonorWorld))
```
Open inventory and confirm donor held by puppet:
```lua
ifDonorInv=ifModel.capture("inventory",true); print(ifModel.summary(ifDonorInv))
```
Equip target Grad, exit inventory, wait for the actual drawn weapon:
```lua
ifTargetWorld=ifModel.capture("world",true)
```
Open inventory and confirm target held by puppet:
```lua
ifTargetInv=ifModel.capture("inventory",true)
```
Report both independently:
```lua
ifWorldPlan=ifPlan.plan(ifTargetWorld,ifDonorWorld); ifInvPlan=ifPlan.plan(ifTargetInv,ifDonorInv); print(RedFunc.SetClipboardText(ifPlan.summary(ifWorldPlan).."\n\n"..ifPlan.summary(ifInvPlan)))
```
For the full value report:
```lua
print(RedFunc.SetClipboardText(ifModel.format(ifInvPlan)))
```
No appearance is expected to change from these commands.
