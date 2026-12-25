# Entity assembly lifecycle

## Build and attachment order

```mermaid
flowchart TD
    subgraph RootBuild["Root construction"]
        direction TB
        Extract["Extract: template components"]
        Assemble["Assemble: identity may be unavailable"]
        Initialize["Initialize"]
        Extract -.->|"1:1 (root construction stage)"| Assemble
        Assemble -.->|"1:1 (root construction stage)"| Initialize
    end
    subgraph ShellFirst["Attachment before population"]
        direction TB
        AttachShell["Attach / AfterAttach"]
        Shell["Attached shell"]
        GroupsA["Extract appearance groups"]
        ReassembleA["Reassemble"]
        AttachShell -.->|"1:1 (attached shell)"| Shell
        Shell -.->|"1:N (appearance groups)"| GroupsA
        GroupsA -.->|"1:N (population callbacks per assembly)"| ReassembleA
    end
    subgraph PopulateFirst["Population before attachment"]
        direction TB
        GroupsB["Extract appearance groups"]
        ReassembleB["Reassemble"]
        AttachFull["Attach / AfterAttach"]
        GroupsB -.->|"1:N (population callbacks per assembly)"| ReassembleB
        ReassembleB -.->|"0..1 (subsequent attachment stage)"| AttachFull
    end
    Initialize -.->|"0..1 (attach-first path)"| ShellFirst
    Initialize -.->|"0..1 (populate-first path)"| PopulateFirst
    ReassembleA -.->|"0..1 (validated ready assembly)"| Ready["Populated, attached assembly"]
    AttachFull -.->|"0..1 (validated ready assembly)"| Ready
    subgraph Retention["Detach / retirement"]
        direction LR
        Detach["Detach"]
        Retained["Retained entity"]
        Uninitialize["Uninitialize"]
        Detach -.->|"0..1 (retained)"| Retained
        Detach -.->|"0..1 (retired)"| Uninitialize
    end
    Ready -.->|"0..1 (per detach action)"| Detach
    Retained -.->|"0..1 (reattach per action)"| AttachFull
    Uninitialize -.->|"0..1 (replacement per context)"| Extract
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

- Lifecycle cardinalities describe stage paths per assembly/action or extraction flight, not an exact correspondence between callbacks.
- World and preview support both attachment/population orders. Attached does not imply populated; logical parts may be available before appearance groups.
- Extract/Assemble can expose zero entity IDs or unavailable item identity; callback adjacency is not an ownership join.
- Reassemble may repeat with equal descriptor multisets. Readiness is an attached, owner-matched, populated occurrence set, not a particular callback count.
- Grad component counts: regular 39 world / 57 preview; without scope 29 / 47; Overwatch 41 / 41. Counts are configuration-specific, not readiness constants. ([E21](#e21), [E22](#e22), [E23](#e23), [E24](#e24), [E37](#e37))

## Context and lifetime

Observed cases, not universal lifecycle guarantees.

| Action | World entity | Inventory preview entity | Live material override |
| --- | --- | --- | --- |
| Weapon switch away/back | Detach/reattach retained populated world | Previous preview retires; replacement builds | Retained on same world ID; no transfer to replacement preview |
| Holster/redraw | Retained world; held lookup temporarily absent | Preview retires/rebuilds | Same-entity retention expected; modified holster case unverified |
| Inventory open/close only | No required rebuild | Can remain reachable after closure | No automatic world→preview propagation |
| Unequip/re-equip inside menu only | May retain previous world | May rebuild preview | Preview replacement alone does not repair or invalidate world |
| Unequip, exit with slot empty, re-equip | Detach/uninitialize; new assembly | New assembly | Lost on actual world replacement; native material restored |
| Attachment swap/remove/reinsert | Replacement observed | Replacement observed | Edited-material persistence unverified; nonscope native descriptors can remain equal |
| Attached mesh material refresh | Same entity and logical parts | Independent assembly unchanged for a world operation | Local to changed occurrence(s) |
| Save reload / restart | Native finish can be reproduced on new entities | Separate context | Live override persistence unverified; native selection distinct from override |

([E20](#e20), [E21](#e21), [E22](#e22), [E23](#e23), [E24](#e24), [E27](#e27), [E32](#e32), [E33](#e33), [E34](#e34), [Qb](#qb))

- Durable cosmetic intent is independent of entity lifetime; reconciliation should be invalidated on replacement or changed composition. Detach alone does not establish retirement. ([E23](#e23), [E24](#e24), [E33](#e33), [E34](#e34))

## Material refresh and structural constraints

| Operation / predicate | Behavior / constraint |
| --- | --- |
| Set `meshAppearance` + `LoadAppearance(true)` | Naturally attached initialized compatible mesh; local material update without rebuilding or changing provider definition |
| Set only `appearanceName` | Provider metadata change; no reliable material transfer |
| Single member of verified overlapping preview body | Visual conflict; coordinated same-material refresh of both occurrences removes conflict; non-atomic |
| Detached or uninitialized component | Unsafe refresh boundary; reported crash risk |
| `ChangeItemAppearanceByName` | Can strip appearance-derived groups and leave a populated logical composition with an 11-component world shell |
| `ResetItemAppearance` / `ChangeItemAppearanceByItemID` | Not established composite rebuild/transfer operations |
| Shared TweakDB selector change | Global record state is distinct from live composition; preview duplication/conflict risk |
| Geometry / decal substitution | Supported arbitrary composition replacement, render visibility and restoration not established |

([E06](#e06), [E09](#e09), [E25](#e25), [E26](#e26), [E28](#e28), [E31](#e31), [E32](#e32), [E35](#e35), [E36](#e36), [E38](#e38))

## Passive resource extraction: ownership and dependency order

```mermaid
flowchart TD
    subgraph Source["Provider flight"]
        direction TB
        Request["ResourceLoader::LoadAsync"]
        SourceToken["Owned resource token / typed .app handle"]
        Definition["Borrowed unique named definition"]
        SourceBuffer["Borrowed DeferredDataBuffer"]
        Request -->|"0..1 (returned resource token)"| SourceToken
        SourceToken -->|"0..N (selected definitions)"| Definition
        Definition -->|"1:1 (borrowed field)"| SourceBuffer
    end
    subgraph CopyFlight["Deferred-copy flight"]
        direction TB
        CopySubmit["LoadCopyAsync"]
        CopyToken["Owned copy token / private backing"]
        CopyDone["OnLoaded / dependent continuation"]
        Layout["Parsed EntityLayout"]
        CopySubmit -->|"0..1 (returned copy token)"| CopyToken
        CopyToken -->|"0..1 (dependent completion)"| CopyDone
        CopyDone -->|"0..1 (successful parse)"| Layout
    end
    subgraph PackageFlight["Package extraction flight"]
        direction TB
        Parameters["Imports / pre-init / post-load disabled"]
        Submit["PackageObjectLoader::LoadAsync"]
        Job["Job dependency / Dispatch"]
        Results["Owned loader and results"]
        Parameters -->|"0..1 (authorized submission)"| Submit
        Submit -->|"0..1 (submitted job)"| Job
        Job -->|"0..1 (completed result set)"| Results
    end
    SourceBuffer -->|"0..1 (copy per definition flight)"| CopySubmit
    Layout -->|"1:1 (package parameters)"| Parameters
    Results -->|"0..1 (complete descriptor multiset)"| Values["Complete value-only descriptor multiset"]
    Values -->|"1:1 (normal package retirement)"| RetireResults["Retire result handles / loader"]
    RetireResults -->|"1:1 (after loader release)"| RetireCopy["Retire layout / copy flight"]
    RetireCopy -->|"N:1 (all dependent flights retired)"| RetireProvider["Release source handle / token"]
    RetireProvider -->|"0..N (complete retired descriptors)"| ValuesReady["Value-only descriptor sets"]
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

