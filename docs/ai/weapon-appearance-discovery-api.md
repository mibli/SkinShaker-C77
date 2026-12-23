# Structured appearance discovery — first passive API slice

2026-12-21. Companion to [discovery evidence](weapon-appearance-discovery-experiments.md), [observation](weapon-appearance-observation.md) and [reconciliation](weapon-appearance-reconciliation.md). Offline fixture-tested; in-game CET validation pending. Existing native extraction service, human reports, intervention gate and active workers are unchanged. No new REDscript changes, hooks, resource loads, persistence, queue or application route in this slice.

## Assembly evidence route

`IronFixer.extractionProbe.snapshot()` returns `ironfixer-extraction-v1`, a plain value-only capture of existing bounded native observations. Stop a manually armed watcher before exporting; it is non-atomic and does not disarm itself. It preserves rows, component occurrences, record validity/equality samples, exact-path first load/postload observations, counters, wrapper metadata, item identity and template/assembly identity. Native script row refs, entities, components, CNames, ResourceTokens, ItemIDs and WorldTransform objects are not retained. Names retain available key/label observations; uint64 values are decimal strings, including zero; unavailable values are not false. `meshObserved=false` means the current native probe did not measure detailed mesh fields for that component, not that it has no mesh. A missing resource phase is unavailable in this report, not evidence of an unloaded resource. Resource presence is not visual readiness. The current native component fields and bounds remain unchanged.

`IronFixer.discovery.correlate(snapshot, baselineRow, extractRows, liveRow)` compares explicit one-based row indices in the value-only snapshot. For the five-row E-D13/E-D14 pattern use `1, {2,3}, 4` or `1, {2,3}, 5` after verifying row phases/identities. The comparison requires AfterAttachExactItem and ReassembleExactItem with the same reported nonzero entity, item hash, record, seed and template (optional counter/flags retained), explicit ExtractCandidate rows with matching template, no conflicting nonzero entity ID and no claimed ItemID. Each selected group retains its definition name/key and all projected component occurrences. The multiset counts full shared native observations: name/class/CRUID, enabled status, mesh-observed flag, mesh hash/appearance, mask, LOD, skin/parent fields, reported transform when measured. Null or unobserved required fields fail closed. Origin and component resource-reference presence remain observations in the input, excluded from comparison because they can change between stages. Incomplete non-skinned fields are not inferred. A repeated row is not silently deduplicated; selecting the same row index twice is rejected. Compare the selected baseline + selected extract rows against the selected live row without interpreting order or mapping individual occurrences. `descriptor-correspondence` is neither exclusive attribution nor an executable reconciliation recipe. Group attribution and operation readiness remain explicitly unresolved/not-assessed. `descriptor-mismatch` retains missing/extra multisets; `incomplete` is not a negative result about the underlying appearance. This is a selected-observations-only comparison, never a proof of complete callback coverage.

Example, after a targeted run:

```lua
ifX=GetMod("IronFixer").extractionProbe; print(ifX.stop()); ifDiscoverySnapshot=ifX.snapshot()
```

```lua
local i=GetMod("IronFixer"); print(RedFunc.SetClipboardText(i.model.format(i.discovery.correlate(ifDiscoverySnapshot,1,{2,3},5))))
```

Only use indices after inspecting the actual run; these numbers are an example, not a lifecycle invariant.

## Live mesh evidence route

`IronFixer.model.meshCatalogue(entity, expectedEntityID, expectedItemHash, hashes)` observes already-assigned resources for explicitly selected exact mesh hashes (up to 16 distinct hashes, decimal strings or exact integer values). It guards the provided live entity identity and attachment; the caller must select the correct context. It reports occurrence indices, existing component descriptors and `meshResource.appearances` name and chunk-material observations, preserving repeated occurrences, duplicate names, sparse/unreadable values. Do not equate catalogue presence with valid material definitions, visual success, or complete coverage. A missing candidate is not a resource-existence statement; inaccessible mesh or occurrence fields are reported. This explicitly does not request, refresh, mutate or save anything, or infer logical slot ownership from a mesh name. Exact `entity` is caller-owned for the duration of the call only; snapshots are plain values.

E-D15 observed `sss_custom_matte_black` on the naturally initialized sniper_01 housing mesh, while a second native pimp2-selectable mesh lacked that custom name. The user observed incomplete cosmetic coverage. Treat named mesh appearance availability, declared material chunk content and actual visual outcome as separate facts. New pack authoring/coverage tests are separate from discovery.

## Tests and next work

Extend real native tests after this Lua update: export a completed extraction run, compare specifically selected groups with both exact reassembly rows, inspect live mesh catalogue and compare against existing human reports. Verify this additional CET read surface does not alter prior runtime behavior. Before committing to the production refactor, agree with the maintainer on the proposed approach and research inventory assembly boundaries (including whether a donor can be assembled without replacing the visible preview). Then normalize observed provenance alongside definitions and logical parts and establish donor-disposal/reconstruction independence. Define explicit ambiguity and availability policy before adding caches or reusing discovered recipes in the reconciliation planner. Keep eligibility of requested looks independent of whether an executable recipe has been validated. Persistence, invalidation, natural reapplication, and forced refresh remain separate future controls.
