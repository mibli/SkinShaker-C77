# Weapon appearance observation API

SkinShaker / IronFixer — first read-only data representation milestone, 2026-12-20.

Read alongside the [data model](weapon-appearance-model.md), [experimental evidence](weapon-appearance-evidence.md) and [documentation audit](weapon-appearance-documentation-audit.md). This is an observation interface, not a reconstruction algorithm or a replacement for the existing donor, geometry, material, decal or refresh paths.

## Layers

| Layer | Entry point | What it describes |
| --- | --- | --- |
| Effective record graph | `model.record(recordID)` | TweakDB flat values and references visited by the existing recipe reader, including candidates/presets/blueprint and optional item tags/placement slots. |
| Factory catalogue | `model.catalogue.requestFactories()`, `pollFactories(requests)` | The four observed factory tables; headers, row occurrences, flag values, paths and exact requested resource hashes. Not an exhaustive registry. |
| Runtime-visible resource definition | `model.requestAppearance(path)`, `pollAppearance(request)` | Public appearance metadata, occurrence order, tags, optional authoring-side fields, exposed component descriptors and dependency/override counts. Not decoded compiled data or a proven complete authored definition. |
| Logical instance | `model.item(itemData)` | Actual inner item/slot IDs, used/empty slots, variants, dynamic tags as exposed. |
| Entity observation | `model.capture("world" or "inventory", includeRecords)` / `model.entity(entity, context, includeRecords, host)` | Context, host/weapon EntityIDs, observed ItemID fields, logical instance, reported appearance values, component occurrences, structural binding candidates. |
| Evidence joins | `model.links(snapshot, catalogue)` | Exact record alias → factory row → reported appearance resource hash; root entity alias → factory row → observed root template candidate. |
| Comparison | `model.compare(before, after)` | Multiset differences in observed component descriptors; item/entity identities and logical observation comparison, no inferred engine operations. |

`GetMod("IronFixer").model` is loaded passively; no game calls at library load, no new hooks, no background scheduler, no saves, no automatic resource requests. The existing `recipe` export and all application paths are unchanged. Explicit resource requests can cause a resource to be loaded into the depot; they are not cache-neutral observations. Perform a baseline capture before requesting resources when investigating loading behavior.

### Values and identity

