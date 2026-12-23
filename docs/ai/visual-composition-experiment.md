# Experimental shared-provider composition

The Nue/Tamayura test resolved native donor `Items.Preset_Nue_Arasaka_2020`
successfully without donor mismatches. The recipient retained its own item
identity, four logical part record types, shared template and provider.
The previous planner proposed zero replacements: thirteen source meshes
and nine target meshes had distinct component names. All nine target
recipes were captured. This establishes recoverability, not renderability.

This commit removes the hand-written native model-line exclusions. Family
eligibility uses the existing common provider, entity and item type checks;
no new subfamily YAML or pack-specific rules are introduced.

For completely disjoint body-mesh sets, the planner now requests a native
visual composition rather than guessing name pairings. Each donor recipe
must match its own reported provider and bindings and a source extraction
group with those bindings. The second live dump showed distinct per-slot
source appearance resources; cross-model resource equality is not required
for the marker, and the donor recipe retains its own provider. The full set of recipes is captured before
arming; construction uses the existing native extraction callback and
resource tokens. Up to 32 additions are supported for composition. Multiple
extraction groups can be processed in one event without adding the same
recipe twice. The original source body is suppressed only after every
expected donor name, mesh and CRUID is present on the selected item.
Added components are initially disabled; exact-item visibility reconciliation
activates them together and restores original visibility when the selection
is cleared. Existing ordinary same-name/stem replacement and additive
appearance paths are retained for this experiment. No inventory replacement
or TweakDB appearance mutation is made.

This is not yet a general composition solver: unsupported binding types,
incomplete recipes, non-skinned component classes and animation rigs are not generalized. A donor may still
fail in-game native extraction, visibility, attachment placement or
animation. The stock proxy and non-skinned components remain original.
The native extraction callback can encounter other items' shared groups;
inserted meshes start disabled. Confirm that an unskinned second Nue
remains unchanged. The save-facing finish recipe now includes composition
and hidden-source fields; use an experimental/clean save.

## CET test

1. Build/install the runtime only. Turn off the optional cover-native-looks
   setting if the native donor is hidden by the SCP catalogue.
2. Equip a plain Nue in zero-based weapon slot 0. Open its inventory detail
   screen. Run `print(GetMod("SkinShaker").weapon_looks(0))` and confirm
   `native:125164720269` (the observed native Tamayura donor) is present.
3. Run `print(GetMod("SkinShaker").weapon_skin(0,"native:125164720269").message)`.
   Wait for native reassembly, inspect the puppet, return to gameplay and draw.
4. Collect `weapon_composition_status()`, `weapon_reconstruction_debug()`,
   `weapon_donor_status()`, and a world/inventory model snapshot; verify
   actual component visibility, not merely recipe capture. Inspect ADS,
   reload, holster and redraw, and a second unskinned Nue.
5. Restore via `weapon_skin(0,"original")` and verify the source is visible
   again. Reload a clean save if a visual or lifecycle problem occurs.

The mock tests exercise the observed 13-to-9 composition and partial
readiness/reset behavior, but cannot compile REDscript or validate engine
assembly. Git history retains the previous implementation.


## Mixed topology and rigid children (2026-12-23)

The Nowaki donor (native:147586763229) shares components with the Masamune.
Its `base1_7170` is an entSkinnedMeshComponent with no skinning object in
either the world or inventory puppet. Its enabled hard transform binding
points at the donor's `base1_6208` mesh, which itself binds to Barrel. Both
have the invisibleWithScope visibility parameter. No synthetic skinning
binding is necessary or desirable for this rigid child.

The composition planner now consumes the same geometry matching result
as the live replacement worker: retain shared resources, swap paired
resources live, reconstruct missing components, and suppress only the
unmatched source geometry. Named parent/child dependencies are excluded
from renamed resource pairing and additions are ordered parent-first,
using the same extraction group for the child and its parent. The native
builder permits absent skinning and waits for added parents in the group.
Saved addition bindings are recovered for cold geometry planning; no
receiver-specific suppression data is added to the variant catalogue.

