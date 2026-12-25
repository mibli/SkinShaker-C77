# Weapon record relations

> **Deduplication & Cardinality Hotspots**
>
> - **N:1 — Provider coalescing:** multiple record/alias paths may reach one `.app`; coalesce by typed ResourcePath, retain each logical record edge. ([F](#f), [L](#l))
> - **0..N — Definition keying:** a provider can expose multiple named definitions; key each definition by `(ResourcePath, CName)`, not provider or record alone. ([E18](#e18), [Qc](#qc))
> - **N:1 — Preview Receiver:** root and substituted Receiver claim one overall provider; coalesce extraction, not logical ItemIDs or slot occurrences. ([E15](#e15), [E16](#e16), [Qc](#qc))
> - **1:N — Overlapping Grad body:** same body name/mesh corresponds to distinct overall and Base occurrences; coordinate compatible material changes without deleting either. ([E35](#e35), [E36](#e36), [J](#j))

## Item identity and installed composition

```mermaid
flowchart TD
    subgraph Lookup["Owner-scoped lookup"]
        direction LR
        Owner["Owner: gameObject"]
        Context["World player / inventory puppet"]
        subgraph Item["ItemID"]
            direction TB
            RID["Record: TweakDBID"]
            Seed["RNG seed"]
            Counter["Unique counter"]
            Struct["Structure"]
            Flags["Flags"]
        end
    end
    subgraph Data["gameItemData"]
        direction TB
        Root["Root ItemID"]
        PartList["GetItemParts()"]
        subgraph Parts["InnerItemData collection"]
            direction LR
            Part1["Part 1: slot ID + ItemID"]
            Part2["Part 2: slot ID + ItemID"]
            PartN["Part N: slot ID + ItemID"]
        end
    end
    Lookup -->|"0..1 (GetItemData: owner + ItemID)"| Data
    Entity["gameItemObject"] -->|"0..1 (GetItemData())"| Data
    Root -->|"N:1 (root record ID)"| RID
    PartList -->|"0..N (installed part occurrences)"| Parts
    Part1 -->|"N:1 (per installed part record)"| PartRecord["gamedataItem_Record"]
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

- Transaction identity = owner + exact native ItemID; combined hash and displayed record/seed are insufficient.
- World weapon and preview weapon each expose their own item data; entity and corresponding owner-transaction views agreed in matched samples.
- Installed composition = multiset of `(slot TweakDBID, exact part ItemID)`; readable from owned item data without a weapon entity lookup. Logical occupancy does not imply a separate object or rendered mesh. ([E04](#e04), [E14](#e14), [E15](#e15), [M](#m), [N](#n))

## TweakDB composition

```mermaid
flowchart TD
    subgraph Weapon["gamedataWeaponItem_Record"]
        direction LR
        EntityName["entityName: CName"]
        AppAlias["appearanceResourceName: CName"]
        AppName["appearanceName: CName"]
        Tags["visualTags: CName array"]
        SlotsField["SlotPartList"]
        PresetField["SlotPartListPreset"]
    end
    subgraph SlotLists["SlotPartList"]
        direction LR
        S1["SlotItemPartListElement_Record"]
        SN["Additional list elements"]
    end
    subgraph Presets["SlotPartListPreset"]
        direction LR
        P1["SlotItemPartPreset_Record"]
        PN["Additional preset entries"]
    end
    subgraph Slot["AttachmentSlot_Record"]
        direction LR
        SlotID["TweakDBID"]
        SlotName["EntitySlotName(): String"]
    end
    subgraph Candidates["ItemPartList"]
        direction LR
        C1["ItemPartListElement_Record"]
        CN["Additional candidates"]
    end
    subgraph Candidate["Candidate fields"]
        direction LR
        ItemHandle["ItemHandle(): handle or null"]
        Weight["Weight(): Float"]
        ModWeight["StatModifierWeight(): array"]
    end
    subgraph PartRecord["gamedataItem_Record"]
        direction LR
        PartID["Record ID"]
        PartAlias["appearanceResourceName: CName"]
        PartName["appearanceName: CName"]
        PartTags["visualTags: CName array"]
        Placement["PlacementSlots"]
    end
    SlotsField -->|"0..N (ordered elements)"| SlotLists
    PresetField -->|"0..N (ordered presets)"| Presets
    S1 -->|"N:1 (SlotHandle())"| Slot
    P1 -->|"N:1 (SlotHandle())"| Slot
    S1 -->|"0..N (ItemPartList())"| Candidates
    P1 -->|"0..N (ItemPartList())"| Candidates
    P1 -->|"0..1 (ItemPartPresetHandle())"| PartRecord
    C1 -->|"1:1 (fields)"| Candidate
    ItemHandle -->|"0..1 (nullable handle)"| PartRecord
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

| Relationship | Cardinality / semantics |
| --- | --- |
| Weapon record → slot-list / preset elements | 0..N; ordered shared record references |
| Slot element → attachment slot | N:1 across elements; one slot for each resolved element; slot ID is authoritative, technical name is descriptive |
| Slot element → candidate entries | 0..N; ordered |
| Preset → explicit item | 0..1; null handle can coexist with candidate list |
| Candidate → item record | 0..1; nullable; raw weight is not established probability |
| Item record → placement slots | 0..N; separate declared relationship, not composition or equipment compatibility predicate |
| Item instances → item record | N:1; different native identities may select different appearances |

([E01](#e01), [E08](#e08), [L](#l))

- Configured composition: slot lists, presets, candidate records. Effective composition: installed part ItemIDs from owner-scoped gameItemData. Neither defines physical component placement.
- Record IDs are shared; preserve ordered slot/candidate edges and null handles while deduplicating record metadata by full TweakDBID. ([E01](#e01), [E04](#e04), [L](#l), [M](#m))

## Factory resolution

```mermaid
flowchart TD
    subgraph ItemRecord["Item record aliases"]
        direction LR
        EntityAlias["entityName: CName"]
        AppearanceAlias["appearanceResourceName: CName"]
    end
    subgraph EntityFactories["Entity factories: C2dArray"]
        direction LR
        Weapons["weapons.csv"]
        WeaponParts["weapon_parts.csv"]
        EntityFields["name, path, preload"]
    end
    subgraph AppearanceFactories["Appearance factories: C2dArray"]
        direction LR
        Whole["weapons_appearances.csv"]
        Part["parts_appearances.csv"]
        WholeFields["name, path, preload"]
        PartFields["name, path, shared"]
    end
    EntityAlias -->|"0..1 (unique entity row)"| EntityFactories
    AppearanceAlias -->|"0..1 (whole weapon row)"| Whole
    AppearanceAlias -->|"0..1 (independent part row)"| Part
    AppearanceAlias -.->|"N:1 (preview root and Receiver claims)"| Whole
    EntityFactories -->|"N:1 (row paths)"| Ent["ResourcePath: .ent"]
    Whole -->|"N:1 (matched row paths)"| App["ResourcePath: .app"]
    Part -->|"N:1 (matched row paths)"| App
    LiveStamp["Nonzero live appearancePath"] -.->|"N:1 (observed provider stamp)"| App
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

| Key / relationship | Semantics |
| --- | --- |
| CName alias → factory row | Exact alias match within catalogue; 0..1 for unique resolution; missing or ambiguous remains unresolved |
| Multiple record aliases → same .app | N:1; Grad presets, Nue/Tamayura and shared scopes; deduplicate resource path rather than record/alias |
| Entity alias → .ent | Separate from appearance alias; generic weapon_root has no direct appearance links in inspected arrays |
| `shared` | Row metadata, not established load/residency policy |
| Live appearancePath → .app | Typed ResourcePath usable directly; alias may be absent from all sampled CSVs; no reverse filename derivation |

([E02](#e02), [D](#d), [F](#f), [J](#j), [L](#l), [O2](#o2), [P1](#p1), [Qc](#qc))

## Contextual part identity

| Context / logical part | Record relationship | Visual provider relationship |
| --- | --- | --- |
| World regular modular firearm | Receiver is independent intrinsic part | Independent catalogue provider when resolved; may be non-mesh-only or unstamped |
| Inventory preview of regular modular firearm | Receiver references root weapon record and root seed; contextual ItemID may differ in counter/flags | Root and Receiver claim the same overall provider; one stamped group, not two copies |
| World SMG Receiver | Independent logical part and resolvable catalogue alias | Stamp may be entirely absent |
| Sampled melee / Grip | World Grip is independent; preview Grip references root record | Same stamped overall group in both contexts; full descriptor parity unverified ([P](#p)) |
| Overwatch dummy Scope | Actual installed Panam_scope; DummyPart/HideInUI; no appearance alias | Overall weapon provider includes scope meshes |
| Independent scope / muzzle attachment | Own native part identity, potentially same record across weapons | Own definition; selection can differ from parent and survive transfer |

([E10](#e10), [E15](#e15), [E16](#e16), [E37](#e37), [M](#m), [N](#n), [O](#o), [Qc](#qc))

- **Unresolved:** exact cold ItemID-to-selected-definition algorithm, seed causality, global alias coverage, unstamped-part visual contribution and engine-internal assembly relationships. ([E08](#e08), [E20](#e20), [N](#n), [O](#o), [Qc](#qc))

## Evidence Index

#### D

Generic weapon_root.ent exposes no direct appearance links in its inspected arrays. ([source](../ai/weapon-appearance-evidence.md#native-d))

#### E01

Typed TweakDB getters expose ordered slot-list/preset relationships, candidate records, weights, nullable item handles and distinct placement-slot metadata. ([source](../ai/weapon-appearance-evidence.md#e01--inspect-weapon-preset-and-logical-part-records))

#### E02

Factory CSV resources expose entity/appearance alias-to-path rows and the part appearance shared flag. ([source](../ai/weapon-appearance-evidence.md#e02--enumerate-resource-factories-through-the-depot))

#### E04

Installed logical parts are enumerable through gameItemData/GetItemParts; occupied logical slots need not be separate entities. ([source](../ai/weapon-appearance-evidence.md#e04--logical-composition-generic-appearance-getters-and-visual-matching))

#### E08

Same-record owned Grad instances retain distinct definition selections and independently selected scope definitions. ([source](../ai/weapon-appearance-evidence.md#e08--two-owned-items-same-record-different-resolved-appearances))

#### E10

Overwatch scope and suppressor mesh occurrences originate in the overall weapon provider. ([source](../ai/weapon-appearance-evidence.md#e10--overwatch-provenance-and-integrated-scope))

#### E14

Player and puppet transaction lookups require their respective native ItemID values despite identical printed identity. ([source](../ai/weapon-appearance-evidence.md#e14--preview-ownershiplookup-discrepancy-reproduced-after-reboot))

#### E15

Preview entity and puppet item data agree on Receiver root substitution; player data retains independent Receiver. ([source](../ai/weapon-appearance-evidence.md#e15--owner-scoped-transaction-views-agree-with-the-previews-substituted-receiver))

#### E16

Preview Receiver root alias is found in the weapon appearance catalogue, not the scoped part catalogue. ([source](../ai/weapon-appearance-evidence.md#e16--first-live-factoryrecordprovider-joins-inventory-context))

#### E18

Overall and Receiver .app resources expose named definitions, with multiple whole-weapon definitions sharing tags. ([source](../ai/weapon-appearance-evidence.md#e18--runtime-visible-whole-grad-and-receiver-definition-catalogue))

#### E20

Two native Grad selections repeat across save reload and process restart without proving their selection/storage algorithm. ([source](../ai/weapon-appearance-evidence.md#e20--save-reload-and-process-restart-two-grad-instance-observations))

#### E35

Either single-provider preview body material change causes visual conflict; restoration removes it. ([source](../ai/weapon-appearance-evidence.md#e35--glitcher-reproduced-by-independently-changing-either-preview-body-occurrence))

#### E36

Coordinating both distinct overlapping body occurrences to the same material eliminates visual conflict without rebuilding. ([source](../ai/weapon-appearance-evidence.md#e36--coordinated-body-occurrence-material-refresh-removes-glitcher))

#### E37

Overwatch has integrated overall-provider geometry and an instantiated logical dummy scope, with equivalent world/preview composition. ([source](../ai/weapon-appearance-evidence.md#e37--overwatch-paired-worldpreview-reference-actual-dummy-scope-identity))

#### F

Native catalogue-only loads establish exact typed alias/path joins and resource token release observations. ([source](../ai/weapon-appearance-evidence.md#native-f))

#### J

Authored provider definitions expose structural binding fields and overlapping Grad body descriptors with distinct provenance. ([source](../ai/weapon-appearance-evidence.md#native-j))

#### L

Record relationships independently resolve part providers; all 417 checked K/L live mesh occurrences match corresponding authored values. ([source](../ai/weapon-appearance-evidence.md#native-l))

#### M

Native item-data paths agree on installed parts, contextual Receiver substitution, shared path claims and differing attachment definitions. ([source](../ai/weapon-appearance-evidence.md#native-m))

#### N

Owned composition is readable without weapon entity lookup; attachment definitions can persist across parents; world SMG Receiver stamps can be absent. ([source](../ai/weapon-appearance-evidence.md#native-n))

#### O

Generic tag queries returned empty; installed logical attachment and resource alias do not guarantee visual provider stamps. ([source](../ai/weapon-appearance-evidence.md#native-o))

#### O2

ELO scope alias is absent from sampled catalogues; removal/reinsertion isolates the actual runtime provider/definition group. ([source](../ai/weapon-appearance-evidence.md#native-o2))

#### P

Four melee families retain overall provider/definition and group counts in world/preview; preview Grip substitutes root record. ([source](../ai/weapon-appearance-evidence.md#native-p-melee))

#### P1

Typed observed ELO ResourcePath supports passive extraction without a catalogue alias or string path. ([source](../ai/weapon-appearance-evidence.md#native-p1))

#### Qc

All 128 comparison mesh occurrences match authored values across 11 providers/12 definitions; unstamped logical Receiver omitted and all flights retired. ([source](../ai/weapon-appearance-evidence.md#native-qc))
