# Weapon appearance references

```mermaid
flowchart TD
    subgraph Records["weapon-record-relations.md"]
        direction TB
        Item["Owner-scoped ItemID / installed parts"]
        Alias["Item record appearance aliases"]
        Item -->|"N:1 (identities to item record)"| Alias
    end
    subgraph Providers["appearance-provider-relations.md"]
        direction TB
        App["Provider: ResourcePath (.app)"]
        Def["Recipe: ResourcePath + definition CName"]
        App -->|"1:N (named definitions)"| Def
    end
    subgraph Lifecycle["entity-assembly-lifecycle.md"]
        direction TB
        Live["Live stamped component occurrences"]
        Assembly["Owner-scoped world / preview assembly"]
        Live -->|"N:1 (owner per occurrence)"| Assembly
    end
    Alias -->|"N:1 (resolved provider paths)"| App
    Def -.->|"1:N (observed descriptor correspondence)"| Live
    Live -.->|"N:1 (observed provider stamp)"| App
```

**Diagram Legend:** solid = direct structural/data edge; dashed = contextual/runtime-observed edge

| Reference | Scope |
| --- | --- |
| [weapon-record-relations.md](weapon-record-relations.md) | Item identity, installed composition, TweakDB relationships, factory resolution |
| [appearance-provider-relations.md](appearance-provider-relations.md) | Provider/definition keys, authored and live occurrence provenance, overlap coordination |
| [entity-assembly-lifecycle.md](entity-assembly-lifecycle.md) | World/preview lifecycle, material overrides, async extraction and resource retirement |
