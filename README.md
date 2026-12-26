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

## Native C++ rewrite — record views

The C++ scaffold is separate from the existing Lua and REDscript runtime.
`IronFixer` is a static library with its public interface in
`native/ironfixer/include/ironfixer/`; `SkinShaker` is the RED4ext DLL and links
against it. The temporary, read-only record view probe runs once at RED4ext's
Running game-state entry. It does not modify weapons, TweakDB, or legacy
runtime features.

### Build on Linux

For the experimental native Meson build, see [Meson development](docs/meson.md).
The existing CMake/Make workflow remains available while Meson is validated.

Install CMake (3.25+), Ninja, LLVM (clang-cl, lld-link, llvm-lib, llvm-rc,
llvm-mt, clang-format and clang-tidy), Git, zip and xwin. Use matching LLVM
tool versions where possible. After reviewing Microsoft's license terms,
prepare the Windows SDK and Microsoft C++ runtime with xwin's default layout:

```sh
xwin --cache-dir .tools/xwin-cache --arch x86_64 splat --output .tools/xwin
make native
make check-cpp
make lint-cpp
make native-package
```

The native build uses the Microsoft x64 C++ ABI, not MinGW. The upstream
RED4ext.SDK revision with Cyberpunk 2.51 support (after 1.1.0) and spdlog 1.17.0
are pinned by commit in CMake. The first configuration fetches their sources;
an existing checkout can be supplied via
`CMAKE_ARGS="-DFETCHCONTENT_SOURCE_DIR_RED4EXT_SDK=/absolute/path/to/RED4ext.SDK"`.
Set `XWIN_ROOT` to an absolute path if using a shared SDK (e.g. in `.env.mk`).
The default build type is Release; use a separate `NATIVE_BUILD_DIR` when
changing toolchains. For a Debug build, include the debug CRT when running
xwin (`--include-debug-runtime`). `make format-cpp` formats native sources in-place.
Existing `make check`, `make lint` and `make format` include C++.
For host-only compilation of the engine-independent library:

```sh
cmake -S . -B build/host -G Ninja -DSKIN_SHAKER_BUILD_PLUGIN=OFF
cmake --build build/host --target IronFixer
```

### In-game smoke check

Extract `dist/SkinShaker.zip` (or `dist/SkinShaker-native.zip` from
`make native-package`) into the game directory with a compatible RED4ext
installation for Cyberpunk 2.51. Launch the game to the main menu and check:

```text
red4ext/plugins/SkinShaker/SkinShaker.log
```

The expected first line (with a session-specific timestamp) is:

```text
[17:42:01.023] [lifecycle] [info] SkinShaker native initialized; record view probe enabled.
```

We use a private, statically linked spdlog instance with one worker, a bounded
8192-entry queue (overwrite oldest when full), and a rotating file sink (5 MiB,
three backups; rotate on open). Named module loggers support independent severity
levels, and warn/error messages remain visible when debug is disabled.
RED4ext's own logger is used only if native initialization or teardown fails.

The sink opens during plugin load; regular logging and flushes are asynchronous.
On explicit RED4ext unload, the worker drains the queue and joins.

The `[ironfixer]` log entries report typed results for three reference Grad
records from E01 in `docs/ai/weapon-appearance-evidence.md`. The smoke check
uses `WeaponRecordView`, `SlotRecordView` and `PartCandidateView`, not a separate
diagnostic data model. These main-thread views retain a strong SDK handle only
for the selected record, and their read methods invoke the confirmed runtime
2.51 getters on demand. The SDK's native arrays own the returned weak handles
and are traversed directly without constructing a second array of views.
SDK handles, arrays and strings (including their destruction) remain on the
verified engine thread. Missing getters, failed calls and expired weak handles
are reported separately from successful null item handles or empty arrays.

The smoke check deliberately reads every previously confirmed field, including
the attachment slot's technical `EntitySlotName()`, candidate `ItemHandle()`
and raw `Weight()` (no stat modifiers). Each candidate has one log line.
Expect slot counts 5/0, 5/7, 5/6 (base/preset) and 560 candidate entries for
the previously tested installation. A completed marker indicates traversal
ran to completion, not that every read succeeded. No save or equipped weapon
is required. Restore the previous DLL to undo the smoke check.
