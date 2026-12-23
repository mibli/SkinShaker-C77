# Selected visual representations

The model is read-only, scoped to one item/assembly or one resource request
at a time. It does not own donor entities, load or mutate an assembly,
select a cosmetic finish, or persist a representation.

## Lookup APIs

- `model.itemDefinition(recordID)`: shallow authored item selectors and
  classification fields. No traversal of candidate parts or blueprints.
- `model.equippedItem(slotIndex)`: one EquipmentSystem weapon slot,
  with the original native ItemID as a separate second return on success.
  No dependence on the drawn weapon. Distinct instances of the same
  preset remain distinct.
- `model.itemData(owner, itemID)`: explicit transaction data lookup.
- `model.installedPart(itemData, slotID)`: tests a single slot with
  HasPartInSlot and reads it through GetItemPart only if present.
  A usable result returns a detached report and the original native
  ItemID as a separate second result. The direct accessor does not
  provide an occurrence index or enumerate duplicates. Do not
  reconstruct an ItemID from its displayed hash.
- `model.catalogue.requestFactory(kind, loader)` and
  `pollFactoryAlias(request, alias, hashPath)`: request a single factory
  and resolve matching rows only.
- `model.catalogue.request(path, loader)` and
  `pollDefinition(request, name)`: inspect the selected appearance's
  reported resolved/loose dependencies. These dependencies are not
  automatically classified as meshes or rigs.
- `model.catalogue.pollRigPose(request, boneName)`: read the matching
  named bone's runtime referencePoseMS translation, rotation and scale
  from an already requested rig. Caller must resolve the resource path.
  Reference pose is not the animated pose; do not compose the hierarchy
  again or assume the scale has already been applied to a render component.

Catalogue polling reports resource readiness in the outer status, and
the lookup outcome in the ready result's value.status. Matching entries
are retained when a name or alias is ambiguous. Missing native fields
remain unavailable, not zero or identity transforms.

## Representation contract

`model.represent(components, selections)` takes one native
GetComponents array and caller-resolved part membership:

```lua
local result = model.represent(components, {
  {role="body", members={1,2}, componentRoles={[2]="decal"}},
  {role="scope", slot=scopeSlotID, members={4,7}},
})
```

Indices above are illustrative, local to the supplied assembly, and
must not be treated as portable identifiers. Providers will determine
membership using available evidence. The representation retains separate
occurrences even when names and resources coincide; a decal belongs to
its part, not a global decal group. A repeated explicit selection of the
same occurrence is reported rather than silently copied twice.

The selected component descriptor reports its mesh reference, appearance,
bindings, flags, local position/orientation, and visual scale where
available. Reported visibility track names are not evaluated visibility.
An origin resource is evidence, not proof of semantic ownership. The
result contains no native handles or copied resource contents. The same
representation shape can describe a preview or a puppet donor.

## Compatibility and next integration

The existing full record, factory and appearance diagnostic readers,
entity snapshots, comparison, and observer remain available. The shared
component descriptor keeps the broad observer lightweight; expanded
transform and visibility reads happen only on selected occurrences.

Use these lookup methods in response to a selection, equipment or
assembly event. Do not repeatedly enumerate inventory or assembled
components to discover whether a preview needs updating. Pending
asynchronous work may still require bounded readiness checks when no
callback exists. The model itself schedules no work.

Next, connect a proven donor path to membership selection. Keep native
requests and lifecycle ownership in the consumer; do not add a
persistent catalogue of assembled parts, a second copy of the resource
depot, or speculative donor implementations.
