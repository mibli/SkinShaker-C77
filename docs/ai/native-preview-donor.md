# Native preview donor

The in-game smoke test returned 37 native Dex components, zero identity
mismatches and a closed notification. SkinShaker now uses this service for
native donor acquisition rather than the old stable-snapshot polling
worker. IronFixer remains passive on load; SkinShaker installs hooks at
initialization, and queues production work only with intervention enabled.

- The requesting feature chooses an authored item/appearance source and
  supplies its native source ItemID. Do not pass an already rendered
  preview entity or its components.
- Request creates an engine preview ItemID and a disposable notification
  using the existing inventory item-mode host. The request's marker
  identifies the notification; the native callback service correlates
  the preview ItemID (normalizing the display counter) and one entity.
- Both Reassemble and AfterAttach are required, in either observed
  order. Exact inventory puppet slot matches are excluded, not copied.
  Callback readiness is not proof of completeness: the consumer must
  validate the desired native composition before using it. No expected
  component count, family mapping, or periodic snapshot comparison.
- A synchronous consumer receives the live native donor. Capture only
  the relevant data/prototypes in that callback, not the entity.
  Do not retain native donor handles past the callback. A returned
  false rejects the donor; an exception also triggers cleanup.
- Cleanup clears and closes only the marked notification and releases
  references. Session end, notification destruction and explicit cancel
  also terminate requests. A one-shot native deadline handles stalled
  requests when the game's delay system runs; it is not a real-time
  guarantee under a paused menu. A closing notification must report
  OnUninitialize before the service starts another job.

The consumer owns swappable-part retention, native component selection
and reconciliation. No manually implanted attachment meshes from
standalone item-preview experiments can be used as transfer sources for
world or inventory-puppet appearances. Standalone preview rendering is
a separate consumer, not a donor preparation step.

## Production integration

The resolver requests on explicit variant selection or a cache miss. An
inventory-host lifecycle callback wakes deferred requests; the donor's
idle callback advances the queue after closure. Closing the inventory
cancels the owned donor and defers the request until the host returns.
There is no donor frame tick, visibility reinforcement, record-only
candidate polling, or accelerated polling while acquiring a donor.

At readiness, the body selection is represented with the consolidated
model and projected into the existing map format. Native geometry
descriptors and decal prototypes/recipes are captured from the same
engine assembly before disposal. The selection excludes attachment-named
meshes and explicit Scope/PowerModule/Muzzle bindings on either side.
The existing geometry, material and decal reconciliation and persistent
schemas are retained. The generic read-only experimental planner is
not substituted for the tested production path.

Recovery of already-saved maps works as before; missing donor data waits
for the verified inventory host instead of opening a global notification.
The old record-only probe remains available for explicitly armed
diagnostics, not production acquisition. Other runtime refresh and decal
workers have not been converted to callbacks in this change.

For a live integration test, enable intervention, select a previously
uncached native finish in item mode, and inspect
`GetMod("SkinShaker").weapon_donor_status()`. Verify the resulting
body, retained attachments and their appearance, and notification closure.

## CET smoke test

Open the inventory item mode with intervention disabled. Load the new
REDscript package (restart the game: a CET reload alone does not compile
new REDscript classes). Register the optional hooks once:

```lua
print(pcall(function()return GetMod("IronFixer").previewDonor.install()end))
```

Ask for a known native preset and print its observed component count
once in the readiness callback:

```lua
local d=GetMod("IronFixer").previewDonor;print(d.request(ItemID.FromTDBID(TweakDBID.new("Items.Preset_Liberty_Dex")),function(e)print("Native donor ready:",e:GetEntityID().hash,#e:GetComponents())end,function(s,v)print("Donor:",s,v)end))
```

```lua
local m=GetMod("IronFixer");print(m.model.format(m.previewDonor.status()))
```

Cancel a pending request, if required:

```lua
print(GetMod("IronFixer").previewDonor.cancel())
```

Verify native identity matching, event readiness, visual completeness,
notification dismissal and no change to the equipped/visible item.
If the status remains closing after completion, try `collectgarbage("collect")`
once after the callback returns and inspect status again. Do not start
a second donor while the first notification is still closing.
The isolated donor path was verified live for Dex; the integrated
queue, host callbacks and other source presets still need runtime
validation. Offline Lua tests are not a game simulation.
