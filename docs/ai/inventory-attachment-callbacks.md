# Inventory attachment events

## Relative sources of truth

There is no single authoritative preview object. Identity, desired state,
composition, current representation and timing are separate observations.

| Question | Authority |
| --- | --- |
| What attachment is installed? | Exact owned item instance and its direct logical slot accessor. |
| Which cosmetic finish is desired? | Saved preference of that exact item or installed attachment instance. |
| Which components and materials define a look? | Native appearance resources or a resolved native donor for that look. |
| What is currently represented? | Current target entity and its actual component occurrences. |
| What attachment transform applies? | Relevant rig and binding, not a guessed component position. |
| When can a reconstruction be reconciled? | Exact native lifecycle event, revalidated against the currently mounted entity. |

The lifecycle callback tells us **when** to act, not **what** is correct.
A transaction return value, a matching record, a matching ItemID, an attached
entity, and a complete visual representation are distinct facts. Resolve
only the data needed for this operation. Retain native identities; do not
copy resources unnecessarily, scan inventory, assume fixed component
counts, or remove components solely because names repeat. Reconcile
differences through existing authorized cosmetic paths; already-correct
data requires no additional reconstruction. Unknown is not empty.

## State and execution

Only inventory-time player-owned ItemModificationSystem.InstallItemPart,
RemoveItemPart and SwapItemPart operations can initiate a refresh. Explicit
other slots, non-player owners, disabled intervention and non-inventory
contexts are ignored. The public RTTI signatures are documented at
https://scripting.replay.re/client/classes/ItemModificationSystem/.

At the outer operation boundary, resolve Scope and PowerModule directly
from the owned record, compare exact installed instance identities before
and after, and coalesce nested swaps. Both slots must be known before a
refresh is authorized. A later same-item change supersedes the desired
state; if the same preview is already retiring, retain its detach lease.

The exact preview lifecycle service (IFInventoryPreviewLifecycle) arms
only for the pending preview ItemID and inventory puppet EntityID. It
observes Entity/Reassemble for an attached weapon matching the current
puppet right-slot entity and native preview identity; it also observes
Entity/Uninitialize for the specifically retired old entity. It does not
mutate objects or retain live entity/component handles. Callback endpoint
arguments contain value IDs only. Session end, cancellation and a single
native deadline disarm the service. DelaySystem deadlines may be suspended
by menu state; leaving item mode also clears pending work.

The inventory modification and native lifecycle callbacks queue one-shot
dispatch via the existing CET update callback. Dispatch occurs outside
the engine callback stack; repeated signals in one frame coalesce. No
reads or transactions on subsequent updates unless another event schedules
a dispatch. This is a frame boundary, not a timed retry loop.

1. Re-resolve the exact owned item, puppet, and visible preview.
2. Compare both supported slots in the mounted transaction copy and the
   entity item data against the owned item: presence, exact combined hash,
   record and RNG seed where observable. A matching mounted Reassemble
   signal authorizes reconciliation of body and saved scope cosmetics.
   A pre-operation attached, non-spawning puppet that remains mounted,
   non-spawning and now matches both observations can reconcile without a
   fresh event. This is a bounded readiness heuristic, not visual proof;
   newly encountered entities still require a matching native signal.
3. If both logical slots are known and the exact attached native copy is
   demonstrably stale, arm its retirement before requesting detachment.
   A current stored copy with stale entity data can be detached and reused.
   If a replaced scope had a saved preference and the same old entity
   remains mounted, conservatively reconstruct it even with current
   logical data: its housing may still carry the previous override.
   Reuse matching stored data rather than guessing a native finish.
   All other already-current, ready copies need no detach.
4. After the old entity's Uninitialize signal, continue on a separate
   dispatch. One next-frame check can also confirm the exact old entity
   is no longer resolvable; otherwise wait for the lifecycle signal. Verify the same puppet, empty/unbusy slot, native IDs and
   current owned attachment instances. If the stored copy is now current,
   reuse it. Otherwise remove the single stale temporary copy, give a new
   preview item from owned item data, verify its ID and parts, and attach.
   Never overwrite a new occupant or queued spawn.
5. After a requested reconstruction, wait for the matching mounted native
   Reassemble callback, then reconcile once, disarm and discard the job.
   A successful attach request alone is not a completion signal.
   Resolve saved cosmetics for the exact owned instances even when the
   assembly needs no rebuild. Scope refresh also rejects a stale same-model
   preview and does not apply to a pending attachment job. PowerModule
   participates in composition now; muzzle cosmetic preferences are not
   implemented yet.

