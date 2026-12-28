# SkinShaker attachment packs

| Pack | Content | Build and zip |
| --- | --- | --- |
| SSS | Matte Black scope housings and matching caps | `make dist/SkinShaker-SSS.zip GAME_DIR="$GAME"` |
| SSM | Experimental gold finishes for silencers `power_02`–`power_04` | `make ssm GAME_DIR="$GAME"` |
| SCP | Prebuilt SkinChangerPlus scope thumbnails and tweaks | `make scp` |

`make sss GAME_DIR="$GAME"` builds both generated packs. Set `GAME` to your
Cyberpunk 2077 directory. The generators need Python 3.10+, PyYAML, WolvenKit CLI
(`WOLVENKIT` overrides its path), and matching game assets. Each writes an
install tree to its own `build/` directory. Install the pack with SkinShaker,
TweakXL, and ArchiveXL. Replace older versions of the same pack when upgrading.

Run either generator directly to choose models, use WolvenKit JSON exports
instead of extracting (`--exports`), or generate JSON and install config without
compiling (`--generate-only`):

```sh
python3 packs/ssm/generate.py --game "$GAME" --models power_03
python3 packs/sss/generate.py --game "$GAME" --models short_01 --inspect
```

The scope inspection prints layer indices and candidate housing materials.
`--report` saves the inspection as JSON. `--skip-unsupported` permits a partial
scope pack; the omitted models will also be absent from its catalogue.

## Authoring finishes

Both packs use the same `presets.yaml` format:

- `models`: `all` or a list of supported model names. `--models` takes precedence.
- `materials`: reusable `color` (`#RRGGBB`), `roughness`, and `metalness` values.
  Roughness and metalness are in `0..1`.
- `presets`: named finishes with a `material`, optional `label`, and optional
  `layers` (`auto` or a list of zero-based indices). Keep preset keys stable:
  they form part of the visual tags and cosmetic record IDs.
- `model_layers`: default layer selection by model. Rename `scope_layers`
  to `model_layers` in older custom scope YAML. `auto` selects opaque metal
  and plastic layers by template path.
- `overrides`: per-model, per-preset material or layer settings. Use
  `layer_materials` to map individual layer indices to named materials.

## Generator layout

`packlib/` owns presets, WolvenKit extraction and compilation, resource
documents, multilayer recoloring, and the shared attachment output format.
Each pack owns its native model discovery and material layout: SSS handles
housing and cap meshes; SSM detaches eligible preloaded materials and keeps
native assignments that depend on embedded masks or normals.

Both generators register private `.app` providers in an additive ArchiveXL
factory, patch only stock meshes, and add cosmetic item records to
`SkinShaker.attachmentLookNames`. Cosmetic records inherit their exact native
item, reference the private factory alias, and declare a single visual tag and
a `skinShakerSource` flat. The private `.app` keeps custom definitions out of the
stock appearance pool. Both inherit stock icons through an icon record per
provider and finish. For prior investigation, see the
[scope](../docs/ai/scope-resource-discovery.md) and
[muzzle](../docs/ai/muzzle-resource-discovery.md) notes.
