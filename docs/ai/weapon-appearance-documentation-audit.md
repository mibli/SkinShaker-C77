# Weapon appearance — documentation audit

Date: 2026-12-20. Companion to the [model](weapon-appearance-model.md) and [evidence log](weapon-appearance-evidence.md). This is a deliberate adversarial review before the data-oriented refactor. The evidence remains the record of what was actually observed; the audit does not add new in-game results.

**Evidence levels:** documented = a published guide or public script API describes the feature; observed = user-run evidence E01–E12; aligned = those two agree on the limited claim; open discrepancy = an apparent conflict, incomplete relationship, measurement ambiguity or unverified interpretation. A source may document an authoring workflow, not an engine contract. The REDmod/WolvenKit authoring schema, cooked resource representation, CET/REDscript exposure and runtime state can differ. Fields may be tooling metadata, have other names/types at runtime, or be absent. Do not equate any of these possibilities with a confirmed explanation.

No new game tests, executable inspection, native code or binary decoding were performed in this review. The community guides predate some current game/mod versions. The Codeware wiki identifies itself as v1.21.0; the release page is newer. The exact installed versions in E01–E12 were not recorded. NativeDB's web interface required JavaScript and did not expose the requested method declarations to this review; therefore the native method semantics below are not independently verified here.

## What aligns with the documentation

| Relationship | Documentation | Relevant evidence |
| --- | --- | --- |
| Weapon factory alias can refer directly to the overall appearance resource rather than the root entity; separate part appearance resources also exist. | [S1], [S2] | E01–E03, E10 |
| Logical candidate/preset part records and appearance authoring are distinct. | [S2], [S3] | E01, E04 |
| Weapon appearance tags may match multiple definitions; an explicit name can narrow the authoring selection. | [S1] | E03; E08 is consistent with different selections, not proof of algorithm |
| A component selects a named appearance of its mesh; changing that is not necessarily changing the appearance definition's component composition. | [S4], [S5], [S7] | E08–E10 |
| Codeware exposes resource reads, separate inventory/photo puppets, component enumeration, lifecycle events and component appearance operations. | [S7], [S8] | E02, E06–E12 |

## Open discrepancies requiring further investigation

### D01 — Whole appearance, part definitions, and the uninspected authoring fields (high priority)

**Documented:** The standalone weapon authoring guide describes an overall appearance containing the full visual collection, separate part files, and a field labelled `preset` referencing the authored item record. The general weapon guide also describes a mesh entity linked through `baseEntity`, especially for photo mode. [S1], [S2]

**Observed:** E02/E03 enumerated overall and part resources; E10/E12 observed that Overwatch uses the overall appearance while the ordinary Grad has separate part origins. We did not record the `preset`, `baseEntity`, or equivalent fields systematically.

**Discrepancy:** The original model omits these potential relationships. Do not infer that the overall appearance is merely a template, that `preset` is a runtime selector or a guaranteed reverse link, or that `baseEntity` is the world weapon's root. The guide's statement about the whole weapon file having no linked entity and its other authoring instructions must be interpreted within their specific workflows, not universalized. REDmod/editor helpers may not be retained in cooked resources, or may have different runtime field names.

**Resolve:** Compare the same Grad/Overwatch authored exports and loaded resources, record the available public field names/types and values (including `preset`, `baseEntity`, `baseEntityType`, `partType` if exposed). Distinguish absent/not exposed/empty. Compare world, inventory, and photo mode separately. Add only verified relations; treat field availability as optional in the reader.

**Follow-up E18:** The public whole Grad and Receiver resources both report baseEntity=0, baseEntityType=Rifle Sniper, and expose resource-level preset as userdata whose contents were not resolved. partType was None and Receiver respectively. Definition-level preset was unavailable. No claim is made that the exposed preset is the authoring guide's item-reference metadata.

### D02 — Selector contract, live overrides, and randomization (high priority)

**Documented:** [S1] describes tag-based randomized selection and an explicit appearance name to disambiguate a matching tag group for custom weapon authoring.

**Observed:** E05 changed an existing item's appearance through the transaction API and obtained an invisible root; E06/E07 modified both record selectors at runtime and saw inconsistent preview results. E08 showed different stable appearances for two item identities even after restoring the record.

