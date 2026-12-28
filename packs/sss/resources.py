"""Discover native scope assemblies and build their private finishes."""

import copy
import re
from pathlib import Path

from packs.packlib.attachments import write_mesh_patch, write_provider
from packs.packlib.materials import recolor_setup
from packs.packlib.redjson import (
    cname,
    depot,
    find_look,
    mesh_components,
    ref,
    require,
    resource,
    root,
    shared_resource,
    value,
    write_doc,
)

NAMESPACE = Path("sss_custom_scopes")


def locate_app_path(assets, model):
    """Find the native app for the scope model in the base game or DLC assets."""
    candidates = [
        Path(base)
        / f"weapons/firearms/attachments/scope/w_att__scope_{model}/w_att__scope_{model}.app"
        for base in ("base", "ep1")
    ]
    hits = [path for path in candidates if assets.has(path)]
    if assets.exports and len(hits) == 2:
        # Flat exports lose the depot prefix; the DLC long_06 lives under ep1.
        hits = [hits[1] if model == "long_06" else hits[0]]
    require(len(hits) == 1, f"Cannot uniquely locate app for {model}: {hits}")
    return hits[0]


def housing_component(app, model):
    """Return the default app appearance, primary housing path and native mesh look name."""
    appearance = find_look(root(app), "default")
    valid_mesh = re.compile(rf"w_att__scope_{model}(?:_01)?\.mesh$")
    meshes = [
        (component, resource(component["mesh"]))
        for component in appearance["Data"]["components"]
        if "meshAppearance" in component
        and "mesh" in component
        and component["mesh"]["DepotPath"].get("$storage") == "string"
        and valid_mesh.fullmatch(resource(component["mesh"]).name)
    ]
    require(len(meshes) == 1, f"Unsupported housing component layout for {model}: {meshes}")
    component, mesh_path = meshes[0]
    return appearance, mesh_path, value(component["meshAppearance"])


def locate_scope(assets, model):
    """Load the stock scope app and its default housing mesh and appearance."""
    app_path = locate_app_path(assets, model)
    app = assets.get(app_path)
    appearance, mesh_path, base_appearance = housing_component(app, model)
    mesh = assets.get(mesh_path)
    mesh_appearance = find_look(root(mesh), base_appearance)
    return app_path, app, appearance, mesh_path, mesh, mesh_appearance


def material_document(assets, mesh, entry):
    """Return the source document and a copy of the material data for a mesh entry."""
    mr = root(mesh)
    if entry["isLocalInstance"]:
        mat = copy.deepcopy(mr["localMaterialBuffer"]["rawData"]["Data"]["Files"][entry["index"]])
        return mesh, mat
    mat_doc = assets.get(resource(mr["externalMaterials"][entry["index"]]))
    return mat_doc, copy.deepcopy(mat_doc["Data"])


def _direct_setups(assets, mesh, look):
    entries = {value(entry["name"]): entry for entry in root(mesh)["materialEntries"]}
    return {
        resource(v["MultilayerSetup"])
        for name in set(map(value, look["Data"]["chunkMaterials"]))
        for v in material_document(assets, mesh, entries[name])[1]["RootChunk"]["values"]
        if "MultilayerSetup" in v
    }


def is_cap(model, path):
    """Check whether the mesh path names a cap for the requested scope model."""
    return re.fullmatch(rf"w_att__scope_{model}(?:_01)?_cap\.mesh", path.name) is not None


def _scope_meshes(assets, model, appearance, primary, mesh, look):
    # Only housing and cap surfaces. Secondary eligibility requires the
    # exact primary setup, not an available colour name or a filename alone.
    setups = _direct_setups(assets, mesh, look)
    require(setups, f"No layered housing materials found for {model}")
    result = [(primary, mesh, look)]
    for path in dict.fromkeys(resource(c["mesh"]) for c in mesh_components(appearance)):
        if path == primary or not is_cap(model, path):
            continue
        base = {
            value(c["meshAppearance"])
            for c in mesh_components(appearance)
            if resource(c["mesh"]) == path
        }
        require(len(base) == 1, f"Ambiguous default cap look: {path}")
        cap = assets.get(path)
        cap_look = find_look(root(cap), next(iter(base)))
        cap_setups = _direct_setups(assets, cap, cap_look)
        require(
            cap_setups and cap_setups <= setups, f"Cap uses a different material layout: {path}"
        )
        result.append((path, cap, cap_look))
    require(len(result) <= 2, f"Unexpected multiple cap resources: {model}")
    return result