| Ownership boundary | Required lifetime / release order |
| --- | --- |
| Source .app | Validate returned path and RTTI; retain handle/token until all dependent copies/packages retire |
| Definition / deferred buffer | Borrow under retained resource; source remains unloaded during copy; unloaded data is not an empty layout |
| Copy token / layout / backing | Keep alive through package completion and loader retirement; parse resident private bytes using supported layout loader |
| Package loader + results | Read only after dependent completion; passive objects ownerless; release result handles and loader before copy backing |
| Resource token refcount | Release only owned references; use count 1 at isolated retirement, pre-existing refs may keep count >1; token lookup miss does not establish eviction |
| Returned descriptors | Key by actual ResourcePath + definition CName; complete retired value data has no engine handles, loader objects or borrowed buffers; caching policy unresolved |

([F](#f), [G](#g), [H](#h), [I](#i), [J](#j), [Qc](#qc))

- `JobQueue::Wait(job)` / `JobHandle::Join` establish dependencies; dependent Dispatch is the completion boundary. ResourceToken destructor requests cancellation, not a completion fence. No engine-thread blocking or early backing release.
- RF1 confirms operation cancellation while a resource token remains pending: worker returns cancelled; native backing remains until terminal, then retires on Running. This is not SDK I/O cancellation. ([RF](#rf))
- Normal retirement order established; exact internal destruction order within a copy flight, worker affinity, concurrent submission safety and shutdown/hot-unload with pending work remain unresolved. ([G](#g), [H](#h), [I](#i), [Qb](#qb), [Qc](#qc))

## Qc diagnostic extraction protocol

This gate limited Qc to observed mesh parity, not general cold discovery. H/I/J already demonstrated main-menu extraction without an attached player.

```mermaid
flowchart TD
    subgraph Observe["Read-only live composition"]
        direction TB
        World["World: menu closed"]
        Preview["Preview: menu open"]
        Stamps["Nonzero mesh provider / definition pairs"]
        World -.->|"0..N (observed mesh stamps)"| Stamps
        Preview -.->|"0..N (observed mesh stamps)"| Stamps
    end
    Stamps -->|"N:1 (coalesce per definition key)"| Plan["Unique observed definition keys"]
    subgraph Gate["Menu authorization"]
        direction TB
        Player["Attached local player"]
        Definitions["GetAllBlackboardDefs()"]
        Board["UI_System blackboard"]
        Read["GetBool(IsInMenu)"]
        Quiet{"Known false for at least 3s?"}
        Definitions -->|"0..1 (checked UI board)"| Board
        Board -->|"0..1 (successful bool read)"| Read
        Read -->|"1:1 (gate observation)"| Quiet
        Player -->|"1:1 (attached-player predicate)"| Quiet
    end
    Plan -->|"0..N (per-provider gate checks)"| Gate
    Quiet -->|"0..1 (no / unknown; reset interval)"| Read
    Quiet -->|"0..1 (yes)"| Request["Provider preparation"]
    Request -->|"1:1 (before copy)"| Recheck{"Gate valid?"}
    Recheck -->|"0..1 (yes)"| Copy["Submit copy"]
    Copy -->|"0..1 (before package)"| PackageGate{"Gate valid?"}
    PackageGate -->|"0..1 (yes)"| Package["Submit package"]
    Recheck -->|"0..1 (no)"| Drain["Stop new work; retire outstanding flights"]
    PackageGate -->|"0..1 (no)"| Drain
    Package -->|"0..1 (dependent completion)"| Drain
    Drain -->|"0..1 (valid next key)"| Gate
    Drain -->|"0..N (complete retired descriptors)"| ValuesReady["Value-only descriptor sets"]
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

| Diagnostic criterion | Qc policy / observed constraint |
| --- | --- |
| Menu state | Checked `GetAllBlackboardDefs() → UI_System.IsInMenu`; blackboard system `Get(definition) → gameIBlackboard.GetBool(gamebbScriptID_Bool)`; retained preview is not a menu-open flag |
| Quiet gate | Attached player, confirmed false for ≥3 s with 1 s samples; reset upon menu reopening/unknown; recheck provider/copy/package submission |
| Request set | Coalesce nonzero ResourcePath + non-None CName from actual checked mesh stamps; no forced logical-only receiver request |
| Native submission | `LoadCopyAsync` may block before returning token; unstamped SMG independent Receiver copy submission is a suspected hang boundary even with menu closed; no timeout can interrupt an unreturned native call |
| Retirement / relevance | Stop new work on invalidation; retain all job backing until dependent completion. Consumer relevance and descriptor cache validity are separate design decisions; generation-based cancellation unverified |
| Execution context | Engine interactions confined to verified Running context; no arbitrary worker offload, speculative raw-buffer decoding, entity spawning or mesh import |

([G](#g), [I](#i), [P](#p), [Qb](#qb), [Qc](#qc))

- Qc authorization is a conservative diagnostic policy, not an engine guarantee or universal prerequisite. Menu closure alone does not establish nonblocking submission; unstamped logical providers are not proven inherently unsafe. ([Qb](#qb), [Qc](#qc))

## Evidence Index

#### E06

Shared record selector mutation can leave inconsistent, duplicated preview geometry. ([source](../ai/weapon-appearance-evidence.md#e06--shared-record-selectors-and-preview-overlap-glitcher))

#### E09

Naturally attached meshAppearance changes with LoadAppearance(true) render locally; changing only appearanceName does not. ([source](../ai/weapon-appearance-evidence.md#e09--live-component-refreshload-on-a-naturally-attached-mesh))

#### E20

Two native Grad selections repeat across save reload and process restart without proving their selection/storage algorithm. ([source](../ai/weapon-appearance-evidence.md#e20--save-reload-and-process-restart-two-grad-instance-observations))

#### E21

World switching reattaches an existing populated weapon while a second assembly goes through extraction/population. ([source](../ai/weapon-appearance-evidence.md#e21--live-observer-validation-world-hand-switch-and-secondary-assembly))

#### E22

Secondary assembly correlates with the inventory puppet; unchanged inventory opening/closing can retain preview and world entities. ([source](../ai/weapon-appearance-evidence.md#e22--return-switch-and-inventory-correlation-retained-world-and-preview-entities))

#### E23

Holster/redraw reuses world assembly; exiting with empty equipment slot retires both assemblies; attachment/population order differs. ([source](../ai/weapon-appearance-evidence.md#e23--holsterredraw-and-equipment-slot-removalreequip))

#### E24

Scope changes replace both entities and can attach either context before complete visual population. ([source](../ai/weapon-appearance-evidence.md#e24--scope-replacement-empty-slot-reinsertion-and-default-restoration))

#### E25

ChangeItemAppearanceByName removes 28 appearance-derived world occurrences while preserving all five logical parts. ([source](../ai/weapon-appearance-evidence.md#e25--explicit-changeitemappearancebyname-and-natural-switch-follow-up))

#### E26

ResetItemAppearance did not repopulate the incomplete world assembly. ([source](../ai/weapon-appearance-evidence.md#e26--isolated-resetitemappearance-on-incomplete-world-assembly))

#### E27

Preview-only replacement leaves incomplete world intact; world retirement/reconstruction restores normal composition. ([source](../ai/weapon-appearance-evidence.md#e27--recovery-from-incomplete-world-entity-inventory-only-vs-exit-with-empty-equipment-slot))

#### E28

ResetItemAppearance on a healthy Grad produced no observed rebuild. ([source](../ai/weapon-appearance-evidence.md#e28--resetitemappearance-on-healthy-populated-world-assembly))

#### E31

Repeated ItemID donor transfer, including subsequent switches, produced no reproducible composite transfer. ([source](../ai/weapon-appearance-evidence.md#e31--repeat-distinct-stock-neon-donor-trial-including-switches))

#### E32

Selective body LoadAppearance(true) changes one meshAppearance without target lifecycle events or logical-part changes. ([source](../ai/weapon-appearance-evidence.md#e32--instrumented-live-body-material-appearance-change-and-restoration))

#### E33

A world material override survives detach/reattach of the same assembly and does not propagate to newly built preview. ([source](../ai/weapon-appearance-evidence.md#e33--material-refresh-persistence-across-cached-world-switching-and-preview-construction))

#### E34

Actual world replacement loses live material override while preserving the original owned ItemID and parts. ([source](../ai/weapon-appearance-evidence.md#e34--live-material-override-is-lost-on-true-world-assembly-replacement))

#### E35

Either single-provider preview body material change causes visual conflict; restoration removes it. ([source](../ai/weapon-appearance-evidence.md#e35--glitcher-reproduced-by-independently-changing-either-preview-body-occurrence))

#### E36

Coordinating both distinct overlapping body occurrences to the same material eliminates visual conflict without rebuilding. ([source](../ai/weapon-appearance-evidence.md#e36--coordinated-body-occurrence-material-refresh-removes-glitcher))

#### E37

Overwatch has integrated overall-provider geometry and an instantiated logical dummy scope, with equivalent world/preview composition. ([source](../ai/weapon-appearance-evidence.md#e37--overwatch-paired-worldpreview-reference-actual-dummy-scope-identity))

#### E38

Selective material refresh also succeeds on the integrated Overwatch body without geometry replacement. ([source](../ai/weapon-appearance-evidence.md#e38--selective-material-refresh-on-integrated-overwatch-body))

#### F

Native catalogue-only loads establish exact typed alias/path joins and resource token release observations. ([source](../ai/weapon-appearance-evidence.md#native-f))

#### G

Unloaded compiled data has zero resident bytes/header; SDK job dependencies and token cancellation are not completion fences. ([source](../ai/weapon-appearance-evidence.md#native-g))

#### H

Deferred copy and layout parsing succeed while original buffers remain unloaded; source/copy owners retained through completion. ([source](../ai/weapon-appearance-evidence.md#native-h))

#### I

Passive package jobs with imports, pre-init and post-load disabled return ownerless components; results/loader retire before backing. ([source](../ai/weapon-appearance-evidence.md#native-i))

#### J

Authored provider definitions expose structural binding fields and overlapping Grad body descriptors with distinct provenance. ([source](../ai/weapon-appearance-evidence.md#native-j))

#### P

Independent Pulsar Receiver extraction sequence froze; precise blocking call was not established. ([source](../ai/weapon-appearance-evidence.md#native-p))

#### Qb

Native IsInMenu blackboard read distinguishes retained preview; closed-menu Shigure Receiver copy submission is the suspected freeze boundary. ([source](../ai/weapon-appearance-evidence.md#native-qb))

#### Qc

All 128 comparison mesh occurrences match authored values across 11 providers/12 definitions; unstamped logical Receiver omitted and all flights retired. ([source](../ai/weapon-appearance-evidence.md#native-qc))

#### RF

RF0–6 all passed on fresh main-menu Running: dynamic resource path, cancelled pending token retained until terminal, independent successful app read, missing-resource failure, passive copy/package extraction and cancellation before downstream submission/capture. Every backing retired on Running; ordinary exit was drained. Pending-flight shutdown and hot unload remain unverified. ([source](../ai/weapon-appearance-evidence.md#native-rf))
