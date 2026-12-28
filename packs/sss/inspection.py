"""Inspect native scope layers and prefetch assets for inspection and builds."""

import subprocess

from packs.packlib.materials import layer_info, selected_layers
from packs.packlib.redjson import depot, find_look, mesh_components, require, resource, root, value

from .resources import housing_component, is_cap, locate_app_path, locate_scope, material_document


def prefetch_dependencies(assets, models, specs=None):
    """Discover each dependency layer in order; keep validation in build_look."""
    if assets.exports:
        return
    errors = (ValueError, KeyError, IndexError, TypeError, OSError, subprocess.SubprocessError)

    def prefetch(paths):
        try:
            assets.prefetch(paths)
        except errors as exc:
            print(f"Prefetch unavailable ({exc}); using individual fallback", flush=True)

    apps, meshes, materials, setups = {}, {}, set(), {}
    for model in models:
        try:
            apps[model] = locate_app_path(assets, model)
        except errors:
            continue
    prefetch(apps.values())

    for model, path in apps.items():
        try:
            a, mesh, appearance = housing_component(assets.get(path), model)
            meshes[(model, mesh)] = (mesh, appearance)
            if specs is not None:
                for c in mesh_components(a):
                    cap = resource(c["mesh"])
                    if is_cap(model, cap):
                        meshes[(model, cap)] = (cap, value(c["meshAppearance"]))
        except errors:
            continue
    prefetch(path for path, _ in meshes.values())

    loaded = {}
    for key, (path, appearance) in meshes.items():
        try:
            mesh = assets.get(path)
            chunk = root(mesh)
            look = find_look(chunk, appearance)
            entries = {value(entry["name"]): entry for entry in chunk["materialEntries"]}
            used = [
                entries[name] for name in dict.fromkeys(map(value, look["Data"]["chunkMaterials"]))
            ]
            for entry in used:
                if not entry["isLocalInstance"]:
                    materials.add(resource(chunk["externalMaterials"][entry["index"]]))
            loaded[key] = (mesh, used)
        except errors:
            continue
    prefetch(sorted(materials))

    for key, (mesh, entries) in loaded.items():
        try:
            paths = set()
            for entry in entries:
                _, material = material_document(assets, mesh, entry)
                for field in material["RootChunk"]["values"]:
                    if "MultilayerSetup" in field:
                        paths.add(resource(field["MultilayerSetup"]))
            setups.setdefault(key[0], set()).update(paths)
        except errors:
            continue
    prefetch(sorted(set().union(*setups.values())))
    if specs is None:
        return

    templates = set()
    for model, paths in setups.items():
        for path in paths:
            try:
                layers = root(assets.get(path))["layers"]
                for spec in specs[model].values():
                    for index in selected_layers(layers, spec):
                        templates.add(resource(layers[index]["material"]))
            except errors:
                continue
    prefetch(sorted(templates))


def inspect_model(assets, model):
    """Return a report of the stock housing's setups, masks and selectable layers."""
    app_path, _, _, mesh_path, mesh, look = locate_scope(assets, model)
    entries = {value(entry["name"]): entry for entry in root(mesh)["materialEntries"]}
    setups = {}
    other = []
    for name in dict.fromkeys(map(value, look["Data"]["chunkMaterials"])):
        _, mat = material_document(assets, mesh, entries[name])
        chunk = mat["RootChunk"]
        require(chunk["$type"] == "CMaterialInstance", f"Unsupported material for {model}: {name}")
        values = {
            k: v[k]
            for v in chunk["values"]
            for k in ("MultilayerSetup", "MultilayerMask")
            if k in v
        }
        if "MultilayerSetup" not in values:
            other.append(name)
            continue
        path = resource(values["MultilayerSetup"])
        mask = None
        if "MultilayerMask" in values:
            mask_ref = values["MultilayerMask"]["DepotPath"]
            mask = (
                value(mask_ref)
                if mask_ref.get("$storage") == "string"
                else f"hash:{value(mask_ref)}"
            )
        if path not in setups:
            layers = root(assets.get(path))["layers"]
            info = [layer_info(layer, i) for i, layer in enumerate(layers)]
            setups[path] = {
                "setup": depot(path),
                "materials": [],
                "layers": info,
                "suggested": [x["layer"] for x in info if x["suggested"]],
            }
        setups[path]["materials"].append({"name": name, "mask": mask})
    require(setups, f"No layered housing materials found for {model}")
    return {
        "model": model,
        "app": depot(app_path),
        "mesh": depot(mesh_path),
        "setups": list(setups.values()),
        "other_materials": other,
    }


def print_inspection(report):
    """Print one scope layer report for interactive inspection."""
    print(f"\n=== {report['model']} ===", flush=True)
    print(f"Mesh: {report['mesh']}")
    for setup in report["setups"]:
        print(f"Setup: {setup['setup']}")
        for mat in setup["materials"]:
            print(f"  {mat['name']}  mask: {mat['mask']}")
        print(f"  {'ID':>2}  {'AUTO':4}  {'OPACITY':>7}  {'TEMPLATE':38}  COLOR / ROUGH / METAL")
        for layer in setup["layers"]:
            name = layer["template"].rsplit("\\", 1)[-1]
            print(
                f"  {layer['layer']:2}  {'yes' if layer['suggested'] else '-':4}  "
                f"{layer['opacity']:7.2f}  {name:38}  "
                f"{layer['colorScale']} / {layer['roughLevelsOut']} / {layer['metalLevelsOut']}"
            )
        print(f"  Suggested layers: {setup['suggested']}")
    if report["other_materials"]:
        print(f"Non-layered materials (untouched): {', '.join(report['other_materials'])}")