At this stage ordinary live replacement and pure additive decal paths were unchanged.
No animation mask or rail visibility work, pack schema changes, subfamily
restrictions or item/stat modification are included. Mixed topology and
dependency ordering have mock coverage; actual engine extraction and
REDscript compilation still require the Masamune/Nowaki regression.

## Engine regression results (commit ff61325, 2026-12-23)

The tester compiled and installed the mixed-topology runtime and reported
that all tested appearances looked correct. The exact held original record
was confirmed as `Items.Preset_Masamune_Default`, combined ItemID hash
`15148106274116785047`. The Nue was a separate equipped
`Items.Preset_Nue_Default`, hash `8710586707651298281`.

| Transition | Observed outcome |
| --- | --- |
| Masamune to Arasaka 2077 / Nowaki (`native:147586763229`) | 9 expected, 9 attached and 9 original meshes hidden, status applied |
| Cold process start, same Masamune and selected Nowaki | new entity 10111175, same item, 9/9 attached, 9 hidden; all addition recipes reported stored |
| Nowaki to Neon Masamune (`native:111769479336`) | no residual source or target mesh, no replacements, ordinary appearance path |
| Restoration of original | selection empty; tester reported normal visuals |
| Nue to Arasaka 2077 / Tamayura (`native:127900414315`) | 9/9 attached and 13 original meshes hidden, status applied, same original ItemID |
| Unmodified Silverhand weapon | normal visuals; exposed a stale global diagnostic (the last plan belonged to the Nue) |

The opposite Nowaki-to-Masamune composition was also observed with nine
additions and nine suppressed meshes on another exact item. In the
Masamune-to-Nowaki direction, both `base1_6208` and its rigid dependent
`base1_7170` were present under their donor names, including on cold start.
The latter continued to report the absent skin binding and the explicit
mesh parent. This confirms native construction of the rigid child, not
just successful recipe capture. Earlier Nue/Tamayura experiments also
confirmed attachment placement, reload animations and cold save reload.
The current logs alone do not measure those animation or attachment
properties for every Masamune variant.

The first rejected selection was an equipment-slot mismatch, not a planner
failure. The ordinary transition dump identifies Neon, not Pimp; the
specific Pimp transition was not separately identified by that dump.

## Unified additive reconstruction and item-scoped diagnostics

The native residual planner now handles both pure additions and mixed
topology. It uses the geometry match, captured recipes and actual parent
relationships; no same-model prefix or decal name is an eligibility
condition for native reconstruction. Root-bound additions such as the
Lexington/Jurij example can use an existing source marker with the same
appearance provider even though the bindings differ. A complete matching
name is only a deterministic marker preference, not a gate. Source
groups entirely absent from the donor observation are retained rather
than suppressed; the known Lexington observation omitted the magazine
and reload groups, not necessarily the actual weapon's magazines.

Both pure native additions and mixed compositions now share the persisted
recipe and all-target readiness/visibility path; a pure addition has an
empty hidden-source list. Live resource changes remain in the geometry
worker. The bounded, captured-decal prototype clone path remains a
menu-only fallback, never a native reconstruction strategy or a source
suppression mechanism. No new save fields or pack declarations are needed.

The composition status command now inspects the actual held item,
its current variant, stored recipes and attached component visibility at
the time of the request. It no longer stores a global last-event status.
Reset and unrelated unskinned weapons report their own original state;
the detailed reconstruction output also reports retained components.

Regression coverage includes a pure addition with arbitrary component
name, the observed root-bound Lexington case with absent magazine
groups, retained and live-paired resources, parent-first rigid children,
cold recipes, clone fallback, all-target readiness and querying another
held item. The next in-game check should cover an additive Liberty/Dex
or Lexington/Jurij look, restored original, a mixed Nowaki/Tamayura look
and switching to an unrelated weapon. The new unified native additive
visibility behavior is not yet validated in the engine.

## Explicit transient donors and duplicate appearance ownership