Observations use `{status="available", value=...}` (including false, zero or an empty array), `unavailable` (nil returned in this view), `error` (read raised an error) or `invalid` (value couldn't be represented with the expected type). Neither unavailable nor invalid proves the field is absent from the source file. Optional field and method names are tested only through guarded public reads; unknown runtime types stay unknown. A layer marked observed may contain incomplete fields. The recipe traversal is bounded by the existing reader; blueprint cycle/depth-limit markers are retained separately. The ledger contains effective flat references, not authored YAML or a complete database dump.

Snapshots consist of plain Lua tables, strings, numbers, booleans. IDs/hashes used for identity retain full decimal digits, never through an unsafe double; TweakDBID hash and length are preserved separately from optional label. CNames keep exposed hash/word values where available; if only a label is readable the key is explicitly labelled as such. ItemID observations capture record, combined hash, RNG seed, and optional counter/flags individually; a combined hash is not a guaranteed identity equality test. No native item/entity/component or definition handles are retained in snapshots. Resource request objects are the deliberate exception: they hold caller-owned load tokens only, and should be discarded when complete or on session change.

### Definitions and joins

Definition occurrences are not deduplicated by resource/name. Grouping by reported component appearance path/name is a *candidate grouping of current metadata*, not unique definition identity or immutable lineage. Runtime-visible definitions may omit authoring fields, arrays or component handles; `preset`, `baseEntity`, `baseEntityType`, `partType`, `parentAppearance` and counts are sampled if exposed. Opaque compiled data is represented by its exposed type only. No compiler/dev metadata semantics are inferred and no compiled content is decoded.

Use the factory-specific lookup. The result is a list of matching row occurrences, with status `candidate`, `ambiguous`, `not-observed`, `incomplete` or `unavailable`. It never silently selects one of several aliases. `not-observed` is scoped to the enumerated rows, not resource existence. A candidate may have incomplete coverage, and a match may have no valid resource hash. Raw values for `shared` and `preload` remain in the row cells. The optional links operation only follows known exact aliases and hashes, preserving the logical installed-part slot and snapshot occurrence index. It does not interpret matching origins as exclusive providers or classify a mesh as an attachment.

### Observed component composition

Every listed component occurrence is retained, including non-mesh components, and even repeated identical handles in the returned list. The local list position is an occurrence index, not an engine-assigned component identity. Reports include component name/class, CRUID if exposed, owner, enabled state, metadata origin, mesh hash/mesh appearance, separate skinning and transform-parent fields, chunk mask and alwaysVisible if exposed. Skinning groups and parent groups are distinct; a direct name match yields candidate parent occurrences, not confirmed unique parent ownership. Missing matches or ambiguous matches remain explicit.

World/preview context is chosen explicitly; the world getter does not report the menu selection. Host and weapon entity IDs are separate fields. The generic transaction appearance read is separate from the entity appearance getter and the reported component definitions. Neither is assumed to identify the currently rendered finish. Photo-mode lookup is not yet a built-in capture context; a caller can provide an independently identified entity to `model.entity`.

`compare` compares descriptor multisets, not runtime instance identity; list order and owner ID are excluded from the descriptor comparison so that naturally replacing an entity does not alone imply changing every component. Owner and entity ID remain in the original snapshots. It does not match changed components one-to-one, prove visual change, infer an actual cache entry or establish why a component was added/removed. Differences in availability/errors are observation differences too. No snapshot is an atomic engine/render-state capture.

## CET console checks (no mutation)

After installing the matching runtime and starting the game, confirm the new passive export:

```lua
ifModel=GetMod("IronFixer").model; print(ifModel and "model ready" or "model missing")
```

**1. Baseline outside inventory with the original Grad drawn.** The second argument opts into the effective record graph for the root and actual installed parts, using their observed IDs.

```lua
ifWorldA=ifModel.capture("world",true); print(RedFunc.SetClipboardText(ifModel.summary(ifWorldA)))
```

Compact summary is intended for a clipboard-friendly first pass. For exact field states and record/structural groups, use the complete plain snapshot formatter:

```lua
print(RedFunc.SetClipboardText(ifModel.format(ifWorldA)))
```

**2. Open inventory and capture the puppet-held weapon.** If the menu has no selected/held weapon, report unavailable rather than substitute the world weapon.

```lua
ifPreviewA=ifModel.capture("inventory",true); print(RedFunc.SetClipboardText(ifModel.summary(ifPreviewA)))
```

**3. Compare a natural redraw of the same item.** Exit inventory, use normal unequip/reequip or draw, then capture when the weapon is naturally present. No scripted refresh, no appearance mutation.

```lua
ifWorldB=ifModel.capture("world",true); print(RedFunc.SetClipboardText(ifModel.format(ifModel.compare(ifWorldA,ifWorldB))))
```

Check the exact item and entity identities before interpreting the multiset. If the item identity changed, label that as a specimen change. Do not equate no component difference with no engine work.

**4. Inspect the static factories separately.** Explicitly start their resource requests; poll again later if a table is pending, rather than issuing another request.

```lua
ifFactoryRequests=ifModel.catalogue.requestFactories()
```

```lua
ifIndex=ifModel.catalogue.pollFactories(ifFactoryRequests); for k,v in pairs(ifIndex.factories) do print(k,v.status,v.value and v.value.rows.value and #v.value.rows.value) end
```

Once terminal, discard the token table: `ifFactoryRequests=nil`. The plain catalogue remains available. Check alias and resource joins:

```lua
print(RedFunc.SetClipboardText(ifModel.format(ifModel.links(ifWorldA,ifIndex))))
```

**5. Inspect a named resource view.** This example refuses an ambiguous/missing alias and uses the path returned by the weapon appearance factory, rather than constructing a path from the record name.

```lua
local f=ifModel.catalogue.find(ifIndex,"weaponAppearances","Preset_Grad_Default"); if f.status=="candidate" and not f.incomplete then local p=f.matches[1].row.depotPath.value; if type(p)=="string" and p~="" then ifAppRequest=ifModel.requestAppearance(p) end else print(f.status) end
```

```lua
if ifAppRequest then ifAppView=ifModel.pollAppearance(ifAppRequest); print(ifAppView.status); if ifAppView.status=="available" then print(RedFunc.SetClipboardText(ifModel.format(ifAppView))) end end
```

Discard the request after a terminal result: `ifAppRequest=nil`. For a part resource, use `partAppearances` and the observed alias from the installed part graph. Do not conclude that an empty component collection is an empty appearance.

Repeat the world observation and provider join for Overwatch or the second Grad *only after* closing the menu and getting it in hand. Compare the returned actual part/provider identities, not the name of the weapon selected in the UI.

## Future lifecycle and reconstruction research (planned, not results)

This is the instrumentation baseline. Keep experiments independent:

1. **Natural lifecycle baseline:** separately observe world and inventory during holster, draw, menu opening and closing, normal unequip/reequip. Preserve item identity, host/weapon identity, component occurrence snapshots, exact actions, game/mod versions and visible result. Avoid explicit depot loading during the first pass.
2. **Extraction/assembly correlation:** in a separate experiment, use the existing read-only Codeware probes and version-specific public event stages. Correlate ordered event observations with available builder identifiers and definition metadata, then initialized/attached entity snapshots. Do not match an early builder to an owned item merely by component name or count. The current model adds no new lifecycle hooks.
3. **Definition refinement:** compare effective flat graph, public resource view, authored export where appropriate, and observed source providers. Carry forward audit D01–D10 with evidence; unresolved cases remain unknown. No assumption that a target definition can be recreated directly from its runtime-visible fields.
4. **Operation trials:** only after the baseline and appropriate prerequisites are understood, test one supported operation at a time against the same item, with before/after model snapshots and actual visual confirmation. Distinguish an in-place component finish change from replacing a component collection, refreshing an attachment or rebuilding a world/preview entity. Document failure/rollback paths independently.
5. **Rebuilding route:** produce a separate evidence-backed lifecycle/route document after these trials establish which operations act at which stage. Do not make the representation implement a presumed route.

Offline fixture coverage: `tools/test_weapon_model.lua` uses representative E08/E10/E12 data (not full in-game snapshots) and synthetic errors, ambiguous aliases, duplicate appearances, nested bindings and preview repeats; existing Lua, script-only boundary and packaging tests remain. First live CET validation of this new representation is pending.

## Opt-in lifecycle recording (experimental)

The new IronFixer observer records public Codeware callbacks via
`IFWeaponLifecycleRecorder` and periodically samples the existing model from
the SkinShaker CET update loop. It is idle on load. The registered callback
set is a coverage declaration, not a complete list of all engine events.
The [Codeware callback documentation](https://github.com/psiberx/cp2077-codeware/wiki#game-events)
describes the public stages; successful registration is not proof that each
stage fires for every assembly. In particular Extract can have no assigned
item/entity identity; it is deliberately not type/record-filtered, so unrelated
extractions can appear. Other entity lifecycle events are retained only for
entities that cast to WeaponObject; ignored callbacks are counted. No
component-toggle/resource callbacks are subscribed at present. Detach and
Uninitialize capture identity only, not component collections. Missing data,
zero IDs, failed registration, truncation and dropped rows are not evidence of
absent engine operations.

The native service copies event values immediately (identity, reported
builder metadata, template/appearance/custom group descriptions, component
names/classes and exposed skinned-mesh appearance names) without keeping any
engine objects alive. There is one bounded callback stream (256 events, no
overwriting, 192 detail lines per event), plus independently sampled world and
inventory snapshots (0.25 seconds while recording, at most 96 changed or
explicit baseline/end samples, without record graphs). Every sample and
manual mark carries the native row count observed at that point. Ordering is
callback delivery order, not an engine-thread timing guarantee. The inventory
context may describe a retained puppet rather than an open menu; no menu
visibility is inferred. A sample's native count anchor is not an atomic ordering barrier: E23 sampled a reachable 11-component preview with item data before the next recorded Attach callback. No matching of zero IDs, duplicate names or early
builders to later entities is performed. A model comparison describes observed
descriptor differences, not whether an operation actually rebuilt an entity.

CET, with the original weapon drawn outside inventory and at a quiet location:

```lua
ifObs=GetMod("SkinShaker").observer; print(ifObs.start())
```

Optional manual marks record actions, not inferred engine events:

```lua
print(ifObs.mark("switch to slot 2"))
```

Perform one action naturally, wait for the intended weapon to appear, then:

```lua
print(ifObs.status()); print(ifObs.stop()); print(RedFunc.SetClipboardText(ifObs.report()))
```

The compact report contains registration status, native event headers/group
counts, sample identity/part/origin summaries, and component multiset changes.
`ifObs.report("events")` also includes individual native component descriptions;
`ifObs.report(true)` exports the complete plain observation ledger and snapshots.
For the current lifecycle investigation, the full report alone is sufficient; do not send all three representations. E21–E23 live validation confirms that same-session IDs can correlate a newly assembled entity to a subsequently sampled inventory puppet. Unrelated Extract rows are expected; no need to eliminate pedestrians, provided the event budget is not exhausted. Starting another
capture replaces the prior report; copy it out first. If a quiet trial still
fills the limit, shorten the observation window before adding an explicitly
scoped filter. A session-end callback disarms the service; a recording does
not intentionally continue into the next save. Do not retain native event
handles or call component mutation methods from the observer. The REDscript
side needs live compiler/game validation; offline tests exercise Lua reporting
and static boundaries, not engine event delivery.

### Intervention policy for this investigation build

The native saved-assembly system and the automatic weapon, scope, palette,
resolver and refresh workers default OFF on startup. Preferences are not
deleted. The observer remains available independently. Existing explicit
low-level diagnostic commands are still available and may modify the engine;
they are not part of a passive baseline. The native palette's ready flag
is disabled during observation, and ordinary selection calls are rejected.

```lua
print(GetMod("SkinShaker").engine_intervention_status()) -- false by default
```

For a separate deliberate intervention trial only, use
`GetMod("SkinShaker").engine_intervention_enable(true)`. Disable with
`engine_intervention_enable(false)`; an already-started refresh may finish
cleanup before the passive baseline is safe. Switching off does not promise
to undo visual changes already applied; reload or naturally recreate the
entity for a clean baseline. The flag is not persisted; each process starts
disabled. Low-level switches do not start the automatic workers by themselves.
