"""Recolor multilayer setups and their private layer templates."""

import copy

from .presets import MATERIAL_FIELDS
from .redjson import cname, depot, ref, require, resource, root, shared_resource, value, write_doc

TINT_FIELDS = ("colorScale", "roughLevelsOut", "metalLevelsOut")


def _existing_selection(template, layer):
    chunk = root(template)
    require(chunk["$type"] == "Multilayer_LayerTemplate", "Unexpected template type")
    result = []
    for field in TINT_FIELDS:
        rows = chunk["overrides"].get(field)
        require(isinstance(rows, list) and rows, f"Missing template presets: {field}")
        name = value(layer[field])
        if name in ("None", ""):
            name = value(chunk["defaultOverrides"][field])
        require(
            sum(value(row["n"]) == name for row in rows) == 1,
            f"Template does not uniquely define {field}={name}",
        )
        result.append(name)
    return tuple(result)


def _canonical_selection(template):
    # Choose existing, unambiguous names, independent of the source layer.
    result = []
    for field in TINT_FIELDS:
        names = [value(row["n"]) for row in root(template)["overrides"][field]]
        valid = sorted(n for n in names if n not in ("None", "") and names.count(n) == 1)
        require(valid, f"No unambiguous selector for {field}")
        result.append(valid[0])
    return tuple(result)


def _tint_template(doc, spec, selection):
    chunk = copy.deepcopy(root(doc))
    require(chunk["$type"] == "Multilayer_LayerTemplate", "Unexpected template type")
    # Keep the original preset names: each modified template lives at its own
    # private path. This avoids custom name lookup/ordering issues.
    color = [int(spec["color"][i : i + 2], 16) / 255 for i in (1, 3, 5)]
    values_by_field = (color, [0.0, spec["roughness"]], [0.0, spec["metalness"]])
    for field, name, values in zip(TINT_FIELDS, selection, values_by_field, strict=False):
        rows = chunk["overrides"][field]
        matches = [row for row in rows if value(row["n"]) == name]
        require(len(matches) == 1, f"Cannot locate existing template preset: {field}={name}")
        row = matches[0]
        require(
            isinstance(row["v"], dict) and len(row["v"].get("Elements", [])) == len(values),
            f"Unsupported WolvenKit fixed-size array: {field}={name}",
        )
        row["v"]["Elements"] = values
    return chunk


def layer_info(layer, index):
    """Summarize an indexed layer, including whether automatic selection would use it."""
    # Path convention, not a geometric mask analysis. Unknown or inactive
    # surfaces are never picked automatically.
    path = (
        resource(layer["material"])
        if layer.get("material", {}).get("DepotPath", {}).get("$storage") == "string"
        else None
    )
    parts = path.parts if path else ()
    family = (
        parts[3] if len(parts) > 3 and parts[:3] == ("base", "surfaces", "materials") else "unknown"
    )
    opacity = layer.get("opacity", 1)
    color = value(layer.get("colorScale", cname("None")))
    combined = value(layer.get("overrides", cname("None")))
    suggested = (
        family in ("plastic", "metal")
        and opacity >= 0.95
        and combined in ("None", "")
        and path.name != "unused.mltemplate"
    )
    return {
        "layer": index,
        "template": depot(path) if path else "<unresolved>",
        "family": family,
        "opacity": opacity,
        "colorScale": color,
        "roughLevelsOut": value(layer.get("roughLevelsOut", cname("None"))),
        "metalLevelsOut": value(layer.get("metalLevelsOut", cname("None"))),
        "combined": combined,
        "suggested": suggested,
    }


def selected_layers(layers, spec):
    """Return sorted layer indices from a finish's selection and material assignments."""
    selection = spec["layers"]
    automatic = (
        index for index, layer in enumerate(layers) if layer_info(layer, index)["suggested"]
    )
    return sorted(
        set(automatic if selection == "auto" else selection)
        | spec.get("layer_materials", {}).keys()
    )


def recolor_setup(assets, source, namespace, original_path, stem, spec, compact=True):
    """Write a recolored setup and templates; return its depot path and generated files."""
    doc = assets.get(original_path)
    chunk = copy.deepcopy(root(doc))
    require("layers" in chunk, f"Missing layers: {original_path}")
    layers = chunk["layers"]
    selected = selected_layers(layers, spec)
    layer_materials = spec.get("layer_materials", {})
    require(
        selected,
        f"No safe automatic plastic/metal layers in {original_path}; inspect and choose layers explicitly",
    )
    require(
        max(selected) < len(layers), f"Layer index outside {original_path} ({len(layers)} layers)"
    )
    print(f"  {original_path.name}: layers {selected}", flush=True)
    outputs = []
    templates = {}
    originals = {}
    for i in selected:
        layer = layers[i]
        path = resource(layer["material"])
        require(path.name != "unused.mltemplate", f"Layer {i} of {original_path} is unused")
        require(
            value(layer.get("overrides", cname("None"))) in ("None", ""),
            f"Layer {i} uses a combined override; select explicit layers instead",
        )
        if path not in originals:
            originals[path] = assets.get(path)
        template = originals[path]
        selection = _existing_selection(template, layer)
        # Validate the source selectors, then use a stable private tuple for
        # shared clones. Unselected layers keep the original template/tuple.
        if compact:
            selection = _canonical_selection(template)
        finish = layer_materials.get(i, spec)
        key = (path, selection, *(finish[prop] for prop in MATERIAL_FIELDS))
        if key not in templates:
            tinted = _tint_template(template, finish, selection)
            if compact and tinted == root(template):
                new_path = path
            elif compact:
                new_path, file = shared_resource(
                    source, namespace, path, template, tinted, ".mltemplate"
                )
                outputs.append(file)
            else:
                new_path = stem / f"template_{len(templates)}.mltemplate"
                outputs.append(write_doc(source, new_path, template, tinted))
            templates[key] = new_path
        if templates[key] != path:
            layer["material"] = ref(templates[key])
        for field, name in zip(TINT_FIELDS, selection, strict=False):
            layer[field] = cname(name)
    if compact and chunk == root(doc):
        return original_path, outputs
    if compact:
        new_setup, file = shared_resource(source, namespace, original_path, doc, chunk, ".mlsetup")
        outputs.append(file)
    else:
        new_setup = stem / "finish.mlsetup"
        outputs.append(write_doc(source, new_setup, doc, chunk))
    return new_setup, outputs
