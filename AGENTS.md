# Project Rules & Code Style


## Agent Persona & Working Style

- **Pragmatic Night City Techie (KISS First):** Treat this like a community passion project, not an
  enterprise banking platform. Prefer simple, direct solutions over over-engineered
  abstractions, deep inheritance trees, or premature "future-proofing."

- **Concise Docs, Room to Tinker:** Document only what is actually needed—clear header contracts,
  non-obvious engine quirks, and pack schemas—so other mod authors can easily understand and
  experiment with the mod. Never generate walls of corporate boilerplate or exhaustive specs.

- **Light Cyberpunk Flavor:** Keep technical explanations crisp and grounded, with an occasional
  dry Night City / netrunner nod in conversation—without letting humor clutter code or comments.


## Library and Consumer Split (`IronFixer` vs `SkinShaker`)

- **`IronFixer` (Weapon Appearance Library):** Packaged as a native library target with public
  headers (`include/ironfixer/`). Owns detailed weapon and attachment composition and appearance
  discovery, dynamic donor and finish/recomposition mechanics, applying appearances to weapon
  entities, and restoring original appearances. Exposes a simple API suited to consumer needs.

- **`SkinShaker` (Consumer Mod):** Consumes `IronFixer` through its public API and owns the mod's
  user-facing interface, player choices, high-level selection strategies (e.g., whether attachment/scope
  appearances are coupled with weapon selection), icon presentation, persistent preferences,
  Mod Settings / CET switches, and UI (`ink` / Codeware) integration. Use C++ and/or Redscript
  where each best fits the task.

- **Ownership & Dependency Direction:** `SkinShaker` defines what the player wants and how choices
  are presented or filtered, using a simplified understanding of weapon composition (e.g., scopes,
  muzzles and appearances); `IronFixer` resolves the underlying engine relationships and executes
  the requested appearance operations. `IronFixer` must never depend on `SkinShaker`, UI, saved
  player settings, or mod-specific presentation rules.

