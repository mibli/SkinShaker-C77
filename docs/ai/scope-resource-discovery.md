# Phase 10 — SSS native material and resource reuse discovery

## Starting evidence (2026-12-22)

Phase 9.1 live Liberty/short_02: exact native Neon 1 scope
7688790717048405197, seed 100063352, world entity 10108486 and inventory
entity 10108487. Both colour-bearing mesh resources 14019526922557570611
and 1108159667608352474 changed from neon_1 to neon_2 while provider
6275425201187524435/neon1 remained unchanged. SSS matte black changed only
the first mesh and restored the secondary to neon_1. Explicit original
restoration returned the entire scope-filtered snapshot, in both contexts,
to the initial observation line for line. No entity reconstruction was
observed. Full body and other scope families were not part of this test.

Historical original two-finish SCP scope archive had 358 .mltemplate
resources (5,497 KiB compressed payload, about 95% of the measured archive
payload); this is not a measurement of the current deduplicated SSS pack.

## Existing generator and candidate reductions

The current generator's `housing_component` selects a single file by filename.
The existing pack-wide content hash deduplicates identical generated
resources, but `recolor_setup` still clones templates for each combination of
source template, existing selection of colorScale/roughLevelsOut/
metalLevelsOut, and desired finish. This is safe but potentially redundant:
the original selectors can differ even when the requested output is the same.

An alternative is one private template per source template and target finish,
choosing deterministic existing palette selector names (or verified new names)
and pointing each custom layer at those names. Preserve all remaining native
template properties. Do not modify the original template or share a mutable
template with native appearances. Exact existing native palette tuples could
eliminate even the private clone for some layers; no approximate colour
substitution is authorized by this audit.

## YAML capability boundaries

* [ArchiveXL resource patching](https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/core-mods-explained/archivexl/archivexl-resource-patching)
  documents patch mesh resources referencing original game meshes. We already
  use mesh-only patches; leave native .app selection untouched.
* [Resource linking](https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/core-mods-explained/archivexl/archivexl-resource-linking)
  can alias paths to the same resource. It does not create different numeric
  palette entries. Use native direct references rather than duplicate bytes
  wherever they already supply the required data.
