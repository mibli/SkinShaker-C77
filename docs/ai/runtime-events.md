# Production runtime events (phase 9)

The goal is no inventory, equipped-item or component sampling during stable
idle periods, not to ban frame dispatch itself. CET frame callbacks are a
delivery boundary; native callbacks provide signals and bounded active jobs
retain the timing checks required by the working reconstruction algorithms.
This change does not add attachment mesh transfer, change persistence formats,
or alter the native donor/attachment retirement protocol.

## Entry and lifetime

- SkinShaker enables intervention after CET initialization if the production
  relay and donor hooks are available. An explicit console disable stays
  effective across game sessions (until CET reload). If relay installation
  fails, stay disabled; report registration in `runtime_event_status()`.
- `SSRuntimeEvents` is a small REDscript service, not a recorder. It registers
  Codeware Session/Start, Session/Ready and Session/BeforeEnd, plus weapon
  AfterAttach, Reassemble, Detach and Uninitialize. It filters by player-owned
  item or Preview flag and exact mounted right/left entity identities. Only
  four value IDs are retained for recognizing retirement after slot removal;
  there are no component reads. Disabled intervention skips weapon processing,
  but still observes session events so the opt-out survives a reload.
- Session/Start sets the new native system's policy without prematurely
  marking unloaded persisted recipes restored. OnRestored or Session/Ready
  restores saved recipes; the existing Lua session claim resets caches.
  Session/BeforeEnd cancels queued dispatch and pending attachment work.
- CET receives the native reason and observes menu edges, item chooser changes,
  and equipment EquipItem/UnequipItem. These events also matter when the native
  entity does not rebuild. Equipment observer availability is reported
  individually; a selection or native lifecycle event may provide coverage
  when a particular RTTI hook is unavailable.
- The existing attachment pipeline independently authorizes exact player
  inventory changes. Its completion wakes the runtime. No attachment donor
  or whole-inventory enumeration is used. Debug recorders remain opt-in.

Codeware session callback definitions:
https://github.com/psiberx/cp2077-codeware/wiki
Equipment observer signatures:
https://scripting.replay.re/client/classes/EquipmentSystemPlayerData/
Optional Mod Settings callback:
https://github.com/jackhumbert/mod_settings/blob/main/src/redscript/mod_settings/ModSettings.reds

## Scheduling and remaining work

| Worker | Dispatch |
| --- | --- |
| Scope appearance | One-shot invalidation; direct exact owned scope reconciliation on attachment completion. |
| Weapon body/material | Invalidation, donor completion, or saved preference selection. At most eight 150ms-spaced passes for observed geometry settling or pending mesh tokens; stop immediately once resolved. A missing donor map waits for its callback, not a timer. |
| Decals | Four-pass bounded settling window on invalidation (needed for the existing three-observation equipment stabilization and two-observation assembly checks). Exact pending native preparation may continue until its existing timeout; outside the menu an unresolved active plan suspends after four seconds and waits for a new event. Unselected items or absent donor resources do not justify recurring sampling. |
| Equipment refresh | Event wake-up while waiting; frame steps only for a pending detached preview or active holster/rebuild/draw transition, retaining the existing timeout and settle checks. |
| Mod Settings | Startup/registration and OnModSettingsChange; no periodic read. |
| Palette UI | Native NeedsUpdate gate, cached service handle; only an active inventory screen, command, modal or cleanup can run the existing widget and input-timing logic. Active-screen geometry/layout tracking remains intentionally unchanged. |
| Diagnostic observer/overlap audit | Explicitly armed only. |

Four-pass/eight-pass windows are bounded settling, not permanent fallback
polls. They may restart when a relevant event arrives. Resource native-token
completion callbacks, exact equipment event payload filtering, and replacement
of remaining active UI timing checks can be investigated independently after
live validation. All persistent recipe and appearance transfer APIs are
unchanged. Old top-level Lua compatibility entry points are inert markers;
their historical implementations remain in Git. Debug recorders can later
be extracted as a separate optional mod with SkinShaker/IronFixer dependencies.