**Discrepancy:** This is not a direct contradiction of the authoring guide. Record authoring, changing an existing record, and changing a live item appearance through the transaction system are different operations. We have not demonstrated explicit-name precedence in an otherwise controlled newly constructed specimen, nor rule out other selection inputs. The guide also allows duplicate appearance names within an authoring resource; resource + name is a useful lookup pair, not a proven globally unique definition key.

**Resolve:** First enumerate all matches (including duplicate names/tags) and record definition occurrences. If testing later, compare isolated new specimens with tag only, matching name + tag, and non-matching name + tag under known versions without SkinShaker hooks. Retain the observed selection independently of desired selection. Do not assume a choice is seed-driven or persisted.

**Follow-up E19:** Three further internal Grad providers expose the same eleven names and empty tags, while the independent scope has a different name set and empty tags. This reinforces resource-scoped candidate coverage rather than universal propagation. Base and Barrel, and Magazine Reload and MagazineEmpty, demonstrate that public provider role labels and observed inventory slot labels are not interchangeable. Seed-driven reproducibility remains a hypothesis, not a documented formula or proof of a seed-dependent cache key.

**Follow-up E18:** Both resources enumerate the same eleven appearance names, but only the whole Grad has nonempty visual-tag arrays. The Receiver's empty arrays are available values, not missing reads. This is a useful candidate relationship, not proof of name-based propagation or explicit selection precedence.

### D03 — Cooked resource visibility and actual component definitions (high priority)

**Documented:** [S5] describes appearance components, inherited/parent appearances, component entities referenced by `partsValues`, and name-addressed `partsOverrides`. [S2] describes authored weapon component arrays. [S5] also labels the historic commonCookData workflow as removed in 2.1.

**Observed:** E03's public resource view exposed nil components, empty override/value arrays and opaque compiledData; E11's wrappers exposed component groups.

**Discrepancy:** Authoring arrays and our CET view do not expose the same information. Neither their absence nor the presence of compiledData proves where or how the engine stores components, whether overrides are applied, or that the old cookedapps cache explains our results. The historical cookedapps advice is not a current fix. We also did not establish that a group from the extraction API is a full target definition.

**Resolve:** Compare supported WolvenKit resource exports to the public resource/token and extraction data for the exact same path/name; preserve direct vs referenced components, unknowns, and incomplete status. Do not decode compiled data. A donor remains a valid fallback until coverage is demonstrated.

### D04 — TweakDB update vs runtime cache invalidation (high priority)

**Documented:** CET distinguishes setting a flat with update from setting without update and provides an explicit record update operation. [S9] The editor documentation says its changes do not survive a game restart. [S10]

**Observed:** E06/E07 used SetFlat (not SetFlatNoUpdate), got true, and fresh flat reads matched the restored values. Existing preview/world state did not always change.

**Discrepancy:** A missing explicit Update call is not a supported explanation by itself; SetFlat already documents an update. This is not a documented guarantee of entity/appearance cache invalidation. The backup was valid on the tested readback, not a demonstrated general deep-copy contract. Transient database edits and persistence of generated items are separate questions.

**Resolve:** If needed, compare flat readback with exposed typed record getters, track each update and subsequent construction with exact item/entity identity; test persistence separately on an expendable save. No repeated global writes in the production resolver.

### D05 — Lifecycle event semantics and correlation (high priority)

**Documented:** Codeware [S7] places extraction before assembly, assembly before entity ID assignment, initialization at ID assignment, and reassembly at changes to component membership. Attach can occur repeatedly; AfterAttach follows attachment completion. It offers filters by appearance resource and definition as well as entity record and template; its release notes document extraction stability fixes. [S11]

**Observed:** E11's marker-filtered extraction capture reports empty root request fields but named appearance definitions, and some groups of only one component. E06/E07/E08 show separate world and inventory entity lifecycles.

**Discrepancy:** The documented event describes entity-part extraction, not a one-to-one mapping between any particular callback/group and an owned item's final assembly. The marker filter and capped log also make absence inconclusive. The observed empty root fields do not invalidate the event or prove a missing record everywhere. No construction ordering or callback ownership contract for all firearm parts has been established.

