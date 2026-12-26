# Meson development (experimental)

Meson 1.3+, Ninja, Git and the existing LLVM / xwin tooling are required.
Make and CMake are retained until the Meson build is verified.

## Configure once, build from anywhere

On Linux, build the SDK-independent library and host tests:

```sh
meson setup build/meson-host -Dbuild_tests=true
meson compile -C build/meson-host
meson test -C build/meson-host --print-errorlogs
```

With a local xwin splat in `.tools/xwin`, configure the Windows DLL:

```sh
meson setup build/meson-windows --cross-file meson/windows-msvc.ini
meson compile -C build/meson-windows native
meson compile -C build/meson-windows native-package
```

The dependency revisions are the same as in CMake. Meson downloads them
into `subprojects/` on the first configuration that requires them.
The Windows file uses the release CRT from xwin. Change the build directory
when changing cross toolchains.

To use the existing AI container mounts, once Meson and Ninja are installed
inside the container, use these machine files instead:

```sh
meson setup build/meson-host --native-file meson/container.ini -Dbuild_tests=true
meson setup build/meson-windows \
  --cross-file meson/windows-msvc.ini \
  --cross-file meson/container-xwin.ini \
  --native-file meson/container.ini
```

Both configurations share the read-only, precompiled REDscript dependency
bundle. The native file selects the 0.5.32 lint CLI and current format CLI;
adjust those executable paths if your cached filenames differ. For a local
setup, Meson searches `.tools/bin` and PATH, or reads executable paths from a
user-supplied native file.

## Validation

```sh
meson compile -C build/meson-host lint-reds check-reds
meson compile -C build/meson-host lint-cpp-tests
meson compile -C build/meson-windows lint check
meson compile -C build/meson-windows format
```

The `lint-{python,lua,reds,cpp}`, `check-*`, `format-*`, and
`fix-python{,-unsafe}` targets mirror the existing commands. C++ lint uses
the compilation database for the selected build; DLL analysis requires the
Windows build. The host test target is deliberately separate.

Set the dependency bundle path once per build directory, if needed:

```sh
meson configure build/meson-host \
  -Dredscript_baseline=/absolute/path/to/skinshaker-deps-0.5.32.redscripts
```

Lint never regenerates the bundle and reports both stdout and stderr. To
refresh the cache **on the host**, where the installed Codeware and TweakXL
scripts are available, configure the local build:

```sh
meson configure build/meson-host -Dgame_dir="/path/to/Cyberpunk 2077"
meson compile -C build/meson-host dependency-cache
```

Use a writable output on the host. The game-cache-only container mount is
not sufficient to generate the dependency bundle.

## Packages

```sh
meson compile -C build/meson-windows native-package runtime
meson compile -C build/meson-host scp
meson compile -C build/meson-host sss
meson compile -C build/meson-host ssm
```

The DLL-only archives are in `build/meson-windows/native/skinshaker/`.
Like the current Make runtime target, they contain the native plugin and its
licenses, not the legacy Lua/REDscript runtime. Packs are written under
`build/meson-host/packs/`. SSS and SSM require `game_dir` and WolvenKit;
they regenerate when explicitly requested. SSM remains experimental
(the existing Make target is marked broken). No install step or package
target modifies the game installation.