def _build_mesh_look(
    assets, source, model, tag, spec, mesh_path, mesh, m, stem, compact=True, primary=True
):
    mr = root(mesh)
    outputs = []
    entries = {value(entry["name"]): entry for entry in mr["materialEntries"]}
    names, new_entries, external, converted = [], [], [], {}
    setups = {}
    for old in map(value, m["Data"]["chunkMaterials"]):
        if old in converted:
            names.append(converted[old])
            continue
        entry = entries[old]
        mat_doc, mat = material_document(assets, mesh, entry)
        mat_root = mat["RootChunk"]
        require(
            mat_root["$type"] == "CMaterialInstance", f"Unsupported material for {model}: {old}"
        )
        changed = False
        for v in mat_root["values"]:
            if "MultilayerSetup" in v:
                old_setup = resource(v["MultilayerSetup"])
                if old_setup not in setups:
                    new_setup, files = recolor_setup(
                        assets,
                        source,
                        NAMESPACE,
                        old_setup,
                        stem / f"setup_{len(setups)}",
                        spec,
                        compact,
                    )
                    setups[old_setup] = new_setup
                    outputs.extend(files)
                if old_setup != setups[old_setup]:
                    v["MultilayerSetup"] = ref(setups[old_setup])
                    changed = True
        if compact and not changed:
            # ArchiveXL merges our custom mesh look into the original mesh.
            # Unchanged chunks can retain their original material names,
            # including embedded local glass and highlight-blocker entries.
            converted[old] = cname(old)
            names.append(converted[old])
            continue
        idx = len(new_entries)
        new_name = cname(f"{tag}_{model}{'_cap' if not primary else ''}_mat_{idx}")
        converted[old] = new_name
        names.append(new_name)
        if compact:
            origin = (
                f"{mesh_path}#local:{entry['index']}"
                if entry["isLocalInstance"]
                else resource(mr["externalMaterials"][entry["index"]])
            )
            mat_path, file = shared_resource(
                source, NAMESPACE, origin, mat_doc, mat_root, ".mi", mat
            )
            outputs.append(file)
        else:
            mat_path = stem / f"mat_{idx}.mi"
            outputs.append(write_doc(source, mat_path, mat_doc, mat_root, mat))
        external.append(ref(mat_path))
        new_entries.append(
            {"$type": "CMeshMaterialEntry", "index": idx, "isLocalInstance": 0, "name": new_name}
        )
    require(setups, f"No layered housing materials found for {model}")
    patch_mesh = stem / ("scope.mesh" if primary else "cap.mesh")
    outputs.append(write_mesh_patch(source, patch_mesh, mesh, m, tag, names, new_entries, external))
    return outputs, (patch_mesh, mesh_path)


def build_look(assets, source, model, tag, spec, compact=True):
    """Write a private scope app and material patches for its housing and eligible cap."""
    _, app, appearance, primary, primary_mesh, primary_look = locate_scope(assets, model)
    stem = NAMESPACE / model / tag
    new = appearance["Data"]
    compiled = new["compiledData"]["Data"]["Chunks"]
    outputs, patches = [], []

    def matching(group, path):
        return [
            c for c in group if c.get("mesh", {}).get("DepotPath", {}).get("$value") == depot(path)
        ]

    def signature(group):
        return sorted((value(c["name"]), value(c["meshAppearance"])) for c in group)

    for path, mesh, look in _scope_meshes(
        assets, model, appearance, primary, primary_mesh, primary_look
    ):
        authored, baked = matching(new["components"], path), matching(compiled, path)

        require(
            authored and signature(authored) == signature(baked),
            f"Different authored/compiled components: {path}",
        )
        require(
            all(value(c["meshAppearance"]) == value(look["Data"]["name"]) for c in authored),
            f"Unexpected default mesh appearance: {path}",
        )
        is_primary = path == primary
        files, patch = _build_mesh_look(
            assets,
            source,
            model,
            tag,
            spec,
            path,
            mesh,
            look,
            stem if is_primary else stem / "secondary",
            compact,
            is_primary,
        )
        outputs.extend(files)
        patches.append(patch)
        for c in authored + baked:
            c["meshAppearance"] = cname(tag)
    # This definition is reachable only through our own factory alias.
    outputs.append(write_provider(source, stem / "scope.app", app, appearance, tag))
    return outputs, patches