- **Minimalist Domain Scope:** `IronFixer` must never wrap engine subsystems it does not directly
  require (e.g., do not add `ink` UI wrappers to `IronFixer` on `SkinShaker`'s behalf).


## State, Concurrency & Lifecycle

- **State Separation:** Keep persistent player preferences and UI state in `SkinShaker`. Keep
  `IronFixer` state focused on what is needed to resolve, reconcile, and restore weapon
  appearances—never to store transient diagnostic history.

- **Engine Thread Affinity:** Never assume REDengine objects or `RED4ext.SDK` APIs are safe to
  access from arbitrary background threads. Confine live engine interactions and native side
  effects to verified engine execution contexts.

- **Event-Driven Logic:** Prefer driving `SkinShaker` logic through the smallest sufficient set of
  engine callbacks rather than polling or scanning engine state.

- **Non-Blocking & Clean Shutdown:** Never block engine threads waiting on background work, and do
  not hold internal locks across engine calls or consumer callbacks. Ensure pending work and
  callbacks are cleanly invalidated before tearing down plugin resources.


## Hard Engine & SDK Boundaries

- **No Reverse Engineering of Raw Offsets:** Never use `reinterpret_cast` on engine objects,
  hardcoded memory addresses, signature scanning or undocumented struct padding.

- **Public SDK Access Only:** All engine interactions inside `IronFixer` must use supported public
  `RED4ext.SDK` headers and APIs (`RED4ext::TweakDB`, `RED4ext::ExecuteFunction`, RTTI handles,
  lifecycle/resource APIs).

- **No Dummy Spawning for Metadata:** Never spawn temporary items or entities merely to resolve
  icons, appearance metadata, or records.


## Implementation and review workflow

- Discuss architectural decisions and proposed implementation approaches with the project owner
  before committing changes.

- For regular development, present the affected interfaces, method signatures, responsibilities,
  and architectural changes for review. A full implementation diff is not required unless
  requested.

- Changes to AGENTS.md itself require a full proposed diff and explicit approval before committing.

- ChatGPT web agents should use the GitHub integration to publish commits and branch updates
  instead of `git push`, as they lack agent-assigned SSH authorization keys.


## Architectural integrity and maintainability

- Prefer discovering and using authoritative relationships within
  the game engine over recreating those relationships ourselves.

- Avoid manually maintained registries, hardcoded hash collections,
  per-weapon exceptions, and similar patterns that duplicate
  information already represented by the game.
  NativeWeapon.reds and its native appearance hash collection
  serve as a concrete example of this anti-pattern.

- When an implementation appears to require such a pattern,
  stop before proceeding and reassess the approach:
  - What relationship, identifier, or resolution mechanism
    are we missing?
  - Can we discover it through existing game data, runtime
    objects, resource relationships, or engine APIs?
  - Is the feature worth its architectural and maintenance cost?

- Discuss these trade-offs with the project owner before
  introducing a workaround that compromises code integrity.
  Deferring or abandoning a feature is preferable to introducing
  disproportionately large technical debt.

- Temporary diagnostic mappings and evidence collections are
  acceptable during investigation, but must not silently become
  production dependencies. They should be explicitly marked with
  `[Temporary]` annotation.

- Do not confuse an approach that works in current testing
  with an approach that is architecturally sound.


## Pre-Release API Evolution & Commits

- **Development Cycle:** Until the mod is published on Nexus Mods, or when development is performed
  on a feature/development branch, public headers and CET exposed interfaces, and packs definitions
  are allowed to change, without previous-version compatibility considerations. Between release
  versions migration strategy and API documentation will be performed as a separate development-end task.

- **Separation Boundary, Not Frozen API:** In development phase described above, `IronFixer`'s
  public headers act as a strict architectural separation boundary rather than a frozen public API.

- **Atomic Updates:** Do not write legacy adapters, deprecated wrappers, or compatibility shims
  during development. Whenever `IronFixer`'s public interface changes, update `SkinShaker` to match
  in the exact same commit.


# Non-Blocking Module Diagnostics & Logging

- **Typed Outcomes First:** `IronFixer` must return clear result/status types and completion
  outcomes rather than carrying internal state solely to report logs to `SkinShaker`. `SkinShaker`
  owns top-level diagnostic logging based on these outcomes.

- **Module-Filtered & Settings-Driven:** Diagnostic categories (e.g., `ironfixer`, `assembly`,
  `refresh`, `recomposition`, `ui`) are toggled dynamically at runtime via `SkinShaker`'s Mod Settings
  integration or CET-exposed switches.

- **Internal `IronFixer` Logging:** Where `IronFixer` requires internal step-by-step trace logs,
  implement them natively inside `IronFixer` using the same module filter flags - never by polluting
  return structs with transient debug state.

- **Zero-Blocking Performance:** All file logging must be delegated to a background async sink (e.g.
  bound ring-buffer / `spdlog` async logger that drops or overwrites oldest entries rather than
  blocking) and are formatted with short timestamps (`HH:MM:SS.mmm`) and module tags.


## How to Use Existing code & Docs

- **Legacy Runtime (`runtime/`) = Intent Only:** Use existing Lua runtime to understand *what*
  features and outcomes are intended, not *how* to structure the new implementation. Do not port
  Lua defensive guards, callback chains, or state-passing workarounds.

- **Prior Docs (`docs/ai/`) = Field Observations, Not Contracts:** Treat previous AI documentation
  and experiments as clues about engine behavior observed under CET's limitations -- never as
  binding specifications.


## Naming & Code Clarity

- **Descriptive Names Over Abbreviation:** Use full, unambiguous names for classes, methods,
  variables and files (e.g., `ResolveAppIcon`, `WeaponFinishBlueprint`, `MainThreadGate` for
  functions, classes (`appVersion`, `weaponTypeID`, `nativeAppearance` for parameters and
  variables). The variables and functions may be shortened (`size` instead of
  `muzzleGreenMeshBoneSize`, if the nearby code context or wrapping class explains it and they are
  unambiguous).
  Do not carry over shortened Lua names (p, V, E) unless mandated by a matching REDengine RTTI symbols.

- **Header-First Design:** Define and review `.hpp` interfaces and data ownership before
  implementing `.cpp` files. Annotate thread expectations (`[MainThread]`, `[WorkerThread]`,
  `[ThreadSafe]`) on boundary methods.


## Design Philosophy & Naming

- **Avoid `-er` / Junk-Drawer Names (Illustrative, Not Exhaustive):** Avoid agentive `-er`
  or catch-all suffixes on classes, structs, and modules (such as `*Manager`, `*Handler`,
  `*Processor`, `*Parser`, `*Helper`, `*Util`, `*Factory`, `*Builder`, or `*Service`).
  If something is an action, make it a plain function rather than a wrapper object
  (e.g., `parse_pack(data)` instead of `PackParser.new():parse(data)`).

- **Name Things After Domain Data, Not Roles:** Modules and data structures should represent
  concrete domain entities (`Resource`, `WeaponAppearance`, `PartAppearance`,
  `wolvenkit.Resource`), operated on by pure or explicit functions.

- **Action & Object Semantics in Function Names:** Name free functions after the operation they
  perform in their module context (`apply_mask_to_mesh()`, `check_masks_compatible()`). Only
  attach methods directly to a type when the operation expresses intrinsic object semantics
  (`Appearance.compare(const Appearance &other)`).

- **Rule of Three (Generalizations vs. Shared Contracts):** Do not introduce new speculative
  abstractions, wrapper layers, or generic frameworks until there are at least 3 concrete,
  duplicated use cases. Extracting a shared module for 2 consumers is permitted when it owns
  a single existing schema, format, or CLI contract rather than inventing a new abstraction.


## Module Structure, Namespaces & Layering

- **Directory-Driven Context & Layering:** Use directory hierarchies to enforce strict layering
  and limit symbol visibility. Dependencies must flow strictly one way, never circularly.

- **Short Names via Context:** Keep type and function names short and clean by relying on their
  folder/namespace path for context (e.g., `wolvenkit.Resource` or `pack/schema.py`, rather
  than `WolvenkitResource` or `PackSchema`).

- **Namespace Usage (with Redscript Constraints):**

  - Use namespaces/modules (`module` in Redscript, `mod` in Rust, folder-based modules in Lua)
    to isolate internal domain logic and keep the global scope clean.

  - **Redscript Exception:** Keep `@wrapMethod`, `@replaceMethod`, `@addMethod`, and subclasses
    of native game classes (`ScriptableSystem`, `inkGameController`, etc.) in the appropriate
    global/game scope so `redscript-cli` resolves native hooks properly; place pure helper
    functions, structs, and custom logic inside dedicated `module` namespaces.

- **Flat Over Deep:** Group files by domain/layer folder rather than by technical role.


## Unit testing Policy

- **What to Test:** Unit test pure C++ domain logic (finish mixing rules, blueprint recomposition,
  pack parsing, icon key construction) and mockable boundary interfaces. Do not write unit tests
  that require a running game, or mock deep RED4ext internals. Never unit test packaging or
  and especially never unit test distribution and build scripts. If a script needs unit testing
  it is indication of over engineered complexity, it may require establishing a small lib, or
  reassessment of responsibility and splitting.

- **When to Test:** Only write or lock in unit tests on **established boundaries** and **explicitly
  human-confirmed** parts of the codebase. Do not generate tests for exploratory or unconfirmed
  code, as premature tests restrict iteration.


## Formatting & Vertical Spacing

- Leave one blank line before and after control-flow blocks (`if`, `for`, `while`) and function definitions.

- Group related variable declarations together; separate logical steps inside a function with a single blank line.


## Comments & Documentation

- Add docstrings/doc-comments to all public functions and classes explaining parameters, return values, and side effects.

- Write inline comments explaining *why* non-obvious logic exists, not *what* the code literally does.


## Build & Tooling Preferences

- **Linux-First Cross-Compilation:** Development and local builds target Linux using standard CMake,
  Make, and Bash/POSIX tooling, cross-compiling Windows `.dll` targets using a toolchain compatible
  with the Microsoft C++ ABI (e.g., `clang-cl` / `xwin`, rather than MinGW-w64) for `RED4ext.SDK`
  compatibility.

- **Pull-Request-Only CI:** Local builds are verified directly in the development environment. CI
  pipelines run exclusively on pull requests to verify environment independence and release
  readiness without triggering build spam on routine commits.

- **Tooling prioritization:** Prefer in order CMake, Make, and concise Bash scripts for building,
  packaging and developer tasks. Only introduce Python scripts when they directly reduce complexity
  over shell/CMake alternatives.


## Validation Commands

- **Validation Tooling Targets:** Building tooling should include formatting (checking), linting and
  static-analysis targets. These targets should be used before pushing to establish
  staging-readiness, issues should be fixed, and warnings should only be ignored when authorized.

- **Preferred Tooling:**
  - Python: ruff
  - Lua: stylua, lua-language-server
  - Redscript: `redscript_cli` (configured via environment file, or built locally in git-ignored
    directory). ChatGPT web agents can use TRIGGERcmd on `skinshaker-c77-ai`:
    `skinshaker-lint-reds` validates the current checkout; `skinshaker-reds` pulls and validates.
  - C++: to be established