**Resolve:** A bounded read-only trace with context, event type, sequence, available builder definition/filter and IDs, then assembled/initialized/attached snapshots, without retaining live wrappers. Distinguish original/preview, resource extraction, reassembly and entity replacement. Do not use a callback ID before its documented assignment stage.

### D06 — Component loading and refreshing are not assembly (high priority before write operations)

**Documented:** Codeware [S7] describes LoadAppearance for mesh/resource changes and RefreshAppearance for other property changes; lists supported mesh component classes and recommends adding components during assembly to initialize them correctly. The public IComponent interface also offers ChangeResource, ChangeAppearance and ResetMaterialCache, but its declarations alone do not establish which state they change or how to use them for a whole weapon. [S8] A maintainer reports crashes when appearance operations were called on detached components; a later version adds checks/logging but does not guarantee atomic safety. [S12]

**Observed:** E09 showed successful visible mesh change/restoration through LoadAppearance(true), no visual change after setting appearanceName alone, and a true return even with unchanged visuals.

**Discrepancy:** We must not infer that RefreshAppearance performs part or entity recomposition, that a boolean confirms rendering, or that an attached check alone makes an operation race-free. The optional wait parameter is a public signature, not a proven guarantee of complete rendering. appearanceName is writable (E09), so it cannot be trusted as immutable provenance after mod mutations. The additional APIs are untested possibilities, not proposed solutions.

**Resolve:** Defer write experiments until the data model is complete. Compare observed preconditions/postconditions for a known naturally attached supported component, including owner, context, membership and sampled state. Verify target mesh appearance exists; avoid detached/stale handles. Investigate assembly-stage membership separately, with known versions. No generalized write behavior from these diagnostics.

### D07 — Binding names, logical slots, and semantic role (high priority)

**Documented:** The rigging guide [S13] illustrates transform parenting for movement. Component documentation [S4] distinguishes authored component names, resource paths, and mesh appearance. The appearance guide [S5] uses component names to target overrides; the weapon guide [S2] describes conventional part filename suffixes.

**Observed:** E12 provides compatible structural binding names across distinct providers, different bindings for the ordinary muzzle brake and Overwatch suppressor, and proxy/child relationships. E01's Panam dummy and E10's overall appearance supply complementary evidence.

**Discrepancy:** Naming conventions may help discovery but are not a semantic classifier. Bind name alone is not a logical attachment slot; skinning and transform-parent fields are different relationships. A named parent candidate is not a verified unique instance, particularly in duplicated preview groups. Component origin plus binding is not sufficient to infer whether a part replaces another in every weapon. Names/suffixes and CRUIDs are not proven globally unique runtime instance IDs.

**Resolve:** Keep distinct edges for logical slot, origin, skinning, parent, and observed visual role; record unresolved parents/unknown role. Check authored definitions and actual installed parts, including independently chosen regular/iconic specimens. Require explicit evidence or authored compatibility metadata for suppressing/replacing a group, not a name heuristic alone.

### D08 — Definition membership vs what is visible (high priority for diagnostics)

**Documented:** Mesh component `chunkMask` controls submesh visibility and mesh appearances select material assignments; an authored appearance can contain additional components or hide them via overrides. [S4], [S5], [S6] The weapon guides also distinguish inventory, first-person and photo-mode validation. [S1]

**Observed:** E05/E06/E07 report invisible or flickering objects and E06 counts 77 vs 57 components, including repeats. E08/E09 show different appearance names for different levels.

**Discrepancy:** A component list is not a render list. IsEnabled, number of components, and a mesh appearance name are insufficient to establish visibility or rendering multiplicity. We did not capture chunk masks, other visibility controls or the rendered proxy/LOD selection. Flicker is compatible with overlap but does not prove a thread race or that duplicated components were all drawn.

**Resolve:** Capture exposed mask and relevant enabled/visibility fields where present (without assuming a field exists on all classes), preserve component occurrences, scope diagnostic snapshots to context/time, and compare with visual observations. Clean mod-unloaded comparison remains required before assigning fault.

### D09 — Logical item parts vs entity attachments and query semantics (medium priority)

**Documented:** [S2], [S3] support the distinction between candidate/preset records and actual item composition. The reviewed public references did not independently establish the full semantics of the transaction system's MatchVisualTag*, RefreshAttachment, GetItemInSlot or GetItemAppearance overloads.

