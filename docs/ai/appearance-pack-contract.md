# Appearance pack contract (pre-release)

## Discovery and eligibility

An installed mesh can advertise appearances not intended for the assembled
item. Night City Optics only declared `default` for the tested scope app,
while a reused mesh advertised vanilla finishes. Applying those finishes
recoloured a small part of the scope rather than producing an authored look.
Mesh capabilities are execution data, not a catalogue of selectable looks.

SkinShaker discovers weapon appearances from the registered provider factory
(`base/gameplay/factories/items/weapons/weapons_appearances.csv`), following
its actual alias-to-app relationship, not depot path conventions. Known
native item records supply the provider, entity and item type. Every named
definition in the corresponding appearance resource can become a precise
preview look. No archive-wide search, pack-specific prefix recognition,
manual component binding lists or pre-authored weapon donor records are
required. IronFixer continues to consume ordinary resolved component data.

## Weapon pack declaration

A pack can register a family or supply labels for existing provider
definitions. The source is an actual item record:

```yaml
SkinShaker.weaponFamilies:
  - !append-once "SkinShaker.Example.Grad"

SkinShaker.Example.Grad.source: "Items.Preset_Grad_Default"
SkinShaker.Example.Grad.skinShakerPack: "Example"
# Optional: use a different registered provider alias.
# SkinShaker.Example.Grad.provider: n"example_private_grad"
# Optional: limit this declaration to a subset of named appearances.
# SkinShaker.Example.Grad.appearances: [ n"neon1", n"neon2" ]
# Optional: display label for an individual definition.
# SkinShaker.Example.Grad.label.neon1: "Neon 1"
# Optional: authored UIIcon for a particular appearance (qualified or bare).
# SkinShaker.Example.Grad.iconPath.neon1: "example_grad_neon1"
```

A stock source defaults to its native family including iconic presets with
the same provider, entity and item type. A non-stock source defaults to
exact record compatibility. Set `.family: "exact"` to restrict a declaration
to its source. `.family: "native"` opts into the stock family relationship.
Absent an appearance list, all named definitions are included. Register
any additional provider in the weapon appearance factory; using a custom
depot path is fine. If a pack declares an already discovered native look,
its label and explicit icon can override that row without generating a second
donor. The pack name is copied onto the generated item as `skinShakerPack`.
Missing or empty declared pack names default to `PACK`; `native` is reserved
for automatically generated native choices. Pack names, labels and icons
have no effect on assembly or persistent choice identity.

At startup SkinShaker creates transient TweakDB preview donors using the
explicit appearance name and relevant tag group. Record identity is derived
from the family, provider and appearance, not discovered order or pack
name. The internal `SkinShaker.weaponLookNames` flat is generated output,
not an author-facing manifest. Donors are regenerated on every cold launch
before normal intervention starts. No item is granted to inventory.

## Native icons

The native automatic UIIcon convention remains supported without extra
item records. For example, the actual resolver returned
`UIIcon.weapon_Preset_Grad_Default_neon1__Neon` for the precise Grad neon1 donor:

```yaml
UIIcon.weapon_Preset_Grad_Default_neon1__Neon:
  $type: UIIcon
  atlasResourcePath: example\icons.inkatlas
  atlasPartName: neon1
```

The native resolver supplies the identifier from the actual item record
(including provider, explicit appearance and tags); SkinShaker does not
reconstruct this name. Ask the resolver for the generated donor's
`TranslateItemToIconTweak` to obtain the exact identifier for your look.
A resolvable identifier does not guarantee that its UIIcon record exists.

The same convention applies to attachments. A private Hyakume matte-black
donor resolved to
`UIIcon.undefined_sss_private_short_02__sss_custom_matte_black_None__sss_custom_matte_black`.
The engine-generated `undefined` prefix is not a special case in SkinShaker.
Register its UIIcon record if you have an actual appearance-specific image.
During authoring, SSS also uses the same native key with
`$base: UIIcon.hyakume_default` to inherit the stock atlas and part until
new icon artwork is available. The generator emits one alias per provider
and look, shared by item tiers. The experimental muzzle generator follows
the same convention.

Both catalogues use the same record resolver, with different priority for
pack and native donors:

1. For a pack donor, the standard explicit `iconPath` if valid. Weapon family
   declarations can supply it using `.iconPath.<appearance>`; attachment
   authors set the ordinary `iconPath` on their donor item directly.