* [Resource copies](https://github.com/CDPR-Modding-Documentation/Cyberpunk-Modding-Docs/blob/main/for-mod-creators-theory/core-mods-explained/archivexl/archivexl-resource-copies.md)
  documents independent in-memory copies. The guide focuses on mesh/morph
  blobs; whether .mltemplate copy and pre-material-consumption modification
  work with the installed ArchiveXL version is unverified. A copy declaration
  by itself does not apply colour values. It is not a production proposal.
* [Multilayer material properties](https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/materials/configuring-materials/multilayered-material-properties)
  explains that .mlsetup selects named entries in .mltemplate. No documented
  arbitrary YAML scalar/array edit for these resources was established by
  this search. TweakDB YAML is not by itself a CR2W template editor.

## Read-only experiment

From repository root, against the user's own game files:

```bash
python3 tools/inspect-scope-template-reuse.py \
  --game "/mdata/SteamLibrary/steamapps/common/Cyberpunk 2077" \
  --models short_02
```

Omit `--models short_02` to cover all 16 models; pass `--cli` if needed.
The command uses the existing extraction cache and writes
`dist/scope-template-reuse-audit.json`. It does not generate a binary
archive, modify installed files, or change the runtime. The report contains
paths, names, scalar data and inferred capabilities, not copied raw resources.

The audit joins exact source .app component names and mesh paths across
native definitions, records named mesh appearances, and walks the default
chunkMaterials -> material -> directly referenced multilayer setup -> template
chain for native-varying meshes and the old primary mesh. Non-varying details
remain listed, but their materials are not walked. Secondary layer suggestions
are explicitly heuristic; primary layer index selections are not propagated
to them. Inherited setups, ambiguous refs, unavailable native defaults, and
extraction failures need additional discovery; the report does not imply
all materials are covered.

For configured primary layers, the summary counts observed source/selection/
finish groups versus source/finish groups and exact native palette matches.
These are group counts, not measured output file counts or compressed sizes.
Exact matches use the same normalized RGB and output range endpoints as
the current generator (1e-6 absolute float tolerance), not matching labels.
An exact named tuple is still subject to in-game rendering validation.
Synthetic tests verify selection differences, secondary mesh discovery,
native palette comparison and exclusion of default-only mesh material walks.

No production SSS or SkinShaker changes in this discovery step. Next:
measure the real report, choose a representative template, verify direct
native reuse or canonical private selectors on two short_02 surfaces, then
benchmark resource counts and actual archive sizes.

## Full-model discovery and auxiliary meshes (2026-12-22)

User report completed all 16 models, 117 mesh resources, no unresolved
source component references or mesh-level errors. 24 resources have an
authored native-varying mesh appearance (16 primary and eight secondary).
All eight secondary meshes share the exact directly referenced default
multilayer setup path of their respective primary. Configured primary
layer observations comprise 160 source/selection/finish groups and 24
canonical source/finish groups (85% reduction in group count, not measured
binary size). None of the 24 groups has an exact native numeric palette
tuple for the configured finish.

The other 93 resources comprise 42 decal-named, 29 indicator-named,
15 shadow-named and seven other meshes (filename categories only).
Every decal and indicator has only default exposed. Fourteen shadow
meshes also expose only default. Three native-static meshes expose
additional looks despite the source .app using default across all
reported native appearances:

* long_05 cap: 2159338207943751866, seven exposed finishes.
* short_06 shadow: 16731390419434827564, default/neon1/neon2/neon3.
* short_06 shard: 14887274667267731054, default/neon3.

Native-static does not establish shader opacity or visual purpose.
The Phase 9.1 live capability resolver could select an unused native
look on these meshes if the provider/binding matches; no observed
in-game mutation is asserted. Do not equate available material names
with authored component eligibility. Do not ship extra custom looks
for auxiliary geometry based only on name availability.

Use the optional read-only auxiliary audit for representative models:
```bash
python3 tools/inspect-scope-template-reuse.py \
  --game "/mdata/SteamLibrary/steamapps/common/Cyberpunk 2077" \
  --models short_06,long_05,short_02 --inspect-auxiliary \
  --output dist/scope-auxiliary-audit.json
```
For native-static meshes it adds per-appearance chunk material lists,
material instance base/shader references, named parameter observations,
and separate compiled component appearance observations where available.
The material-chain audit is bounded and labels unresolved references;
it does not determine rendered opacity, GPU pass or layer visibility
from filenames. No game or pack writes (only extraction cache/report).
Use this to distinguish truly invariant shadow/cap/optics materials from
dormant alternate material definitions before revisiting selection policy.

## Controlled RNG and persistence experiments (2026-12-22)

Same short_02 stock record, fixed seed series `1500000000 + i * 7919`
for i=1..100. Install/swap on a disposable drawn Liberty; verify the exact
owned and mounted ItemID hash and read the assembled Scope anchor plus
primary component origin/mesh appearance. Intervention disabled during
native sampling; the experiment used a bounded 250 ms callback/retry,
not production polling. TransactionSystem.GetItemAppearance returned None
for the generated items and was not a useful selection detector.

| Configuration | Native samples | Custom native selections | Explicit custom positive control |
|---|---:|---:|---|
| Custom definition merged into vanilla app | 99 (index 8 unavailable) | 17 | — |
| Unique custom visualTags | 100 | 17 | custom |
| Unique parentAppearance + custom visualTags | 100 | 17 | custom |
| Independent private provider, no native app patch | 100 | 0 | custom |

The 17 custom seeds in the native-patch experiment had indices
12, 13, 16, 22, 24, 34, 37, 45, 48, 50, 52, 61, 74, 86, 87, 88, 94.
Repeated tagged and parent experiments yielded exactly the same custom
indices; the old-save repetition did not change this result.

After save/restart with the native custom app patch removed, 99/99
previously observed items survived. All 82 vanilla items rendered their
original resolved finish, while 17/17 formerly custom items had no scope
mesh or anchor (even after reconstructing the equipped weapon and save/reload).
The mounted attachment identity remained correct. This demonstrates retained
selection across saves, not whether the engine serializes a tag, index, cache
entry or another representation. No destructive item substitution or save
cleanup was tested.

### Private-provider success

Clone the default assembly into a separate app containing only the custom
definition; keep its native parent value and set the matching visual tag.
Register a separate part appearance factory (copy the native C2dArray schema
and the scope's shared flag, with only private alias/path rows).
Override appearanceResourceName on the explicit cosmetic record, never
the original scope or preset. Continue patching only mesh looks.

Distribution with the merged app (100 samples, including index 8):
default 15, military1 15, military2 9, neon1 10, neon2 11, pimp1 14,
pimp2 9, custom 17.
Private-provider distribution (100 observed, no failures or missing):
default 14, military1 15, military2 9, neon1 17, neon2 16, pimp1 17,
pimp2 12. All 17 previously custom seed indices now yielded vanilla looks
(default 3, military1 5, neon1 3, neon2 3, pimp1 1, pimp2 2).
Other seed-to-look mappings also changed; the pool affects selection.

Explicit SSS positive control seed 1500990000, hash 12909474002057861120:
anchor, component origin and mesh appearance all sss_custom_matte_black.
User reported IronFixer resolving the look after re-enabling intervention.
This confirms the tested isolated provider and native mesh application
path; it does not demonstrate generic multi-provider conflict resolution or
recovery of an already contaminated save.

## Production implementation, phase 10

* Reuse canonical private selectors for identical source template/output
  finishes while preserving all other template data, original native
  resources, unselected layers and mask references.
* Recolour the main housing and proven caps sharing the same directly
  referenced native multilayer setup. Include long_05's native-static cap;
  exclude decals, indicators, shadows and shards. Audit showed 25 eligible
  mesh resources, with sniper_03 cap used by two named components. Both
  occurrences need the private finish; they have different original
  restoration rules.
* Compile one private app per model/finish and a unique additive factory.
  No original app is patched. Only explicit cosmetic record aliases point to
  the new providers. Standardize the author contract, not a shared global
  provider namespace.
* Use the owned item instance and exact catalogue record/model/tier/tag to
  select a preference. Initially, the Phase 10 runtime included an audited
  housing/cap hash and name table to preserve exact authored restoration.
  This was superseded by Phase 10.1 below.
* Game-independent tests exercise canonical sharing, private factory schema
  and rows, compiled/authored component updates, unchanged details, exact
  cosmetic IDs, tier validation, native restore and event-only operation.
  Actual all-model WolvenKit compilation, archive size, render validation,
  and cold-load/reset behavior remain in-game acceptance work.

## Phase 10.1 — capability-driven application, not a pack-specific policy

The offline generator keeps its audited housing/cap selection, private
providers and canonical shared templates. IronFixer no longer includes the
stock surface table or its generation tool. It discovers meshes by the
actual mounted Scope anchor, matching provider resource identity and
definition tag, Scope skinning/parent binding, the mesh appearance property,
and the live mesh appearance catalogue. No fixed mesh hash or per-component
name is read or compared in the application path. Runtime provider resource
hash comparison remains relative to the live anchor, not an allowlist.
The picker still validates the original item instance, model, tier and
cosmetic record independently of this visual resolution.

SSS excludes decals, indicators, shadows and shards from its custom pack
offline. Other packs may expose their own appearances on those components;
the resolver is deliberately not their validator. Dormant native alternate
looks on such surfaces may also be selected by the generic native resolver.
A present named finish is applied; if absent, the provider's corresponding
native mesh look (including established tag aliases) or default is used.
If neither exists, no speculative appearance is chosen.

**Accepted restoration limitation:** when the provider tag differs from a
component's authored mesh look even though the mesh exposes the matching
native variant, in-place reset may infer that variant rather than the
authored default. This includes long_05's static cap and the second sniper_03
cap occurrence. Clear the cosmetic preference and let the engine perform
a fresh native weapon reconstruction (e.g. unequip/re-equip when that
actually rebuilds rather than reattaches a cached entity). No inventory
identity, RNG selection, or attachment data is changed by the operation.
No additional component baseline state, hashes/name exceptions, dependency
loads, component injections or polling are introduced.

Regression coverage uses synthetic arbitrary and same-named meshes,
unusable mesh hash representations, matching and mismatched provider
origins/bindings, native aliases, default fallback and the intentionally
approximate in-place restoration cases. The original audits remain
available as offline generator evidence, not runtime requirements.

## Production acceptance — private providers and live capabilities

2026-12-22, user-supplied consolidated RNG/component captures
(`Pasted text(20261222-191032).txt`). Phase 10.1 runtime and rebuilt
private-provider SSS pack, using the then-current #101010 colour,
roughness 0.85, metalness 0.15.

* All 100 fixed-seed native Hyakumes observed; no swap failures, missing
  samples, unexpected native providers or primary/cap visual issues.
  All 100 used native provider 6275425201187524435 and both primary and cap
  mesh appearances matched the native definition's expected mesh alias.
  Distribution exactly repeated the prior private-provider experiment:
  default 14, military1 15, military2 9, neon1 17, neon2 16, pimp1 17,
  pimp2 12. All 17 previously custom seeds resolved to vanilla again.
* Explicit SSS control seed 1500990000, hash 12909474002057861120:
  observed provider 2922793786471658629 (expected private path);
  Scope anchor, primary and cap all sss_custom_matte_black. Positive
  control passed.
* User reported the rebuilt pack approximately 400 KB and the inspected
  scopes visually good. This size is user-reported, not a local measurement,
  and is not directly comparable to the historical compressed template
  payload figure.

Representative before/skin/restore/reconstruct comparisons:

| Model | Context observed | Custom mesh occurrences | Native comparison |
|---|---|---:|---|
| short_02 | World and inventory | 2 | Exact appearance restoration |
| long_05 | World and inventory | 2 | In-place cap inferred military1 rather than authored default |
| short_06 | Inventory only | 2 | Shadow inferred native neon1 rather than authored default |
| sniper_03 | World and inventory | 3 (two distinct mesh resources) | Second cap inferred pimp2 rather than authored default |

Across each examined same-item capture sequence the fitted scope hash,
seed, weapon hash, provider, anchor and component name/mesh identities
remained unchanged. No non-target mesh exposed or received the custom tag.
Short_06's world capture still contained long_05, so only inventory
evidence supports the short_06 result. Its shadow occurrence
w_att__scope_short_06_7410 did change from default to native neon1 under
the generic fallback while applying Matte Black, despite no custom look
being available; it remained neon1 on in-place reset. This is within the
accepted capability-based ambiguity, not evidence that the generator
patched the shadow.

The subsequent inventory copy reconstruction created new entity IDs for
all four models and matched every original scope mesh appearance, including
the long_05 cap, short_06 shadow and second sniper_03 cap. The world entity
IDs were unchanged in the comparable captures: long_05 and sniper_03 still
showed inferred cap colours after the nominal reconstruction action.
A cached world attachment is therefore not sufficient to guarantee exact
recovery. Actual fresh world reconstruction remains to be demonstrated.
No special-case runtime fixes are introduced.

### Material tuning

Following the above acceptance, the default matte black base colour was
changed to #000000 without changing roughness (0.85), metalness (0.15),
layer coverage, private providers or cosmetic IDs. Tests verify the
generated palette contains [0,0,0]; the black-hole appearance seen in older
experiments has not been tested with this exact new material. A new
in-game lighting and material check is required, not a new provider design.

### Next discovery

PowerModule is already part of the exact-instance attachment preview
reconciliation. Before supporting muzzle/silencer finishes, audit the
actual mounted muzzle provider, anchor/binding structure, native variants
and direct material setups, using read-only observations. Scope's
structural recognition must not be copied blindly: muzzle binding can
differ or overlap barrel geometry. Reuse the private-provider and offline
material strategy only where evidence supports it.
