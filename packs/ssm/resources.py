"""Build muzzle finishes from native preloaded materials and embedded setups."""

import copy
from pathlib import Path

from packs.packlib.attachments import write_mesh_patch, write_provider
from packs.packlib.materials import recolor_setup
from packs.packlib.redjson import (
    cname,
    depot,
    find_look,
    mesh_components,
    ref,
    relative,
    require,
    resource,
    root,
    shared_resource,
    value,
)

NAMESPACE = Path("sss_custom_muzzles")


def native_app_path(model):
    """Return the native muzzle app path for a supported model."""
    stem = f"w_att__{model}"
    return Path("base/weapons/firearms/attachments/power") / stem / f"{stem}.app"


def _embedded_chunk(mesh, path):
    matches = []
    for row in mesh["Data"].get("EmbeddedFiles") or []:
        name = row["FileName"]
        if isinstance(name, dict):
            if name.get("$storage") != "string":
                continue
            name = value(name)
        if relative(name) == path:
            matches.append(row["Content"])
    require(len(matches) == 1, f"Expected exactly one embedded resource: {path}")
    return matches[0]


def _bare_document(original, chunk):
    return {
        "Header": copy.deepcopy(original["Header"]),
        "Data": {"RootChunk": copy.deepcopy(chunk), "EmbeddedFiles": []},
    }


class _SetupSource:
    """Expose just an extracted embedded setup as a standalone source document."""

    def __init__(self, assets, mesh, path):
        self.assets, self.mesh, self.path = assets, mesh, path

    def get(self, path):
        if path == self.path:
            chunk = _embedded_chunk(self.mesh, path)
            require(chunk["$type"] == "Multilayer_Setup", f"Not a setup: {path}")
            return _bare_document(self.mesh, chunk)
        return self.assets.get(path)


def _has_embedded_ref(value):
    if isinstance(value, dict):
        return ("DepotPath" in value and "Embedded" in str(value.get("Flags", ""))) or any(
            _has_embedded_ref(v) for v in value.values()
        )
    if isinstance(value, list):
        return any(_has_embedded_ref(v) for v in value)
    return False


def _build_mesh(assets, source, model, tag, finish, mesh_path, mesh, native_look):
    mr = root(mesh)
    require(
        not (
            mr.get("localMaterialInstances")
            or mr.get("externalMaterials")
            or mr.get("preloadExternalMaterials")
            or (mr.get("localMaterialBuffer") or {}).get("rawData")
        ),
        "Unexpected mixed native material storage",
    )
    entries = mr["materialEntries"]
    handles = mr["preloadLocalMaterialInstances"]
    outputs, new_entries, external, names, converted, setups = [], [], [], [], {}, {}
    for old in map(value, native_look["Data"]["chunkMaterials"]):
        if old in converted:
            names.append(converted[old])
            continue
        hits = [e for e in entries if value(e["name"]) == old]
        require(len(hits) == 1 and hits[0]["isLocalInstance"], f"Expected local material: {old}")
        index = hits[0]["index"]
        require(type(index) is int and 0 <= index < len(handles), f"Invalid material index: {old}")
        handle = copy.deepcopy(handles[index])
        material = handle["Data"]
        require(material["$type"] == "CMaterialInstance", f"Unsupported material: {old}")
        setup_fields = [v for v in material["values"] if "MultilayerSetup" in v]
        require(len(setup_fields) == 1, f"Expected one housing setup per material: {old}")
        field = setup_fields[0]
        # An external material must not reference the originating mesh's
        # embedded mask or normal. Keep that native assignment for this trial.
        other_values = [v for v in material["values"] if v is not field]
        other_fields = {k: v for k, v in material.items() if k != "values"}
        if _has_embedded_ref(other_values) or _has_embedded_ref(other_fields):
            converted[old] = cname(old)
            names.append(converted[old])
            print(f"  Retaining native material with embedded dependencies: {old}", flush=True)
            continue
        setup_ref = field["MultilayerSetup"]
        old_setup = resource(setup_ref)
        embedded = "Embedded" in str(setup_ref.get("Flags", ""))
        key = (old_setup, embedded)
        if key not in setups:
            setup_assets = _SetupSource(assets, mesh, old_setup) if embedded else assets
            new_path, files = recolor_setup(
                setup_assets,
                source,
                NAMESPACE,
                old_setup,
                NAMESPACE / model / tag,
                finish,
            )
            require(new_path != old_setup, f"No recolour change: {old_setup}")
            setups[key] = new_path
            outputs.extend(files)
        field["MultilayerSetup"] = ref(setups[key])
        require(
            not _has_embedded_ref(material),
            f"Embedded dependency remains in detached material: {old}",
        )
        idx = len(external)
        name = cname(f"{tag}_{model}_mat_{idx}")
        converted[old] = name
        names.append(name)
        mat_doc = _bare_document(mesh, material)
        mat_path, file = shared_resource(
            source, NAMESPACE, f"{mesh_path}#preload:{index}", mat_doc, material, ".mi"
        )
        outputs.append(file)
        external.append(ref(mat_path))
        new_entries.append(
            {"$type": "CMeshMaterialEntry", "index": idx, "isLocalInstance": 0, "name": name}
        )
    require(
        len(converted) == 2 and len(external) == 1 and len(setups) == 1,
        f"Expected exactly one externalizable primary and one retained native material: {mesh_path}",
    )
    patch = NAMESPACE / model / tag / "housing.mesh"
    outputs.append(
        write_mesh_patch(
            source, patch, mesh, native_look, tag, names, new_entries, external, detach=True
        )
    )
    return outputs, patch


def build_model(assets, source, model, tag, finish):
    """Write a private muzzle app and patch its housing for the selected finish."""
    app = assets.get(native_app_path(model))
    appearance = find_look(root(app), "default")
    data = appearance["Data"]
    stem = f"w_att__{model}_01.mesh"
    authored = [c for c in mesh_components(appearance) if resource(c["mesh"]).name == stem]
    require(len(authored) == 1, f"Expected one native housing: {model}")
    path = resource(authored[0]["mesh"])
    compiled = [
        c
        for c in data["compiledData"]["Data"]["Chunks"]
        if "meshAppearance" in c
        and c.get("mesh", {}).get("DepotPath", {}).get("$value") == depot(path)
    ]
    require(
        len(compiled) == 1 and value(compiled[0]["name"]) == value(authored[0]["name"]),
        "Authored/compiled housing mismatch",
    )
    require(
        all(value(c["meshAppearance"]) == "default" for c in authored + compiled),
        "Unexpected non-default native housing appearance",
    )
    mesh = assets.get(path)
    outputs, patch = _build_mesh(
        assets, source, model, tag, finish, path, mesh, find_look(root(mesh), "default")
    )
    for c in authored + compiled:
        c["meshAppearance"] = cname(tag)

    outputs.append(
        write_provider(source, NAMESPACE / model / tag / "muzzle.app", app, appearance, tag)
    )
    return outputs, (patch, path)