2. The native appearance-specific UIIcon, if its record/atlas/part is valid.
3. For native records, the standard explicit `iconPath` if valid.
4. The cosmetic source record, using native-first priority, then the original
   inventory icon (or the picker's original-record thumbnail).

Generated weapon donors clear inherited `iconPath` unless one is authored
for the exact appearance. SSS generated attachment donors explicitly point
to their appearance-specific UIIcon alias (currently stock artwork). The
legacy imported attachments retain the stock path. To keep native and pack
art distinct, give the pack its own UIIcon key rather than replacing a stock
UIIcon record globally. The overlay setting hides covered native choices;
turning it off exposes those choices again without remapping a saved or
explicitly selected pack finish. Native attachment choices without an item
donor still share the original stock icon. No additional item record is
required.

The picker consumes TweakDBIDs directly. Inventory presentation APIs still
require strings, but the two paths use different conventions: the legacy
InventoryItemData.IconPath takes the unqualified icon name; the newer
UIInventoryItem.GetIconPath takes the fully qualified UIIcon record name.
Both adapters check that the full string identifies the same validated
TweakDBID before providing an override. Unknown/missing preferences and
unrepresentable names leave the native result intact. No item or texture
is spawned to resolve icons.

The resolver is independent of the player puppet, item spawning, inventory
manager and IronFixer. Missing resolver or session state safely falls back.
The tested weapons/attachments are gender independent.

## Attachment packs

Attachment registration supports an optional pack name:

```yaml
SkinShaker.attachmentLookNames:
  - !append-once n"Items.ExampleOpticCosmetic"
Items.ExampleOpticCosmetic.skinShakerSource: "Items.w_att_scope_short_02"
Items.ExampleOpticCosmetic.skinShakerLabel: "Example optic finish"
Items.ExampleOpticCosmetic.skinShakerPack: "Example"
```

The referenced cosmetic record and assets must be supplied by the author.
The actual source is the supported canonical native attachment or an exact
custom source. The donor declares one nonempty visual tag for its finish.
The optional `skinShakerPack` identifies the pack and is shown in the picker;
missing or empty names use `PACK`. SSS supplies `SSS` for generated scope and
muzzle records. Its appearance-specific icon records currently share stock
artwork. Pack-specific enablement is not implemented.

### Artwork-only native scope overlays

No attachment declaration or item record is needed for an icon overlay of
an audited native scope appearance. Register the UIIcon named
`UIIcon.SkinShaker_scope_<model>_<tag>`:

```yaml
UIIcon.SkinShaker_scope_short_02_military1:
  $type: gamedataUIIcon_Record
  atlasResourcePath: example\\icons.inkatlas
  atlasPartName: military1
```

This is a SkinShaker convention, not a reconstruction of engine-generated
item icon names. The shared resolver matches the existing synthetic native
choice against the physical family of the actual attachment, and validates
the resulting UIIcon. Both normal and legendary tiers share the same art.
There are no new appearance IDs, metadata flats or pack-prefix checks.

With Overlay packs over native enabled, the matching artwork is used by
both picker and inventory. With it disabled or no valid overlay UIIcon,
the native item icon is used instead. This does not affect a selected
custom item donor's authored icon, and no preference is changed when
installing/removing the artwork. Native choices retain their native label.

Private providers are recommended for custom appearances. In 100 seeded
scope trials, merging a custom definition into the stock provider gave 17
custom outcomes; all 17 lost their meshes when the definition was removed.
A separate private provider yielded 100 vanilla outcomes while an explicit
custom positive control still rendered. Do not expose custom-only
appearances to native RNG unless intentional.

## SCP migration

The native Grad and Katana definitions exist without the upstream SCP pack.
SCP added a genuinely distinct Kolac `scp_red` definition. The compact
optional registration preserves the Kolac selector and its existing
authored icon under the native appearance-specific UIIcon key (also declared
explicitly via `.iconPath.scp_red`), identifies the pack as `SCP`, but drops the former 2,234-record weapon
registration manifest and the shipped redundant donor declarations.
The archive patch remains in the package.

SCP scope artwork by gramersssss ([Weapon and Scope Skin Changer Plus](https://www.nexusmods.com/cyberpunk2077/mods/34227)) is independently packaged in the upstream
`SkinChangerPlus_ScopeThumbs.archive`. Supply this archive at
`res-packs/scp/archive/pc/mod/SkinChangerPlus_ScopeThumbs.archive` locally;
it is not committed to Git. The migration registers only 106 native scope
UIIcon overlays, shared across item tiers: 57 aliases of the original
in-game UIIcon records, and 49 direct associations to the original
SCP inventory atlas `skinchangerplus\scopethumbs\scope_icons.inkatlas`.
These are the old SCP donors' explicit iconPath associations, not the
separate rendered picker thumbnails. The ten `scopes_1.inkatlas` through
`scopes_10.inkatlas` resources are unused by SkinShaker; retain the
inventory atlas and its referenced XBM textures if pruning the archive.
The unsupported `short_06/neon3` choices are not
registered, and `long_06` has no upstream thumbnail mapping. Other native
choices remain available. No original cloned item records or SCP runtime
scripts are installed. Retain the original compiled archive assets for
the Kolac and thumbnail definitions. No legacy saved-ID migration is
promised during pre-release testing.

### Inventory icon delivery investigation (2026-12-23)

Read-only CET observations found NewUpdateIcon and UIInventoryItem.GetIconPath
paired in vendor, stash and backpack views, including filter changes. The
legacy UpdateIcon path is used by inventory overview and modification view,
with full weapon/attachment ItemIDs; wardrobe and crafting also invoked it
but their sampled IDs were empty. The newer Saratoga tile had a consistent
UIInventoryItem identity in the argument and controller before and after the
update, while the legacy GetItemID returned an empty ID. Keep both existing
presentation adapters rather than assuming a single getter serves all views.

The Krausser Saratoga cosmetic resolved correctly to UIIcon hash 0x67443923
(length 52). However the backpack load callback received the unqualified name
(hash 0x242AF7F4, length 45), reported AtlasResourceNotFound and hid the missing
image. A temporary exact-instance getter override returning the fully
qualified UIIcon name produced Success (0), visible true, and the user
confirmed that the icon rendered. The legacy unqualified format was verified
in earlier inventory testing; keep it unchanged. The production getter now
requests the qualified form from the same resolver for weapons and attachments.
No new hooks, image requests, cache or timers. An invalid selected variant
returns before obtaining the native resolver. Integrated regression testing in
the game is still required.