## Validation

Local Lua tests simulate explicit events and assert that 120 idle frames do
not increase the worker dispatch counters. They cover native donor completion,
geometry/material resource settling, per-instance scope and muzzle changes,
preview/weapon reconstruction, saved recipe recovery, session policy, and
default-on startup/fail-closed service registration. Static tests check
native script boundaries; they are not REDscript compilation.

In game, first verify compilation and the registration report:

```lua
local m=GetMod("SkinShaker");print(RedFunc.SetClipboardText(GetMod("IronFixer").model.format({intervention=m.engine_intervention_status(),events=m.runtime_event_status(),attachment=m.attachment_change_status()})))
```

With a loaded save, remain idle in world view for several seconds to allow
settling, then take two reports several seconds apart. No work counters should
advance without a relevant event. Then test draw/holster, equip/unequip,
inventory selection, body and scope skinning including return to original,
same-model scope swaps, silencer install/remove, save/quickload with a
remembered weapon skin, and explicit disable followed by reload. Check
visuals, not just status. Verify the optional Mod Settings callback and
palette right-click unequip regression. Native game compilation, event
ordering and a stable idle performance trace are still required.

## Phase 9 live results and scope follow-up (2026-12-22)

Tester reported all nine registration hooks available, intervention enabled.
Two idle reports were identical (16 signals; decals 25, refresh 10, scope 9,
weapon 9). Draw/equipment changes, body and scope skinning, attachment changes,
right-click unequip, save/quickload and entering inventory from another drawn
weapon produced bounded event work with no reported visual regression except
scope restoration. A later report reached 115 signals; it was not a second
controlled idle test. Work counts are dispatches, not timings.

Scope reset previously removed the last preference and invalidated the worker,
but its no-preference guard then skipped the live meshes. Coloured scope
experiment: Liberty Pimp and exact short_02 scope 7688790717048405197
(seed 100063352), inventory entity 10108446, provider 6275425201187524435/neon1.
Both meshes 14019526922557570611 and 1108159667608352474 initially had neon_1;
after selecting neon2 only the former had neon_2. The second stayed neon_1,
consistent with the reported pink remnant (visual causality not isolated).
Provider tag stayed neon1. The world entity in that experiment was a different
Grad; it is not evidence about the Liberty world instance. Earlier default
scope test confirmed the world and inventory could retain different stale
finishes when only the preview was reconstructed.

Phase 9.1 removes the fixed housing hash gate. Exact mounted scope identity
remains the caller's responsibility. The passive resolver joins the live
Scope anchor's origin resource/tag to bound mesh components, enumerates
already-exposed mesh appearance names, and resolves native tag aliases per
mesh. Native alternatives and explicitly exposed custom names establish
material capability; default-only unrelated details are not skin targets.
This is a live capability-based material rule, not a reconstruction of every
authored .app component/material assignment; unobserved catalogues and
conflicting/unknown providers fail closed. No resource requests/polling,
manual attachment mesh insertion, or SSS pack changes. New custom mesh
appearances can participate automatically if exposed. If a desired finish
is unavailable, eligible meshes fall back to their recoverable native finish
rather than retain another selected finish.

A reset queues exact instance/context flags even with zero preferences.
Matching world and preview entities are restored independently; the other
context can remain pending until an actual lifecycle event exposes it
(e.g. a holstered cached weapon). No native refs are retained. Reselecting a
finish or session cancellation clears its outstanding reset work. Unit
tests exercise the observed short_02 secondary mesh, new custom-capable
mesh, unchanged default-only details, unrelated provider/binding, missing
catalogue, ambiguous anchor, last preference reset, deferred world reset and
idle dispatch. Live scope coverage across all families, visual verification
of restoration and custom pack coverage remain outstanding.
