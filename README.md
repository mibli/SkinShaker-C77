# Skin Shaker

> THIS MOD IS UNRELEASED!!
>
> Compatibility to previous versions is not guaranteed.
> Use with that in mind, things might break.

Weapon and Attachment Skinning Mod, created from need to skin
attachments, and evolved into entire weapon skinning platform.

The idea is based on SkinChanger and SkinChangerPlus, which already
provide most of the functionality this mod provides, but they modify
Your weapons.

This mod tries to accomplish skinning of those weapons without
affecting the in-game inventory records.

## Layout / installation

- `runtime/`: the actual mod, you can just zip it, eventually
  it should be compatible with all recent game versions.
- `packs/`: optional Skin Packs exercising available possibilities of skinning,
  supported by this mod.

## Requirements:

* Cyber Engine Tweaks
* REDscript
* Codeware
* TweakXL
* ArchiveXL
* (optional) Mod Settings

## CET command interface

```lua
-- list weapon appearances for weapon on slot 1
GetMod("SkinShaker").weapon_looks(0))
-- apply appearance for weapon on slot 1
GetMod("SkinShaker").weapon_skin(0, "native:103789420054")
-- list appearances for scope on slot 1 weapon
GetMod("SkinShaker").scope_looks(0))
-- apply appearance for scope on slot 1 weapon
GetMod("SkinShaker").scope_skin(0, "native:attachment:military1")
-- list appearances for muzzle on slot 1 weapon
GetMod("SkinShaker").muzzle_looks(0))
-- apply appearance for muzzle on slot 1 weapon
GetMod("SkinShaker").muzzle_skin(0, "Items.SSS_w_silencer_02__sss_custom_pimp")
-- use "original" to remove the skin
GetMod("SkinShaker").weapon_skin(0, "original")
```

## Packs

### SCP - Skin Changer Plus pack

Includes coloured icons for appearances of scopes
that are already available in the game. All credits
go to the original mod author!

```bash
make scp
```

### SSS - Skin Shaker Scopes

Provides Matte Black appearances for scopes

```sh
make sss GAME="/path/to/Cyberpunk 2077"
```

### SSM - Skin Shaker Muzzles

Exercise on skinning Muzzle attachments

```sh
make sss GAME="/path/to/Cyberpunk 2077"
```

## Debugging

If you encounter any bugs, enable debug mode in configuration
and send us logs! Describe what you did and what you were expecting.
I read github issues. Sometimes!

If You don't have Mod Settings installed, no worries, You can use
a command to send us the debug :D

Diagnostics:
```lua
print(GetMod("SkinShaker").debug_mode(true, "ironfixer", "assembly", "refresh"))
print(GetMod("SkinShaker").weapon_reconstruction_debug())
print(GetMod("SkinShaker").weapon_saved_finish_status())
```

## Appearance pack registration

Weapon packs append compact family declarations to
`SkinShaker.weaponFamilies`; attachment packs continue to register explicit
donors under `SkinShaker.attachmentLookNames`. Weapon donor records are
generated at runtime from provider definitions rather than shipped by packs.
See [appearance pack contract](docs/appearance-pack-contract.md).
Neither catalogue selection nor IronFixer requires a pack-specific
record-name prefix. Update the optional SCP pack together with the runtime.

## Versioning & Building Approach

### Versioning
- **Development builds:** `dYYYY.MM.DD.N` (e.g., `d2026.12.24.1`), where `N` is the commit number
  for that date. During development cycles, internal library headers, pack schemas, and CET
  interfaces may change without backwards compatibility.
- **Public Releases:** Standard Semantic Versioning (`MAJOR.MINOR.PATCH`, e.g., `1.0.0`) once
  published on Nexus Mods, accompanied by migration notes and documented public APIs.

### Build Environment & CI
- **Linux-First Workflow:** The project is proudly built and versioned locally in a Linux
  environment using `CMake`, `Make`, and standard POSIX shell tooling, cross-compiling the target
  Windows `.dll` binaries for Cyberpunk 2077
- **Pull-Request Release Gate:** CI builds are intentionally restricted to pull requests to ensure
  clean, environment-independent builds for releases without redundant CI runs on every development
  push.
