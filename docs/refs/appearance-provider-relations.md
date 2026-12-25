# Appearance provider relations

> **Deduplication & Cardinality Hotspots**
>
> - **N:1 — Provider coalescing:** record/alias paths and component stamps can share one `.app`; coalesce requests by ResourcePath. ([F](#f), [L](#l), [Qc](#qc))
> - **0..N — Definition keying:** one provider can contain multiple definitions; complete descriptors can be keyed by `(ResourcePath, CName)` per definition. ([E18](#e18), [E19](#e19), [Qc](#qc))
> - **N:1 — Preview Receiver:** root and substituted Receiver reference one overall provider. Resolve/extract once; retain both logical claims. ([E15](#e15), [M](#m), [Qc](#qc))
> - **1:N — Overlapping Grad body:** one body name/mesh matches distinct overall and Base provider occurrences. Coordinate compatible material updates; never collapse the occurrence multiset. ([E13](#e13), [E35](#e35), [E36](#e36), [J](#j))

## Authored appearance resource

```mermaid
flowchart TD
    ResourcePath["ResourcePath (.app)"] -->|"1:1 (logical provider)"| Resource
    subgraph Resource["appearanceAppearanceResource"]
        direction LR
        BaseType["baseEntityType / baseType"]
        Role["partType"]
        Preset["preset: CName"]
        Alt["Alternate settings / suffix mappings"]
        DefField["Appearance definitions"]
    end
    subgraph Definitions["Definitions"]
        direction LR
        A1["default"]
        A2["military1"]
        AN["Other named definitions"]
    end
    subgraph Definition["appearanceAppearanceDefinition"]
        direction LR
        Name["name: CName"]
        Tags["visualTags"]
        Parent["parentAppearance"]
        Parts["partsMasks / partsValues / partsOverrides"]
        Deps["resolvedDependencies / looseDependencies"]
        Buffer["compiledData: DeferredDataBuffer"]
        Header["compiledDataHeader: EntityLayout"]
    end
    DefField -->|"0..N (named definitions)"| Definitions
    A1 -->|"1:1 (definition fields)"| Definition
    Buffer -->|"0..1 (per extraction flight)"| Copy["Private deferred-buffer copy"]
    Copy -->|"0..1 (successful parse)"| Layout["EntityLayoutLoader: parsed layout"]
    Layout -->|"0..1 (package flight)"| Loader["PackageObjectLoader"]
    subgraph Components["Deserialized component occurrences"]
        direction LR
        O1["entIComponent 1"]
        O2["entIComponent 2"]
        ON["entIComponent N"]
    end
    Loader -->|"0..N (deserialized occurrences)"| Components
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

| Relationship / field | Semantics |
| --- | --- |
| ResourcePath → resource | 1:1 logical provider; many item records may reference it |
| .app → definitions | 0..N named candidates; resource role is not a classification of every contained component |
| (ResourcePath, definition CName) → authored occurrences | 0..N; payload in deferred compiled layout; public dependency/parts counts are not component counts |
| Deferred source buffer → resident private copy | 0..1 per bounded extraction; unloaded/zero resident bytes ≠ empty serialized layout |
| Deserialized component → provenance | Owner null; live appearance stamps unset; provenance supplied by enclosing resource/definition |

([E18](#e18), [E19](#e19), [F](#f), [G](#g), [H](#h), [I](#i), [J](#j))

## Effective definition selection

| Provider kind | Definition relationship |
| --- | --- |
| Overall weapon | Observed record/definition tag intersections identify candidates, not a proven engine filter; multiple names can share a tag; live stamps establish the actual definition |
| Intrinsic modular part | Definition names can track overall selection; part metadata may have empty visualTags |
| Independent attachment | Separately selected definition/domain; same provider can supply distinct definitions for distinct native part identities |
| Integrated weapon | Overall provider supplies intrinsic and integrated geometry; logical dummy part may lack independent alias |

([E08](#e08), [E10](#e10), [E18](#e18), [E19](#e19), [K](#k), [L](#l), [M](#m), [N](#n), [E37](#e37))

- **Unresolved:** universal selection precedence, seed formula, inheritance/alternate mappings, exact resolved definition from cold item data alone. Root/transaction appearance getters may report None despite concrete provider definitions. ([E04](#e04), [E08](#e08), [E20](#e20), [K](#k), [O](#o))

## Live component occurrences

```mermaid
flowchart TD
    subgraph Assembly["Weapon entity"]
        direction LR
        OwnerID["EntityID / owner"]
        RootID["Root ItemID"]
        Context["World / inventory preview"]
        subgraph Occurrences["entIComponent collection"]
            direction LR
            Comp1["Occurrence 1"]
            Comp2["Occurrence 2"]
            CompN["Occurrence N"]
        end
    end
    subgraph Descriptor["Component descriptor"]
        direction LR
        Class["RTTI class"]
        CNameField["name: CName"]
        CRUIDField["CRUID"]
        Provider["appearancePath: ResourcePath"]
        DefinitionName["appearanceName: CName"]
        Enabled["enabled"]
        subgraph MeshFields["Mesh-bearing occurrence"]
            direction TB
            Mesh["mesh: ResourcePath"]
            Material["meshAppearance: CName"]
            Mask["chunkMask"]
        end
        subgraph Topology["Binding / topology"]
            direction TB
            ParentBinding["parentTransform"]
            Skinning["skinning"]
            Local["Local transform"]
            BindSlots["Slots / binding tags"]
        end
    end
    OwnerID -->|"0..N (owned occurrences)"| Occurrences
    Comp1 -->|"1:1 (descriptor fields)"| Descriptor
    Provider -.->|"N:1 (observed provider stamp)"| App[".app resource"]
    DefinitionName -.->|"N:1 (observed definition with provider)"| Def["appearanceAppearanceDefinition"]
    Mesh -->|"N:1 (mesh references)"| MeshAsset[".mesh resource"]
    App -->|"0..N (named definitions)"| Def
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

- Provider path, definition name and mesh path are separate identifiers; `meshAppearance` is the mesh's material selection, not necessarily its provider's definition name.
- Live component collection is a multiset: repeated CRUIDs, repeated names and physically distinct provider occurrences are valid. Origin-zero/None components remain separate from resource-stamped components.
- Authored/live correspondence uses provider + definition + class + name + mesh, retaining multiplicity and checking material, mask, enabled and sampled topology (including binding tag counts, not full tag semantics); correspondence does not establish a safe instantiation/transplant API. ([E08](#e08), [E12](#e12), [E13](#e13), [I](#i), [J](#j), [L](#l), [Qc](#qc))

## World and preview provider composition

```mermaid
flowchart TD
    subgraph Shared["Independent mesh-bearing groups"]
        direction LR
        Base["Base / Barrel"]
        Mag["Magazine"]
        Reload["Reload magazine"]
        Scope["Independent attachment(s)"]
    end
    subgraph World["Regular modular firearm: world"]
        direction LR
        WShell["Origin-zero components"]
        WReceiver["Independent Receiver: non-mesh or unstamped"]
        WParts["Independent groups"]
    end
    subgraph Preview["Regular modular firearm: inventory preview"]
        direction LR
        PShell["Origin-zero components"]
        PRoot["Overall provider: augmented occurrence set"]
        PParts["Independent groups"]
    end
    Shared -.->|"0..N (world stamped occurrences)"| WParts
    Shared -.->|"0..N (preview stamped occurrences)"| PParts
    subgraph Overlap["Grad body overlap: same name and mesh"]
        direction LR
        BodyRoot["Overall-provider body occurrence"]
        BodyPart["Base-provider body occurrence"]
    end
    PRoot -.->|"1:1 (Grad overall body occurrence)"| BodyRoot
    PParts -.->|"1:1 (Grad Base body occurrence)"| BodyPart
    BodyKey["Grad body name + mesh"] -.->|"1:N (coordinate distinct occurrences)"| Overlap
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

| Context | Provider composition |
| --- | --- |
| Regular modular firearm / world | Intrinsic + independent attachment providers; Receiver non-mesh-only or unstamped; overall root mesh group absent in covered cases |
| Regular modular firearm / preview | Corresponding world mesh groups plus complete overall authored mesh group; root/Receiver can share one path claim |
| Sampled melee / both | Katana, Knife, Chainsword and Baseball Bat retain overall provider/definition and group counts; full descriptor parity unverified ([P](#p)) |
| Integrated Overwatch / both | Overall provider supplies all mesh-bearing components, including integrated scope; no independent Base duplicate |
| Material conflict | Grad `base1_015286`: overall and Base providers share name/mesh but remain two occurrences; unequal materials can cause Glitcher (consistent with depth conflict, not renderer-proven) |

([E13](#e13), [E37](#e37), [E35](#e35), [E36](#e36), [J](#j), [L](#l), [N](#n), [Qc](#qc))

## Native reference keys

| Key (derived, not engine identity contract) | Fields / use |
| --- | --- |
| AppearanceDefinitionKey | `(ResourcePath, definition CName)`; coalesce complete authored descriptor sets, preserving occurrence multiplicity |
| AssemblyKey | `(session, context, owner/host EntityID, weapon EntityID, exact owner-scoped root ItemID)` |
| DescriptorKey | `(provider ResourcePath, definition CName, RTTI class, component CName, optional mesh ResourcePath)` |
| OccurrenceKey | `(AssemblyKey, composition revision/snapshot ID, DescriptorKey, CRUID, occurrence ordinal)`; ordinal unique within fixed enumeration; not stable across reassembly |
| Descriptor values / compatibility (proposed fields) | `meshAppearance, chunkMask, enabled, parent/skinning binding, local transform, slot/binding tags`; compare without using mutable fields as durable identity |

- CRUID alone collides within a weapon; name/mesh alone collides across providers. Preserve multiplicity; reacquire and validate live owner/handle before writes. Any authored descriptor cache should be value-only and scoped to valid resource data; invalidation policy remains a design decision.
- Validate a complete compatible overlap group before material mutation; retain independently selected attachments and intentional per-mesh default materials. No general duplicate-removal policy or atomic material operation. ([E13](#e13), [E14](#e14), [E15](#e15), [E24](#e24), [E31](#e31), [E35](#e35), [E36](#e36), [I](#i), [J](#j), [L](#l), [Qc](#qc))

## Evidence Index

#### E04

Installed logical parts are enumerable through gameItemData/GetItemParts; occupied logical slots need not be separate entities. ([source](../ai/weapon-appearance-evidence.md#e04--logical-composition-generic-appearance-getters-and-visual-matching))

#### E08

Same-record owned Grad instances retain distinct definition selections and independently selected scope definitions. ([source](../ai/weapon-appearance-evidence.md#e08--two-owned-items-same-record-different-resolved-appearances))

#### E10

Overwatch scope and suppressor mesh occurrences originate in the overall weapon provider. ([source](../ai/weapon-appearance-evidence.md#e10--overwatch-provenance-and-integrated-scope))

#### E12

Mesh parent/skinning bindings and provider provenance distinguish structural roles that names alone cannot determine. ([source](../ai/weapon-appearance-evidence.md#e12--compare-structural-bindings-and-providers))

#### E13

World/preview occurrence lists expose distinct provider stamps, repeated names and collisions in CRUID. ([source](../ai/weapon-appearance-evidence.md#e13--first-live-observation-model-baseline-same-world-item-distinct-preview-receiver))

#### E14

Player and puppet transaction lookups require their respective native ItemID values despite identical printed identity. ([source](../ai/weapon-appearance-evidence.md#e14--preview-ownershiplookup-discrepancy-reproduced-after-reboot))

#### E15

Preview entity and puppet item data agree on Receiver root substitution; player data retains independent Receiver. ([source](../ai/weapon-appearance-evidence.md#e15--owner-scoped-transaction-views-agree-with-the-previews-substituted-receiver))

#### E18

Overall and Receiver .app resources expose named definitions, with multiple whole-weapon definitions sharing tags. ([source](../ai/weapon-appearance-evidence.md#e18--runtime-visible-whole-grad-and-receiver-definition-catalogue))

#### E19

Independent part providers expose distinct name sets and roles; attachment domains differ from whole-weapon domains. ([source](../ai/weapon-appearance-evidence.md#e19--independent-grad-part-and-scope-definition-catalogues))

#### E20

Two native Grad selections repeat across save reload and process restart without proving their selection/storage algorithm. ([source](../ai/weapon-appearance-evidence.md#e20--save-reload-and-process-restart-two-grad-instance-observations))

#### E24

Scope changes replace both entities and can attach either context before complete visual population. ([source](../ai/weapon-appearance-evidence.md#e24--scope-replacement-empty-slot-reinsertion-and-default-restoration))

#### E31

Repeated ItemID donor transfer, including subsequent switches, produced no reproducible composite transfer. ([source](../ai/weapon-appearance-evidence.md#e31--repeat-distinct-stock-neon-donor-trial-including-switches))

#### E35

Either single-provider preview body material change causes visual conflict; restoration removes it. ([source](../ai/weapon-appearance-evidence.md#e35--glitcher-reproduced-by-independently-changing-either-preview-body-occurrence))

#### E36

Coordinating both distinct overlapping body occurrences to the same material eliminates visual conflict without rebuilding. ([source](../ai/weapon-appearance-evidence.md#e36--coordinated-body-occurrence-material-refresh-removes-glitcher))

#### E37

Overwatch has integrated overall-provider geometry and an instantiated logical dummy scope, with equivalent world/preview composition. ([source](../ai/weapon-appearance-evidence.md#e37--overwatch-paired-worldpreview-reference-actual-dummy-scope-identity))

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

#### K

Root tags identify candidates rather than a unique definition; sampled authored/live mesh keys match with provider stamps retained. ([source](../ai/weapon-appearance-evidence.md#native-k))

#### L

Record relationships independently resolve part providers; all 417 checked K/L live mesh occurrences match corresponding authored values. ([source](../ai/weapon-appearance-evidence.md#native-l))

#### M

Native item-data paths agree on installed parts, contextual Receiver substitution, shared path claims and differing attachment definitions. ([source](../ai/weapon-appearance-evidence.md#native-m))

#### N

Owned composition is readable without weapon entity lookup; attachment definitions can persist across parents; world SMG Receiver stamps can be absent. ([source](../ai/weapon-appearance-evidence.md#native-n))

#### O

Generic tag queries returned empty; installed logical attachment and resource alias do not guarantee visual provider stamps. ([source](../ai/weapon-appearance-evidence.md#native-o))

#### P

Sampled melee retains overall provider/definition and group counts across contexts; full descriptor parity unverified. ([source](../ai/weapon-appearance-evidence.md#native-p-melee))

#### Qc

All 128 comparison mesh occurrences match authored values across 11 providers/12 definitions; unstamped logical Receiver omitted and all flights retired. ([source](../ai/weapon-appearance-evidence.md#native-qc))