**Observed:** E04/E05 show five occupied inner slots but nil entity lookup, no matching tags from tested calls, empty generic appearance values and an output-like zero TweakDBID after the accepted RefreshAttachment call.

**Discrepancy:** Negative results in that context do not prove these methods are useless for weapons, that parts never have separate entities, or that zero means failure/no work under all signatures. The accepted CET arity is observed; the exact public declaration and output binding semantics were not independently recovered in this audit. Actual part IDs and candidate/preset/blueprint rows describe different things, not guaranteed effective visible slot mappings.

**Resolve:** Record exact version-matched public declarations using NativeDB or exposed CET reflection and test only documented owner/argument combinations. Compare an actual entity attachment (e.g. puppet weapon) with the logical inner-part view; don't clear player slots. Keep negative results scoped to the calls tested.

**Follow-up E13–E15 (live observation model):** The world and preview have the same reported root item record/hash/seed but differ in the Receiver inner record/hash/seed. This strengthens the need to distinguish the preview weapon's own item-data view from the player's transaction-owned data; it does not establish an actual inventory mutation. Cross-context data and component provenance must be tested separately. E14 reproduced the preview/player quantity discrepancy after reboot: quantity 1 for the saved owned ID, 0 for the preview ID on the player, and 1 for the preview ID on the puppet, despite matching combined hashes. E15's complete logical observations confirmed that the puppet transaction view matches the preview entity view, whereas the correct player transaction view differs only in the Receiver identity. The precise lookup and construction semantics remain unverified.

### D10 — Identity, factory flags and completeness (medium priority)

**Follow-up E21:** The observer registered nine selected public callbacks and captured an attach-only observation for the sampled world weapon and a distinct same-item secondary entity building 10→11→57 components. Nearby zero-ID extraction group names exactly account for the added occurrences; this corroborates composition but does not prove which native builder owns them. Five Reassemble callbacks had the same observed descriptor multiset with different ordering. The role of the secondary entity and cache lifetime remain unresolved; the inventory context was unavailable. Registration and zero dropped events do not prove exhaustive lifecycle coverage.

**Follow-up E20:** Two exact observed Grad identities retain their respective military1/neon2 appearance data (including different chunk masks) across same-save reload and full game restart. Observed root selectors remain Military/None. A mistaken duplicate original capture was rejected by the hash/seed check and replaced with the correct copy. This does not isolate seed causality, persistence storage, cache keys, or mod-side restoration, and the switches/saved-finish console results were not included. Do not infer native save schema or a deterministic rolling formula from the repeatability.

**Documented:** [S1], [S2], [S7] support resource-based lookup and separately observable entities. The reviewed sources do not specify the firearm factory shared/preload semantics or the game's appearance cache key.

**Observed:** E02 records distinct factory headers/aliases and flags; E08 shows same record with different item and constituent seeds and stable different selections across new entity IDs.

**Discrepancy:** Shared may describe resource handling rather than instance sharing; this is a hypothesis, not a definition. A resource hash or combined item hash is not an immutable loaded-object identity or collision-free proof of equality. Static factory rows may also miss custom registrations; absence in the enumerated table isn't absence in the game. E08 does not distinguish an item-side selection, part-side selection, seed-derived choice or cache.

**Resolve:** Preserve exact typed identities and raw flag values; treat factory index coverage and lookup ambiguity explicitly. Compare same item and parts through session changes only if needed; do not identify cache entries from a resource suffix or hash alone. Validate independently added custom aliases before declaring the catalogue complete.

### D09 follow-up — publicly indexed transaction signatures (2026-12-20, E28)