Only the preview puppet is mutated. The player supplies read-only item data.
Physical attachment composition remains owned by the engine: no manual
mesh injection, attachment donor, world re-equip or automatic component
deduplication. The existing body-finish resolver can still resolve a saved
look on demand if it is missing; the attachment adapter does not request
a donor for attachment construction. Existing geometry, decal and scope
finish paths remain intact, including their separate asynchronous work.
No new periodic scanner is introduced.

Only Scope and PowerModule are compared, and both are reconciled in one
job. Scope and muzzle preview copies in the controlled Liberty test
preserved the exact part hashes and seeds; matching records alone missed
same-model swaps. Exact instance matching is intentionally conservative.
Other part types (e.g. Receiver) have been observed with differing copied
hashes, so do not generalize this rule beyond these supported slots;
other weapon families still need validation. A different seed does not
by itself prove an appearance difference.

## Evidence and remaining validation

The stale-copy manual replacement was successful. The earlier synchronous
detach/remove/give/attach sequence accepted the request and produced
matching owned, stored, mounted and entity data, but sometimes displayed
stale geometry. A manual separated detach/attach made the scope visible.
Native lifecycle records show multiple Reassemble events for the same
entity, including events with Attached=true and Mounted=true. Unmounted
entities also reassemble and must not be used for inventory reconciliation.
Native scope composition included its own animated component, meshes and
decals. Observed counts (37, 50, 51, 72, etc.) are not invariants;
prior experiments and distinct native preview/world assemblies may affect
counts. Same-model scope tag differences in the experiments were not
controlled for exact instance identity.

The native lifecycle service and separated scope removal were validated in
game: `copy-replaced`, `reconciled`, pending=false. Same-model switching
previously timed out at inspect because the record comparison accepted an
older instance and no new native event arrived.

**Both mods removed, Liberty Pimp controlled observation:** original
weapon hash 6174738272515953908, preview entity 10108451. Across three
same-model scope switches, removal, install and silencer install the
owned data changed but stored, mounted and entity attachment data remained
empty. The displayed puppet did not refresh. Switching to another weapon
and back produced entity 10108463; both attachments appeared in all
three preview data sources with the exact owned hash and seed:

| Slot | Record | Owned and reconstructed copy hash | RNG seed |
| --- | --- | --- | --- |
| Scope | Items.w_att_scope_short_02 | 1945954963032398719 | 100023757 |
| PowerModule | Items.w_silencer_01 | 10943952013848639735 | 2249282598 |

This reproduces stale native preview behavior independently of these two
mods, not necessarily independently of every installed mod. No inference
about equal/different visual tags is made from instance hashes/seed alone.

Phase 8 in-game validation (Liberty Pimp): three distinct same-record
scope instance switches (A–C), silencer install and removal (E1/E3) all
reported copy-replaced, native-reassembly, complete, reconciled, pending=false.
The tester reported correct visible behavior and that the SKIN button
remnant after right-click unequip disappeared. D repeated C's diagnostic,
so a separate skinned-to-skinned transition is not independently captured.
A second silencer was unavailable. Still to verify: muzzle-to-muzzle switch,
existing-current path, other weapon families, native reassembly before
arming and rapid consecutive inventory changes. Timeouts/cancellation
are explicit, not treated as success. If an engine refusal or missed event
leaves the preview detached, reopen item mode; do not retry mutations blindly.

## Smoke test

With intervention enabled, install, replace and remove both scope and muzzle
attachments using the inventory. Inspect:

```lua
local m=GetMod("SkinShaker");print(GetMod("IronFixer").model.format(m.attachment_change_status()))
```

Look for the exact changed logical slot, previous/new instance IDs and
`status="reconciled", pending=false, stage="complete"` (existing
cosmetic reconciliation dispatched, not a proof of rendering). A native
current copy needs no copy replacement; `readiness="existing-current"` or
`"native-reassembly"` distinguishes the paths. A fallback can report
`copyRefresh="copy-replaced"` or `"copy-reused"`. Inspect transient
`awaiting-retirement` and `awaiting-reassembly` if it stalls.
`copy-refresh-failed` includes the refused step in `copyRefresh`;
`native-aborted` includes the reason. Verify visible geometry and body
finish, rapid swaps, unrelated assembly, selection changes and menu exit.