A temporary clone of the Grad Neon record with explicit `appearanceName`
values `neon1` and `neon2` assembled both distinct material maps using
the production preview worker. The explicit donor had 77 components
rather than the native donor's 57; the same named mesh/look pairs
appeared more than once. Matching material maps remained consistent
with native seeds resolving to the corresponding appearance. Temporary
record names needed to be interned in the CName pool to be discoverable
through the existing manifest's string conversion.

The explicit Liberty Dex donor contained the same decal mesh and look
three times, all enabled: two from provider 9110952330735885843 and one
from 5273201298750726364. The geometry descriptor formerly selected
the last occurrence while recipe and prototype capture searched for the
first, producing a provider mismatch and clone fallback.

The snapshot now keeps the first eligible component as its representative
and aggregates duplicate counts/cohort ownership independently. During
the synchronous donor callback, the actual representative handle is
passed to recipe and prototype capture, with no second name lookup.
Conflicting geometry descriptors discard their representative as well.
Only detached descriptors, stored recipes and explicit cloned prototypes
survive the callback. No provider exceptions, new save fields or
changes to pack declarations are required.

The offline regression reproduces the three observed Liberty components
and verifies the same representative reaches both capture paths and the
native addition planner. The revised path still needs in-engine validation
including a fresh explicit donor and the normal native Dex finish.

### Live confirmation (2026-12-23)

The revised explicit Liberty Dex donor reached `applied` with expected=1,
observed=1, targetVisible=1 and nine retained components. Its captured
representative came from provider 9110952330735885843, matching the
descriptor. The intervening `awaiting-components` observation was on the
old world entity. The inventory close triggered the normal rebuild and
the reconstructed appearance became visible on the replacement entity
without requiring a manual weapon switch. Grad neon1/neon2 were both
resolved as zero-addition material changes. This supports explicit
appearance donors with the existing IronFixer planner and no pack-specific
reconstruction logic.

The logged repeated cached-recipe rejection during natural draw is a
separate performance investigation. These results establish successful
composition rather than proving the absence of all callback overhead.

### Native icon resolution (2026-12-23)

The CET native IconsNameResolver translated the ordinary Grad Neon record to
`UIIcon.weapon_Preset_Grad_Default_None__Neon`, which exists. The newly
generated precise Grad donors resolved to distinct native identifiers:
`UIIcon.weapon_Preset_Grad_Default_neon1__Neon` and
`UIIcon.weapon_Preset_Grad_Default_neon2__Neon`. The eleven precise
Achilles identifiers were all resolvable but had no corresponding UIIcon
records. The generated donor name is not part of this icon key.

The stock Unity, Grad and Hyakume records all have the placeholder
`UIIcon.ItemIcon` in their icon flat. Hyakume instead uses the explicit
`iconPath` `hyakume_default`; the native automatic resolver returned
`UIIcon.undefined_w_att__scope_short_02_None_` for it, so the standard
explicit path must remain supported. No inventory items were spawned.
The next integration check is that registering a precise UIIcon makes the
picker and inventory select it before falling back to the native group icon.
No changes to IronFixer are required.

The follow-up attachment probe resolved the stock Hyakume to
`UIIcon.undefined_w_att__scope_short_02_None_` and the private SSS look to
`UIIcon.undefined_sss_private_short_02__sss_custom_matte_black_None__sss_custom_matte_black`.
Neither UIIcon existed. This confirms the same automatic naming mechanism
distinguishes attachment providers and visual tags too. The shared resolver
now prioritizes a valid automatic record over a stock explicit iconPath,
then uses the declared cosmetic source and original icon as fallbacks.
No icon generation or new icon assets are included in this change.

The gold power_02 muzzle likewise resolved to
`UIIcon.undefined_sss_private_power_02__sss_custom_pimp_None__sss_custom_pimp`.
The SSS authoring generators now register one native UIIcon placeholder for
each private provider and look, inheriting the stock UIIcon record using
TweakXL's base-record mechanism. The scope tiers share a provider and icon.
The placeholder adds no textures and the runtime is unchanged; future
previewer output can replace the inherited record with actual artwork.
The stock muzzle icon mapping comes from the earlier attachment audit:
power_02 = silencer_1, power_03 = silencer_3, power_04 = silencer_4.