The [REDnode game 2.5 RTTI TransactionSystem index](https://edgemodders.github.io/REDnode/game/t/gameTransactionSystem.html) lists ResetItemAppearance with owner GameObject and ItemID, no forced flag or return; RefreshAttachment with owner, **out slotID** and optional keepWorldTransform; ChangeItemAppearanceByItemID with owner, target ItemID and newItemID. This is independent declaration corroboration, not inspection of the user's loaded executable or verification of implementation semantics. D09's earlier unresolved RefreshAttachment output-parameter question now has published signature support; E05's accepted CET call remains a failed refresh, not a supported targeted slot refresh. E26/E28 match the Reset declaration but show no observed effect on either sampled Grad state. [REDnode World API](https://edgemodders.github.io/REDnode/world.html) reports a clothing-specific success after archive swap; [Equipment-EX source](https://github.com/psiberx/cp2077-equipment-ex/blob/master/scripts/Overrides/EquipmentSystem.reds) wraps the distinct EquipmentSystemPlayerData area-based reset with optional force and feet-specific reattachment. These do not prove assembled firearm semantics. No new dependency or native plugin proposed. Higher-level clothing/EQ wrappers are not a proven weapon recovery route.

## Refactor implications

- The read-only model can proceed: static authoring/record/factory information, available runtime definition metadata, actual item composition, and current component observations are separate layers. Every layer must represent unknown, unavailable and ambiguous data.
- Prefer diagnostics and matching with corroborating evidence, not inference from alias text, a single hash, name, or flag.
- D01 and D03 are the first useful read-only follow-ups; D02 and D07 inform resolution policy. D05/D06/D08 gate future runtime mutation and its postconditions. D04/D09/D10 remain explicit limits, not requirements to solve every engine detail before the reader is useful.
- Preserve the existing experimental evidence and known working behavior. No decision here authorizes changing gameplay slots, writing global selectors, adding components or removing current resource packs.

## Sources reviewed

These links refer to published community modding documentation and maintainer API documentation, not new runtime evidence. Accessed 2026-12-20.

- [S1] [ItemAdditions: Weapons](https://wiki.redmodding.org/cyberpunk-2077-modding/modding-guides/items-equipment/adding-new-items/weapons) — factory, base entity, selection, context-specific testing.
- [S2] [Standalone Weapon Appearance](https://wiki.redmodding.org/cyberpunk-2077-modding/modding-guides/items-equipment/adding-new-items/weapons/standalone-weapon-appearance) — file roles, whole appearance, preset authoring, logical part records.
- [S3] [New Iconic Weapon: Step by Step](https://wiki.redmodding.org/cyberpunk-2077-modding/modding-guides/items-equipment/adding-new-items/weapons/new-iconic-weapon-step-by-step) — record examples and initial part presets.
- [S4] [Documented Components](https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/files-and-what-they-do/components/documented-components) and [Components](https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/files-and-what-they-do/components) — names, mesh properties and masks.
- [S5] [Appearance: .app files](https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/files-and-what-they-do/file-formats/appearance-.app-files) — appearance structure, overrides, historical commonCookData note; tentative statements in the guide are not guarantees.
- [S6] [3d objects: .mesh files](https://wiki.redmodding.org/cyberpunk-2077-modding/for-mod-creators-theory/files-and-what-they-do/file-formats/3d-objects-.mesh-files) — appearances and per-chunk material mappings.
- [S7] [Codeware wiki](https://github.com/psiberx/cp2077-codeware/wiki) — public lifecycle, event targets, components, player puppets and asynchronous resource reads.
- [S8] [Codeware IComponent script interface](https://github.com/psiberx/cp2077-codeware/blob/main/scripts/Entity/IComponent.reds) — exposed method/field declarations, not implementation semantics.
- [S9] [CET TweakDB scripting reference](https://wiki.redmodding.org/scripting-cyberpunk/scripting/game-systems/tweakdb) — setters and updates.
- [S10] [CET TweakDB Editor](https://wiki.redmodding.org/cyber-engine-tweaks/console/usage-1) — transient editor changes.
- [S11] [Codeware releases](https://github.com/psiberx/cp2077-codeware/releases) — version-specific extraction/resource fixes.
- [S12] [Codeware issue #51](https://github.com/psiberx/cp2077-codeware/issues/51) — maintainer warning about detached-component load/refresh operations.
- [S13] [Rigging: Making meshes move](https://wiki.redmodding.org/cyberpunk-2077-modding/modding-guides/vehicles/boe6s-guide-new-car-from-a-to-z/rigging) — transform binding example, not weapon slot classification.
- [NativeDB](https://nativedb.red4ext.com/) — web access did not return method declarations in this review; no independent signature verification claimed.
