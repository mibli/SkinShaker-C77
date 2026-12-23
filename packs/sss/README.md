# Skin Shaker Scopes (SSS)

Optional, locally generated scope-housing materials. Install the Skin Shaker
runtime and this pack; the SCP pack is optional. No legacy REDscript is built
or shipped. New builds use the `Items.SSS_` record namespace, `sss_custom_`
visual tags and `sss_custom_scopes` depot paths. Graphite is no longer generated
by default.

## Build or reuse

Requires Python 3, PyYAML, WolvenKit CLI and your own Cyberpunk game files for
building. Runtime and SCP packaging do not require WolvenKit or PyYAML.

From the repository root, edit `res-packs/sss/scope-presets.yaml` then run:

```sh
make sss-build GAME="/path/to/Cyberpunk 2077"
make sss
# Both steps together:
make scope-pack GAME="/path/to/Cyberpunk 2077"
# Reuse an existing binary pack:
make sss-import SCOPE_SOURCE="/path/to/SkinChangerPlus-CustomScopes.zip"
make sss
```

The build produces `res-packs/sss/build/` with only the install files
(private providers and mesh-patch archive, ArchiveXL factory and mesh patch mappings, cosmetic YAML and additive
catalogue). Packaging creates a date-versioned SSS ZIP with meta.ini.
New builds of `SSS_CustomScopes.archive` contain standalone materials, their
setup/template dependencies, mesh-only patches and one independent
appearance provider per model/finish. The `SSS_CustomScopes.archive.xl`
sidecar registers the private part-appearance factory and patches only stock
`.mesh` resources, never stock `.app` resources. No runtime recipe manifests
are generated.

Replace the previous SSS installation rather than overlaying it; update the
runtime too. In particular remove stale SSS `recipes/sss.yaml` and
`recipes/sss.json` from the SkinShaker CET directory if upgrading from a
material-only build; replace the old archive and sidecar, do not delete the
new factory/mesh sidecar. Unrelated packs are unaffected. The builder removes
obsolete generated manifest files from its staging directory. The generator retains its own `Items.SSS_` IDs and tags for reproducibility;
these names are not required by the runtime. Old catalogue files must be replaced. Generated material
depot paths may change between builds; they are not saved cosmetic IDs.
Legacy imports retain their compiled archive and patch; see compatibility
guidance below. Do not commit generated resources or cache files.

Customize CLI path with `WOLVENKIT=/path/to/wolvenkit-cli`, configuration with
`SCOPE_CONFIG=/path/to/presets.yaml`, and models with `SCOPE_MODELS=short_01,long_01`.
For pre-exported WolvenKit JSON use `SCOPE_ARGS='--exports /path/to/json'`.
For JSON/config-only debugging use `SCOPE_ARGS='--generate-only /path/to/new-folder'`
with the `sss-build` target (not `scope-pack`). `make scope-test` runs
game-independent generation, import and packaging tests.

Cold-cache builds group extraction by archive and dependency wave, and batch
JSON conversion in groups of up to 48 files across depot directories. If a batch
cannot resolve or produce the expected outputs, the original extraction or
conversion path is used. Each build prints the WolvenKit invocation counts and
elapsed time. Pass `SCOPE_ARGS=--no-batch` to compare with the original path.

The default configuration builds just matte black (`#000000`, roughness 0.85,
metalness 0.15): 16 scope models and 22 cosmetic records including the tier-5
variants. The hue was darkened from #101010 after the successful Phase 10.1 test;
roughness, metalness, layer assignments and stable cosmetic IDs are unchanged.
The #000000 rendering still needs a visual check. Importing an old compiled
pack preserves its original materials and cosmetic records.

## Compact material generation

By default, the builder reuses native mesh material names for unchanged
chunks (including local glass and highlight blockers). It generates new
materials only for modified multilayer finishes. This avoids compiling and
shipping copies of otherwise unchanged native material instances while
preserving the vanilla mesh's original material entries through ArchiveXL.

Identical generated layer templates, multilayer setups and modified material
instances are shared across scopes and presets under
`sss_custom_scopes/shared/`. Reuse requires the same source identity and
complete serialized content, not merely the same RGB value. Each modified layer selects a deterministic existing tuple of palette names
in its private template, allowing layers which formerly used different
native selectors to share a clone for the same source template and requested
finish. Different presets, masks, texture references or material flags are
not collapsed unless the resulting data is identical. Shared paths are
content-addressed; each named mesh appearance remains an independent patch.
The builder reports unique compiled resource counts by extension.

To compare against the original per-look cloning behavior or troubleshoot a
native-material reference problem, build a second resource tree:

```sh
make sss-build GAME="/path/to/Cyberpunk 2077" \
  SCOPE_ARGS='--no-dedup --output /tmp/sss-unshared'
stat -c '%s %n' res-packs/sss/build/archive/pc/mod/SSS_CustomScopes.archive \
  /tmp/sss-unshared/archive/pc/mod/SSS_CustomScopes.archive
```

Install only one version of SSS at a time. Both modes use private providers and mesh-only patches and
retain the same cosmetic IDs. Test glass, highlight blockers, housing
finishes, inventory preview and player rendering before distributing the
compact build; native material name reuse depends on ArchiveXL preserving the
original mesh entries.

## Inspect materials

```sh
make scope-inspect GAME="/path/to/Cyberpunk 2077" SCOPE_MODELS=short_01
```

Inspection prints zero-based layer indices, opacity, material template,
existing color/roughness/metalness presets, candidate layers and mask paths.
The detailed report is saved to `dist/scope-layers.json` (override
`SCOPE_REPORT`). It does not generate a binary pack.

All 16 models have explicit initial layer selections in the configuration.
GimletEye's original mapping was visually verified in the prior work.
Phase 10.1 checked short_02, long_05, short_06 and sniper_03 with the prior
#101010 material and confirmed the selected housing/cap coverage. Short_06
was observed in inventory only during this particular test; the held world
weapon was still long_05. The other models and the new #000000 finish still
need visual confirmation. Unsupported extraction or material layouts fail
by default. `SCOPE_ARGS=--skip-unsupported` can omit unsupported models,
but their custom records will no longer be present in the rebuilt pack.
Binary conversion and packing still fail closed.

The `materials` map defines reusable color, roughness and metalness; presets
choose a material and their keys form persistent cosmetic IDs. `scope_layers`
selects the layers shared between presets, and `overrides` can refine parameters
or assign materials to individual layer indices. See the bundled config.
Automatic layer selection is a heuristic, not visual mask analysis. Unselected
layers, original masks and glass are unchanged. Housing and cap meshes
are recoloured; a cap must share the exact primary multilayer setup, so its
layer indices carry the same meaning. The 16-model audit identified 25
eligible mesh resources (16 housings and nine caps); decals, indicators,
shadows and shards remain unchanged. Keep stable
preset keys if changing colors. SSS generates one appearance-specific UIIcon per private provider/finish, inheriting the stock icon record listed in `scope-icons.json`. No new textures are required.
No SCP archive, definitions or assets are included or required. The picker
uses stock thumbnails for now; color-specific thumbnails are not generated.

## Native scope assembly audit (developer)

After a complete SSS build, run `python tools/inspect-native-scopes.py`
from the repository root to inspect the cached original game scope assemblies.
The audit writes `dist/native-scope-appearance-audit.json` with depot hashes, typed
mesh component fields from both source and compiled definitions, and any
housing appearance references missing from the original mesh. It does not
invoke WolvenKit, install game resources or generate runtime records. If more
than one complete cached fingerprint exists, pass `--cache <fingerprint-dir>`
to choose the appropriate game version.


## Appearance selection and save compatibility

The vanilla `.app` determines the assembly appearance available to the
engine. The custom `.mesh` appearance supplies only the cosmetic housing
finish. IronFixer changes the rendered mesh component independently;
the original scope item and its native assembly remain intact.

### Private-provider contract for pack authors

Each pack owns its provider namespace. Do **not** add custom definitions to
a vanilla scope `.app`, replace vanilla factory aliases, or modify original
item/preset/loot records. The tested implementation uses a private
`.app` per physical model and finish, registered by an additive ArchiveXL
`factories` table with the native part-appearance schema (`name,path,shared`).
Use a globally unique alias, depot path and finish tag. The SSS generator
uses `sss_private_<model>__<tag>` aliases and
`sss_custom_scopes/<model>/<tag>/scope.app`. A group of explicit records for
one physical model (including its stronger tier) may share this provider.
Multi-finish private providers have not yet been tested.

The shared attachment picker does not interpret record or tag names. Use a
globally unique record ID and tag, inherit the exact native attachment record,
set `appearanceResourceName` to the private provider alias, and supply one
`visualTags` entry. Declare the actual native source using a standalone
string flat and optionally declare a display label. Append the record ID to
`SkinShaker.attachmentLookNames` (the same index for scopes and silencers).
Do not add cosmetic donors to loot pools. Example for a short_02 finish:

```yaml
Items.MyPack_CeramicScope:
  $base: Items.w_att_scope_short_02
  appearanceResourceName: my_pack_scope_short_02_ceramic
  visualTags: [ my_pack_ceramic ]
  iconPath: hyakume_default
Items.MyPack_CeramicScope.skinShakerSource: "Items.w_att_scope_short_02"
Items.MyPack_CeramicScope.skinShakerLabel: "Ceramic"
Items.MyPack_CeramicScope.skinShakerPack: "MyPack"
SkinShaker.attachmentLookNames:
  - !append-once n"Items.MyPack_CeramicScope"
```

For other models, use the verified stock icon in
`scope-icons.json` as a placeholder. The generator points each donor's
explicit iconPath at its appearance-specific alias and defines one icon per
private provider and tag (sharing it across quality tiers), for example:

```yaml
UIIcon.undefined_sss_private_short_02__sss_custom_matte_black_None__sss_custom_matte_black:
  $base: UIIcon.hyakume_default
```

This reuses the native atlas and part without extra textures. An author can
later replace the inherited record with actual custom atlas/part data.
The explicit item iconPath selects that alias before automatic resolution.
The alias follows the experimentally verified engine convention; SkinShaker
asks the native resolver for automatic fallback rather than constructing the string. The current runtime validates exact record, model,
tier, declared tag and catalogue membership; it no longer requires a
specific archive filename. The private provider is used when the explicit
donor is assembled. On the player's native scope, IronFixer continues to
use the actual mounted provider, structural Scope bindings and existing
mesh appearances. There is no fixed mesh hash or component-name allowlist.
It does not load the private app, replace the original item, inspect material
dependencies, or try to resolve competing packs. Pack authors must supply
matching named mesh looks on their intended surfaces; the runtime does not
police material roles or pack content. Additional scope-bound components may
participate if they share the mounted provider and expose the requested look.

In-place original restoration is best-effort: the resolver selects the
native provider's corresponding mesh look or default, if available.
Some native-static components (notably long_05 cap and the second sniper_03
cap occurrence) use default in the authored definition even when the native
provider tag names a different available look. Those can retain a different
colour after reset. Clear the cosmetic preference, then unequip/re-equip
to trigger fresh native reconstruction (a cached reattachment may not
suffice). This is a visual limitation, not an item or RNG state change.
SSS still generates custom housing/cap looks only; dormant native looks
on other surfaces can be selected by the generic native resolver.

### Save compatibility

The controlled short_02 experiment found that custom definitions merged into
the native app were selected randomly for 17 of 100 fixed seeds, even after
adding a unique visual tag and parentAppearance. Removing the custom
assembly made all 17 formerly custom scopes invisible across save/reload
and fresh weapon reconstruction; their item identities survived.
This is evidence that the resolved selection is retained, not proof of its
internal storage representation.

With the independent provider, 100/100 fixed-seed native scope assemblies
resolved to vanilla looks, all 17 previously custom seeds resolved to
vanilla, and the explicit SSS scope still resolved Matte Black.
See [the experiment record](../../docs/scope-resource-discovery.md).
This was a fresh generation test, **not** a repair of previously contaminated
saves. The private-provider build does not automatically repair old native
items with persisted missing appearances.

A saved SkinShaker cosmetic preference is separate from the native assembly.
It may remain when the pack is absent and can be reset or replaced. Stable
record IDs and look tags are preserved by the new build. Legacy imported
packs with native app patches remain an opt-in compatibility path, **not**
RNG-safe; rebuild them instead for ordinary play. Previous experimental
material-only packs are unsupported. No runtime recipe manifests or material
injection are required.


## Experimental gold silencers

Build a separate optional pack (start with the visually verified model):

```bash
make sss-muzzles-build GAME="$GAME"
make sss
```

The build stages to `res-packs/sss/build-muzzles/`, replacing generated files
on successful rebuild. Use `MUZZLE_MODELS=all` (or a comma-separated model list)
to exercise the other supported silencers; `MUZZLE_ARGS` forwards extra
generator options. `make sss` packages the available scope and muzzle builds
as separate date-versioned ZIPs in `dist/`; `make sss-muzzles` packages just
the muzzle ZIP. Install the muzzle ZIP as a replacement for the earlier
experimental muzzle pack. It includes the additive `attachmentLookNames` catalogue;
do not overlay two versions of the experimental archive. The current
runtime exposes its finishes through the fitted silencer SKIN picker.
The original weapon and attachment identities are preserved. No custom
item is required in inventory. The power_03 (CETUS) gold finish has also been verified in-game, including
the previously failing drawn-weapon preview case. A subsequent cold-load
silencer smoke test passed after adding native slot readiness checks. Full
model-by-model regression coverage, including power_04, remains outstanding.
Gold muzzle providers
also receive native UIIcon placeholder records that inherit their stock
icons. The power_02 key was verified using the native resolver.
