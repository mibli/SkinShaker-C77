#!/usr/bin/env python3
"""Build the optional Skin Shaker Scopes (SSS) install tree locally."""

import argparse
import copy
import hashlib
import json
import re
import shlex
import shutil
import struct
import subprocess
import tempfile
import time
from collections import Counter
from pathlib import Path

PACK = Path(__file__).resolve().parent
ROOT = PACK.parents[1]
MODELS = [
    f"{kind}_{i:02}"
    for kind, n in (("long", 6), ("short", 7), ("sniper", 3))
    for i in range(1, n + 1)
]
NAMESPACE = Path("sss_custom_scopes")
PREFIX = "sss_custom_"
CLI_CALLS = Counter()
RECIPE_DIR = Path("bin/x64/plugins/cyber_engine_tweaks/mods/SkinShaker/recipes")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def depot(path):
    return str(path).replace("/", "\\")


def relative(path):
    p = Path(path.replace("\\", "/"))
    require(
        not p.is_absolute() and ".." not in p.parts and ":" not in str(p),
        f"Invalid depot path: {path}",
    )
    return p


def cname(name):
    return {"$type": "CName", "$storage": "string", "$value": name}


def value(obj):
    return obj["$value"]


def ref(path):
    return {
        "DepotPath": {"$type": "ResourcePath", "$storage": "string", "$value": depot(path)},
        "Flags": "Default",
    }


def resource(obj):
    path = obj["DepotPath"]
    require(path["$storage"] == "string", f"Unresolved depot hash: {path}")
    return relative(value(path))


def root(doc):
    return doc["Data"]["RootChunk"]


def fnv(path):
    h = 14695981039346656037
    for byte in depot(path).encode("utf-8"):
        h = ((h ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def run(cli, *args):
    cmd = [cli, *map(str, args)]
    CLI_CALLS[" ".join(map(str, args[:2] if args[0] == "convert" else args[:1]))] += 1
    print("+", shlex.join(cmd), flush=True)
    subprocess.run(cmd, check=True)


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


class Assets:
    """Extract only requested files; cache keyed by installed archive metadata."""

    def __init__(self, game, cli, cache, exports=None, refresh=False):
        self.game, self.cli, self.exports = game, cli, exports
        self.archives = sorted(
            archive_path
            for sub in ("content", "ep1")
            for archive_path in (game / "archive/pc" / sub).glob("*.archive")
        )
        if exports is None:
            require(self.archives, f"No game archives found in {game / 'archive/pc'}")
        fingerprint = [
            (str(p.resolve()), p.stat().st_size, p.stat().st_mtime_ns) for p in self.archives
        ]
        key = hashlib.sha256(json.dumps(fingerprint).encode()).hexdigest()[:16]
        self.cache = cache / key
        if refresh and self.cache.exists():
            shutil.rmtree(self.cache)
        self.index = None

    def build_index(self):
        # RDAR index: 56-byte file entries. Read only the index, not compressed assets.
        self.index = {}
        for arc in self.archives:
            with arc.open("rb") as f:
                h = f.read(40)
                require(h[:4] == b"RDAR", f"Not a game archive: {arc}")
                offset, size = struct.unpack_from("<QI", h, 8)
                f.seek(offset)
                table = f.read(28)
                require(len(table) == 28, f"Truncated RDAR index: {arc}")
                count = struct.unpack_from("<I", table, 16)[0]
                require(28 + count * 56 <= size, f"Unsupported archive index: {arc}")
                entries = f.read(count * 56)
                require(len(entries) == count * 56, f"Truncated RDAR entries: {arc}")
                for rid, _, _, _, _, _, _, digest in struct.iter_unpack("<QqIIIII20s", entries):
                    self.index.setdefault(rid, []).append((arc, digest))

    def has(self, path):
        if self.exports:
            try:
                self.export_path(path)
                return True
            except FileNotFoundError:
                return False
        if self.index is None:
            self.build_index()
        return fnv(path) in self.index

    def export_path(self, path):
        found = self.exports / Path(str(path) + ".json")
        if found.is_file():
            return found
        hits = list(self.exports.rglob(path.name + ".json"))
        if not hits:
            raise FileNotFoundError(path)
        require(len(hits) == 1, f"Ambiguous export: {path}")
        return hits[0]

    def prefetch(self, paths):
        """Populate the existing JSON cache in dependency waves.

        Hash list extraction is supported by WolvenKit CLI, but different
        versions may emit known depot paths or numeric filenames. Never guess
        by basename in a multi-file extraction. Unidentified files fall back
        to get(), which has the proven one-hash path.
        """
        if self.exports:
            return
        if self.index is None:
            self.build_index()
        groups = {}
        for path in dict.fromkeys(paths):
            dest = self.cache / Path(str(path) + ".json")
            hits = self.index.get(fnv(path), [])
            if dest.is_file() or not hits or len({digest for _, digest in hits}) != 1:
                continue
            groups.setdefault(hits[0][0], []).append(path)
        if not groups:
            return
        with tempfile.TemporaryDirectory(prefix="sss-prefetch-") as work:
            folder = Path(work)
            named = folder / "named"
            named.mkdir()
            inputs = []
            for arc_index, (arc, members) in enumerate(groups.items()):
                extracted = folder / str(arc_index)
                extracted.mkdir()
                hashes = extracted / "hashes.txt"
                hashes.write_text("".join(f"{fnv(path)}\n" for path in members), encoding="utf-8")
                raw_dir = extracted / "raw"
                raw_dir.mkdir()
                try:
                    selector = fnv(members[0]) if len(members) == 1 else hashes
                    run(self.cli, "unbundle", arc, "--hash", selector, "-o", raw_dir)
                except subprocess.CalledProcessError:
                    print(
                        f"Batch extraction unavailable for {arc.name}; using individual fallback",
                        flush=True,
                    )
                    continue
                files = [p for p in raw_dir.rglob("*") if is_cr2w(p)]
                for path in members:
                    hash_name = str(fnv(path))
                    matches = [
                        f
                        for f in files
                        if f.relative_to(raw_dir).parts[-len(path.parts) :] == path.parts
                        or f.name == hash_name
                        or f.stem == hash_name
                    ]
                    if len(members) == 1 and len(files) == 1:
                        matches = files
                    if len(matches) != 1:
                        continue
                    raw = named / f"{len(inputs):04d}_{path.name}"
                    shutil.copyfile(matches[0], raw)
                    inputs.append((raw, path))
            for group in chunks(inputs):
                output = folder / "json"
                output.mkdir(exist_ok=True)
                try:
                    run(self.cli, "convert", "serialize", *(f for f, _ in group), "-o", output)
                except subprocess.CalledProcessError:
                    print(
                        "Batch JSON conversion unavailable; using individual fallback", flush=True
                    )
                for raw, path in group:
                    exported = output / (raw.name + ".json")
                    if not exported.is_file():
                        continue
                    try:
                        doc = read_json(exported)
                        root(doc)
                    except (ValueError, KeyError, TypeError):
                        continue
                    dest = self.cache / Path(str(path) + ".json")
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    dest.write_text(json.dumps(doc), encoding="utf-8")

    def get(self, path):
        if self.exports:
            return read_json(self.export_path(path))
        dest = self.cache / Path(str(path) + ".json")
        if dest.is_file():
            return read_json(dest)
        if self.index is None:
            self.build_index()
        hits = self.index.get(fnv(path), [])
        require(hits, f"Game resource not found: {path}")
        require(
            len({digest for _, digest in hits}) == 1,
            f"Different archive versions of {path}; use --exports to select the correct one",
        )
        arc = hits[0][0]
        dest.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="scp-extract-") as work:
            folder = Path(work)
            run(self.cli, "unbundle", arc, "--hash", fnv(path), "-o", folder)
            files = [p for p in folder.rglob("*") if is_cr2w(p)]
            require(len(files) == 1, f"Expected one CR2W for {path}, got {len(files)}")
            raw = folder / "named" / path.name
            raw.parent.mkdir()
            shutil.copyfile(files[0], raw)
            out = folder / "json"
            out.mkdir()
            run(self.cli, "convert", "serialize", raw, "-o", out)
            exported = out / (path.name + ".json")
            require(exported.is_file(), f"Missing JSON export {path}")
            doc = read_json(exported)
            dest.write_text(json.dumps(doc), encoding="utf-8")
        return doc


MATERIAL_FIELDS = ("color", "roughness", "metalness")


def validate_material(spec):
    require(
        isinstance(spec, dict) and set(spec) == set(MATERIAL_FIELDS),
        "Material requires color, roughness, metalness",
    )
    require(
        isinstance(spec["color"], str) and re.fullmatch(r"#[0-9a-fA-F]{6}", spec["color"]),
        "Color must be #RRGGBB",
    )
    for prop in ("roughness", "metalness"):
        require(type(spec[prop]) in (int, float) and 0 <= spec[prop] <= 1, f"{prop} must be 0..1")
    return spec


def load_config(path, model_override=None):
    try:
        import yaml
    except ImportError as exc:
        raise ValueError(
            "Install PyYAML for the optional scope generator (python3 -m pip install PyYAML or your distro package)"
        ) from exc
    data = yaml.safe_load(path.read_text(encoding="utf-8"))
    require(
        isinstance(data, dict)
        and set(data) <= {"models", "materials", "presets", "scope_layers", "overrides"},
        "Expected models, materials, presets, scope_layers, overrides",
    )
    models = model_override if model_override is not None else data.get("models", ["short_01"])
    models = MODELS if models == "all" else models
    require(
        isinstance(models, list)
        and models
        and len(set(models)) == len(models)
        and all(m in MODELS for m in models),
        "Unknown or duplicate scope model",
    )
    presets = data.get("presets", {})
    require(isinstance(presets, dict) and presets, "At least one preset is required")
    materials = data.get("materials", {})
    require(isinstance(materials, dict), "materials must be a mapping")
    for name, material in materials.items():
        require(
            isinstance(name, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,30}", name),
            f"Invalid material name: {name}",
        )
        validate_material(material)
    scope_layers = data.get("scope_layers", {})
    require(
        isinstance(scope_layers, dict) and set(scope_layers) <= set(MODELS), "Invalid scope_layers"
    )
    overrides = data.get("overrides", {})
    require(
        isinstance(overrides, dict) and set(overrides) <= set(MODELS), "Invalid model overrides"
    )
    for model, entries in overrides.items():
        require(
            isinstance(entries, dict) and set(entries) <= set(presets),
            f"Unknown preset override for {model}",
        )
        require(all(isinstance(v, dict) for v in entries.values()), f"Invalid override for {model}")
    resolved = {}
    for model in models:
        resolved[model] = {}
        for name, cfg in presets.items():
            require(
                isinstance(name, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,30}", name),
                f"Invalid stable preset ID: {name}",
            )
            require(isinstance(cfg, dict), f"Invalid preset {name}")
            extra = overrides.get(model, {}).get(name, {})
            require("label" not in extra, "Labels must be shared across models")
            spec = {
                "label": name.replace("_", " ").title(),
                "layers": scope_layers.get(model, "auto"),
                **cfg,
                **extra,
            }
            # Backward compatible: legacy inline material values still work, and
            # inline overrides can refine a referenced material's parameters.
            material_name = spec.pop("material", None)
            if material_name is not None:
                require(
                    isinstance(material_name, str) and material_name in materials,
                    f"Unknown material: {material_name}",
                )
                spec = {**materials[material_name], **spec}
            assignments = {}
            for part in (cfg.get("layer_materials", {}), extra.get("layer_materials", {})):
                require(
                    isinstance(part, dict),
                    "layer_materials must map layer indexes to material names",
                )
                assignments.update(part)
            spec.pop("layer_materials", None)
            require(
                set(spec) == {"label", "layers", *MATERIAL_FIELDS},
                f"Invalid settings in {model}/{name}",
            )
            require(
                isinstance(spec["label"], str)
                and re.fullmatch(r"[A-Za-z0-9 _-]{1,60}", spec["label"]),
                "Invalid label",
            )
            validate_material({prop: spec[prop] for prop in MATERIAL_FIELDS})
            for index, material in assignments.items():
                require(
                    type(index) is int
                    and index >= 0
                    and isinstance(material, str)
                    and material in materials,
                    f"Invalid layer material assignment: {index}={material}",
                )
            layers = spec["layers"]
            require(
                layers == "auto"
                or (
                    isinstance(layers, list)
                    and (layers or assignments)
                    and all(type(i) is int and i >= 0 for i in layers)
                    and len(set(layers)) == len(layers)
                ),
                "layers must be auto or unique nonnegative indexes",
            )
            spec["layer_materials"] = {
                index: dict(materials[material]) for index, material in assignments.items()
            }
            resolved[model][PREFIX + name] = spec
    return resolved


def write_doc(source, path, original, chunk, data=None):
    doc = {
        "Header": copy.deepcopy(original["Header"]),
        "Data": copy.deepcopy(original["Data"] if data is None else data),
    }
    doc["Header"]["ArchiveFileName"] = depot(path)
    doc["Data"]["RootChunk"] = chunk
    require(not doc["Data"].get("EmbeddedFiles"), f"Embedded resources not supported: {path}")
    out = source / Path(str(path) + ".json")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(doc, indent=2), encoding="utf-8")
    return out


def shared_resource(source, origin, original, chunk, extension, data=None):
    """Deduplicate identical generated content with the same native origin.

    Include the full serialized Data and header, not just RGB or preset names:
    masks, texture refs, material flags and embedded handles must not alias
    dissimilar resources. Never overwrite a different payload at a shared path.
    """
    payload = copy.deepcopy(original["Data"] if data is None else data)
    payload["RootChunk"] = chunk
    key = json.dumps(
        {"origin": str(origin), "header": original["Header"], "data": payload},
        sort_keys=True,
        separators=(",", ":"),
        ensure_ascii=False,
    )
    digest = hashlib.sha256(key.encode("utf-8")).hexdigest()
    path = NAMESPACE / "shared" / (digest + extension)
    target = source / (str(path) + ".json")
    if target.exists():
        existing = read_json(target)
        header = {**original["Header"], "ArchiveFileName": depot(path)}
        require(
            existing == {"Header": header, "Data": payload}, f"Shared resource collision: {path}"
        )
    else:
        write_doc(source, path, original, chunk, data)
    return path, target


def find_look(chunk, name):
    hits = [a for a in chunk["appearances"] if value(a["Data"]["name"]) == name]
    require(len(hits) == 1, f"Expected one appearance named {name}")
    return copy.deepcopy(hits[0])


TINT_FIELDS = ("colorScale", "roughLevelsOut", "metalLevelsOut")


def existing_selection(template, layer):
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


def canonical_selection(template):
    # Choose existing, unambiguous names, independent of the source layer.
    result = []
    for field in TINT_FIELDS:
        names = [value(row["n"]) for row in root(template)["overrides"][field]]
        valid = sorted(n for n in names if n not in ("None", "") and names.count(n) == 1)
        require(valid, f"No unambiguous selector for {field}")
        result.append(valid[0])
    return tuple(result)


def tint_template(doc, spec, selection):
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


def suggest_layers(layers):
    return [
        i["layer"]
        for i in (layer_info(layer, n) for n, layer in enumerate(layers))
        if i["suggested"]
    ]


def recolor_setup(assets, source, original_path, stem, spec, tag, compact=True):
    doc = assets.get(original_path)
    chunk = copy.deepcopy(root(doc))
    require("layers" in chunk, f"Missing layers: {original_path}")
    layers = chunk["layers"]
    selected = suggest_layers(layers) if spec["layers"] == "auto" else spec["layers"]
    layer_materials = spec.get("layer_materials", {})
    selected = sorted(set(selected) | set(layer_materials))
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
        selection = existing_selection(template, layer)
        # Validate the source selectors, then use a stable private tuple for
        # shared clones. Unselected layers keep the original template/tuple.
        if compact:
            selection = canonical_selection(template)
        finish = layer_materials.get(i, spec)
        key = (path, selection, *(finish[prop] for prop in MATERIAL_FIELDS))
        if key not in templates:
            tinted = tint_template(template, finish, selection)
            if compact and tinted == root(template):
                new_path = path
            elif compact:
                new_path, file = shared_resource(source, path, template, tinted, ".mltemplate")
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
        new_setup, file = shared_resource(source, original_path, doc, chunk, ".mlsetup")
        outputs.append(file)
    else:
        new_setup = stem / "finish.mlsetup"
        outputs.append(write_doc(source, new_setup, doc, chunk))
    return new_setup, outputs


def locate_app_path(assets, model):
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
    app_path = locate_app_path(assets, model)
    app = assets.get(app_path)
    appearance, mesh_path, base_appearance = housing_component(app, model)
    mesh = assets.get(mesh_path)
    mesh_appearance = find_look(root(mesh), base_appearance)
    return app_path, app, appearance, mesh_path, mesh, mesh_appearance


def material_document(assets, mesh, entry):
    mr = root(mesh)
    if entry["isLocalInstance"]:
        mat = copy.deepcopy(mr["localMaterialBuffer"]["rawData"]["Data"]["Files"][entry["index"]])
        return mesh, mat
    mat_doc = assets.get(resource(mr["externalMaterials"][entry["index"]]))
    return mat_doc, copy.deepcopy(mat_doc["Data"])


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
                    selected = (
                        suggest_layers(layers) if spec["layers"] == "auto" else spec["layers"]
                    )
                    indices = set(selected) | set(spec.get("layer_materials", {}))
                    for index in indices:
                        templates.add(resource(layers[index]["material"]))
            except errors:
                continue
    prefetch(sorted(templates))


def inspect_model(assets, model):
    app_path, app, a, mesh_path, mesh, m = locate_scope(assets, model)
    entries = {value(entry["name"]): entry for entry in root(mesh)["materialEntries"]}
    setups = {}
    other = []
    for name in dict.fromkeys(map(value, m["Data"]["chunkMaterials"])):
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
    print(f"\n=== {report['model']} ===", flush=True)
    print(f"Mesh: {report['mesh']}")
    for setup in report["setups"]:
        print(f"Setup: {setup['setup']}")
        for mat in setup["materials"]:
            print(f"  {mat['name']}  mask: {mat['mask']}")
        print(f"  {'ID':>2}  {'AUTO':4}  {'OPACITY':>7}  {'TEMPLATE':38}  COLOR / ROUGH / METAL")
        for l in setup["layers"]:
            name = l["template"].rsplit("\\", 1)[-1]
            print(
                f"  {l['layer']:2}  {'yes' if l['suggested'] else '-':4}  {l['opacity']:7.2f}  {name:38}  {l['colorScale']} / {l['roughLevelsOut']} / {l['metalLevelsOut']}"
            )
        print(f"  Suggested layers: {setup['suggested']}")
    if report["other_materials"]:
        print(f"Non-layered materials (untouched): {', '.join(report['other_materials'])}")


def mesh_components(appearance):
    return [
        c
        for c in appearance["Data"]["components"]
        if "meshAppearance" in c
        and "mesh" in c
        and c["mesh"]["DepotPath"].get("$storage") == "string"
    ]


def direct_setups(assets, mesh, look):
    entries = {value(entry["name"]): entry for entry in root(mesh)["materialEntries"]}
    return {
        resource(v["MultilayerSetup"])
        for name in set(map(value, look["Data"]["chunkMaterials"]))
        for v in material_document(assets, mesh, entries[name])[1]["RootChunk"]["values"]
        if "MultilayerSetup" in v
    }


def is_cap(model, path):
    return re.fullmatch(rf"w_att__scope_{model}(?:_01)?_cap\.mesh", path.name) is not None


def scope_meshes(assets, model, app, appearance, primary, mesh, look):
    # Only housing and cap surfaces. Secondary eligibility requires the
    # exact primary setup, not an available colour name or a filename alone.
    setups = direct_setups(assets, mesh, look)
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
        cap_setups = direct_setups(assets, cap, cap_look)
        require(
            cap_setups and cap_setups <= setups, f"Cap uses a different material layout: {path}"
        )
        result.append((path, cap, cap_look))
    require(len(result) <= 2, f"Unexpected multiple cap resources: {model}")
    return result


def build_mesh_look(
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
                        assets, source, old_setup, stem / f"setup_{len(setups)}", spec, tag, compact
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
            mat_path, file = shared_resource(source, origin, mat_doc, mat_root, ".mi", mat)
            outputs.append(file)
        else:
            mat_path = stem / f"mat_{idx}.mi"
            outputs.append(write_doc(source, mat_path, mat_doc, mat_root, mat))
        external.append(ref(mat_path))
        new_entries.append(
            {"$type": "CMeshMaterialEntry", "index": idx, "isLocalInstance": 0, "name": new_name}
        )
    require(setups, f"No layered housing materials found for {model}")
    # Only the mesh gets a new appearance. Never add a custom definition to
    # the native .app: its appearance list is the engine's spawn pool.
    look = copy.deepcopy(m)
    look["Data"]["name"] = cname(tag)
    look["Data"]["chunkMaterials"] = names
    mesh_chunk = {
        "$type": "CMesh",
        "appearances": [look],
        "materialEntries": new_entries,
        "externalMaterials": external,
        **{k: mr[k] for k in ("resourceVersion", "cookingPlatform", "objectType")},
    }
    patch_mesh = stem / ("scope.mesh" if primary else "cap.mesh")
    outputs.append(write_doc(source, patch_mesh, mesh, mesh_chunk))
    return outputs, (patch_mesh, mesh_path)


def build_look(assets, source, model, tag, spec, compact=True):
    _, app, appearance, primary, mesh, look = locate_scope(assets, model)
    stem = NAMESPACE / model / tag
    new = appearance["Data"]
    compiled = new["compiledData"]["Data"]["Chunks"]
    outputs, patches = [], []
    for path, mesh, look in scope_meshes(assets, model, app, appearance, primary, mesh, look):

        def matching(group):
            return [
                c
                for c in group
                if c.get("mesh", {}).get("DepotPath", {}).get("$value") == depot(path)
            ]

        authored, baked = matching(new["components"]), matching(compiled)

        def signature(group):
            return sorted((value(c["name"]), value(c["meshAppearance"])) for c in group)

        require(
            authored and signature(authored) == signature(baked),
            f"Different authored/compiled components: {path}",
        )
        require(
            all(value(c["meshAppearance"]) == value(look["Data"]["name"]) for c in authored),
            f"Unexpected default mesh appearance: {path}",
        )
        primary_mesh = path == primary
        files, patch = build_mesh_look(
            assets,
            source,
            model,
            tag,
            spec,
            path,
            mesh,
            look,
            stem if primary_mesh else stem / "secondary",
            compact,
            primary_mesh,
        )
        outputs.extend(files)
        patches.append(patch)
        for c in authored + baked:
            c["meshAppearance"] = cname(tag)
    # This definition is reachable only through our own factory alias.
    new["name"] = cname(tag)
    new["visualTags"] = {"$type": "redTagList", "tags": [cname(tag)]}
    app_chunk = copy.deepcopy(root(app))
    app_chunk["appearances"] = [appearance]
    if "DismWoundConfig" in app_chunk:
        app_chunk["DismWoundConfig"]["Configs"] = []
    outputs.append(write_doc(source, stem / "scope.app", app, app_chunk))
    return outputs, patches


FACTORY = Path("base/gameplay/factories/items/weapons/parts_appearances.csv")
PRIVATE_FACTORY = NAMESPACE / "private_scope_parts.csv"


def provider_alias(model, tag):
    return f"sss_private_{model}__{tag}"


def build_factory(assets, source, specs):
    doc = assets.get(FACTORY)
    chunk = copy.deepcopy(root(doc))
    require(chunk["$type"] == "C2dArray", "Unexpected parts appearance factory type")
    for headers_key, data_key in (("headers", "data"), ("compiledHeaders", "compiledData")):
        rows = chunk.get(data_key, [])
        if data_key == "compiledData" and not rows:
            continue
        headers = chunk[headers_key]
        require(
            len(headers) == 3 and set(headers) == {"name", "path", "shared"},
            f"Unexpected factory schema: {headers}",
        )
        require(all(len(row) == len(headers) for row in rows), "Malformed factory row")
        name_col, path_col = headers.index("name"), headers.index("path")
        generated = []
        for model, tags in specs.items():
            path = depot(locate_app_path(assets, model))
            matches = [row for row in rows if row[path_col] == path]
            require(matches, f"No native factory row for {path}")
            # Native aliases may share a path; their other columns must agree.
            require(
                len({tuple(cell for i, cell in enumerate(row) if i != name_col) for row in matches})
                == 1,
                f"Ambiguous native factory metadata for {path}",
            )
            for tag in tags:
                row = copy.deepcopy(matches[0])
                row[name_col] = provider_alias(model, tag)
                row[path_col] = depot(NAMESPACE / model / tag / "scope.app")
                generated.append(row)
        chunk[data_key] = generated
    require(chunk.get("data"), "No private factory rows")
    return write_doc(source, PRIVATE_FACTORY, doc, chunk)


# Native UIIcon suffixes; no SCP records or archives are required.
ICONS = read_json(PACK / "icons.json")
TIER5 = {"long_04", "long_05", "short_06", "short_07", "sniper_01", "sniper_03"}


def attachment_records(specs):
    for model, presets in specs.items():
        require(model in MODELS, f"Unknown model: {model}")
        for suffix in ("", "_legendary") if model in TIER5 else ("",):
            base = f"w_att_scope_{model}{suffix}"
            for tag, spec in presets.items():
                yield f"Items.SSS_{base}__{tag}", f"Items.{base}", model, tag, spec["label"]


def catalogue_metadata(record, source, label):
    # Standalone typed flats, not fields of the native gamedata item schema.
    return f"{record}.skinShakerSource: {json.dumps(source)}\n{record}.skinShakerLabel: {json.dumps(label)}\n{record}.skinShakerPack: {json.dumps('SSS')}\n"


def attachment_manifest(names):
    return "SkinShaker.attachmentLookNames:\n" + "".join(
        f'  - !append-once n"{name}"\n' for name in names
    )


def attachment_icon_path(provider, tag):
    return f"undefined_{provider}_None__{tag}"


def attachment_icon_record(provider, tag, stock_icon):
    # Observed native resolver convention for an attachment with an explicit
    # private provider, no appearanceName and a sole visual tag. This is
    # authoring-time YAML only; the runtime asks the native resolver.
    name = "UIIcon." + attachment_icon_path(provider, tag)
    return f"{name}:\n  $base: UIIcon.{stock_icon}\n"


def tweak_records(specs):
    result = []
    for record, base, model, tag, label in attachment_records(specs):
        result.append(
            f"{record}:\n  $base: {base}\n"
            f"  visualTags: [ {tag} ]\n  appearanceResourceName: {provider_alias(model, tag)}\n"
            f"  iconPath: {attachment_icon_path(provider_alias(model, tag), tag)}\n"
            + catalogue_metadata(record, base, label)
        )
    # One UIIcon per physical model/finish, not per item tier. Inherit
    # the stock atlas and part until the previewer supplies actual art.
    for model, tags in specs.items():
        for tag in tags:
            result.append(attachment_icon_record(provider_alias(model, tag), tag, ICONS[model]))
    return "\n".join(result)


def manifest_records(specs):
    return attachment_manifest(record for record, *_ in attachment_records(specs))


def stage_install(install, output):
    # Copy only generated files, never delete arbitrary user directories.
    require(install.resolve() != output.resolve(), "Choose a separate staging destination")
    for path in sorted(install.rglob("*")):
        if path.is_file():
            target = output / path.relative_to(install)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
    # Remove only the previous generated filenames after the new build succeeds.
    for legacy in (
        "archive/pc/mod/SCP_CustomScopes.archive",
        "archive/pc/mod/SCP_CustomScopes.archive.xl",
        "archive/pc/mod/SSS_CustomScopes.archive.xl",
        "r6/tweaks/scp_custom_scopes.yaml",
        "archive/pc/mod/SkinChangerPlus_ScopeThumbs.archive",
        "r6/tweaks/sss_scope_stock_icons.yaml",
        (RECIPE_DIR / "sss.yaml").as_posix(),
        (RECIPE_DIR / "sss.json").as_posix(),
    ):
        if not (install / legacy).is_file():
            (output / legacy).unlink(missing_ok=True)


def is_cr2w(path):
    if not path.is_file():
        return False
    with path.open("rb") as stream:
        return stream.read(4) == b"CR2W"


def chunks(items, size=48):
    """Bound command-line length for both Linux and Windows."""
    for start in range(0, len(items), size):
        yield items[start : start + size]


def compile_sources(cli, sources, source, staging, batch=True):
    """Batch across depot directories using unique temporary file names.

    JSON headers and references retain their real depot paths. Only temporary
    filenames change; compiled binaries are restored to the exact paths
    expected by ArchiveXL before packing. Fall back to the proven directory
    batches when a CLI version cannot emit the expected flat outputs.
    """
    pairs = [(f, staging / f.relative_to(source).with_suffix("")) for f in sources]
    with tempfile.TemporaryDirectory(prefix="sss-compile-") as work:
        work = Path(work)
        for group in chunks(pairs if batch else []):
            incoming = work / "input"
            outgoing = work / "output"
            incoming.mkdir()
            outgoing.mkdir()
            inputs = []
            for i, (src, dst) in enumerate(group):
                temporary = incoming / f"{i:04d}_{src.name}"
                shutil.copyfile(src, temporary)
                inputs.append((temporary, dst))
            try:
                run(cli, "convert", "deserialize", *(f for f, _ in inputs), "-o", outgoing)
            except subprocess.CalledProcessError:
                print("Flat conversion batch failed; using directory fallback", flush=True)
            for temporary, dst in inputs:
                compiled = outgoing / temporary.with_suffix("").name
                if is_cr2w(compiled):
                    dst.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(compiled, dst)
            shutil.rmtree(incoming)
            shutil.rmtree(outgoing)

    missing = {}
    for src, dst in pairs:
        if not is_cr2w(dst):
            missing.setdefault(dst.parent, []).append((src, dst))
    for folder, group in missing.items():
        folder.mkdir(parents=True, exist_ok=True)
        try:
            run(cli, "convert", "deserialize", *(f for f, _ in group), "-o", folder)
        except subprocess.CalledProcessError:
            if len(group) == 1:
                raise
            print(f"Directory conversion failed for {folder}; retrying individually", flush=True)
        for src, dst in group:
            if not is_cr2w(dst) and len(group) > 1:
                run(cli, "convert", "deserialize", src, "-o", folder)
            require(is_cr2w(dst), f"Missing compiled resource: {dst}")


def generate_pack(args, assets, specs, work):
    import yaml

    source, staging, install = work / "source", work / "SSS_CustomScopes", work / "install"
    sources, patches = [], []
    built = {}
    skipped = {}
    for model, presets in specs.items():
        model_sources, model_patches = [], []
        try:
            for tag, spec in presets.items():
                print(f"Generating {model}: {tag}", flush=True)
                files, patch = build_look(
                    assets, source, model, tag, spec, compact=not getattr(args, "no_dedup", False)
                )
                model_sources.extend(files)
                model_patches.extend(patch)
        except (ValueError, KeyError, IndexError, OSError, subprocess.SubprocessError) as exc:
            if not args.skip_unsupported:
                raise
            skipped[model] = str(exc)
            print(f"Skipping {model}: {exc}", flush=True)
            shutil.rmtree(source / NAMESPACE / model, ignore_errors=True)
            continue
        built[model] = presets
        sources.extend(model_sources)
        patches.extend(model_patches)
    require(built, "No scopes could be generated")
    sources.append(build_factory(assets, source, built))
    total = len(sources)
    sources = list(dict.fromkeys(sources))
    # A skipped model may have emitted a shared asset before failing. Pack only
    # successful references, and keep generate-only output consistent.
    for file in (source / NAMESPACE / "shared").glob("*.json"):
        if file not in sources:
            file.unlink()
    counts = Counter(p.with_suffix("").suffix for p in sources)
    print(
        f"Unique generated resources: {len(sources)} ({', '.join(f'{k}: {v}' for k, v in sorted(counts.items()))}); "
        f"shared references deduplicated: {total - len(sources)}",
        flush=True,
    )
    if skipped:
        print(
            "WARNING: the new pack omits these models and their custom records: "
            + ", ".join(skipped),
            flush=True,
        )
    mod = install / "archive/pc/mod"
    mod.mkdir(parents=True)
    tweaks = install / "r6/tweaks"
    tweaks.mkdir(parents=True)
    (tweaks / "sss_custom_scopes.yaml").write_text(tweak_records(built), encoding="utf-8")
    (tweaks / "zzzz_skinshaker_custom_scope_names.yaml").write_text(
        manifest_records(built), encoding="utf-8"
    )
    require(
        all(
            p.name.endswith(
                (
                    ".mi.json",
                    ".mt.json",
                    ".mlsetup.json",
                    ".mltemplate.json",
                    ".mesh.json",
                    ".app.json",
                    ".csv.json",
                )
            )
            for p in sources
        ),
        "Unexpected resource in SSS build",
    )
    require(
        all(src.suffix == ".mesh" and dst.suffix == ".mesh" for src, dst in patches),
        "Only mesh patches may be registered",
    )
    (mod / "SSS_CustomScopes.archive.xl").write_text(
        yaml.safe_dump(
            {
                "factories": [depot(PRIVATE_FACTORY)],
                "resource": {"patch": {depot(src): [depot(dst)] for src, dst in patches}},
            },
            sort_keys=False,
        ),
        encoding="utf-8",
    )
    if args.generate_only:
        print(f"Generated JSON and install config: {work}")
        return
    compile_sources(args.cli, sources, source, staging, batch=not args.no_batch)
    run(args.cli, "pack", staging, "-o", mod)
    arc = mod / "SSS_CustomScopes.archive"
    require(arc.is_file() and arc.read_bytes()[:4] == b"RDAR", "Missing packed archive")
    stage_install(install, args.output)
    print(f"Generated SSS install tree: {args.output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--cli", default="wolvenkit-cli")
    parser.add_argument("--config", type=Path, default=PACK / "presets.yaml")
    parser.add_argument("--cache", type=Path, default=PACK / ".scope-cache")
    parser.add_argument(
        "--output", type=Path, default=PACK / "build", help="Generated install directory"
    )
    parser.add_argument(
        "--exports",
        type=Path,
        help="Use existing matching WolvenKit JSON exports instead of extracting",
    )
    parser.add_argument("--refresh", action="store_true")
    parser.add_argument(
        "--no-batch",
        action="store_true",
        help="Use the original per-resource extraction and directory conversion",
    )
    parser.add_argument(
        "--no-dedup",
        action="store_true",
        help="Build per-look material clones, including unchanged chunks, for comparison or troubleshooting",
    )
    parser.add_argument(
        "--generate-only",
        type=Path,
        help="Generate JSON/config without compiling; useful for debugging",
    )
    parser.add_argument("--models", help="Override config model list: all or comma-separated names")
    parser.add_argument(
        "--inspect", action="store_true", help="List layers and suggested indexes without building"
    )
    parser.add_argument("--report", type=Path, help="Write inspection results as JSON")
    parser.add_argument(
        "--skip-unsupported",
        action="store_true",
        help="Build supported models only; may omit custom item records",
    )
    args = parser.parse_args()
    models = (MODELS if args.models == "all" else args.models.split(",")) if args.models else None
    if models is not None:
        require(
            models and len(set(models)) == len(models) and all(model in MODELS for model in models),
            "Unknown or duplicate model",
        )
    assets = Assets(args.game.resolve(), args.cli, args.cache.resolve(), args.exports, args.refresh)
    if args.inspect:
        if not args.no_batch:
            prefetch_dependencies(assets, models or MODELS)
        reports = []
        for model in models or MODELS:
            try:
                report = inspect_model(assets, model)
                reports.append(report)
                print_inspection(report)
            except (ValueError, KeyError, IndexError, OSError, subprocess.SubprocessError) as exc:
                print(f"\n=== {model}: unsupported: {exc} ===", flush=True)
                reports.append({"model": model, "error": str(exc)})
        if args.report:
            args.report.parent.mkdir(parents=True, exist_ok=True)
            args.report.write_text(json.dumps(reports, indent=2), encoding="utf-8")
            print(f"Inspection report: {args.report}")
        print(f"Inspected {sum('error' not in x for x in reports)}/{len(reports)} models")
        return
    specs = load_config(args.config, models)
    if not args.no_batch:
        prefetch_dependencies(assets, specs, specs)

    if args.generate_only:
        args.generate_only.mkdir(parents=True, exist_ok=False)
        generate_pack(args, assets, specs, args.generate_only)
    else:
        with tempfile.TemporaryDirectory(prefix="sss-scope-build-") as work:
            generate_pack(args, assets, specs, Path(work))


if __name__ == "__main__":
    started = time.perf_counter()
    try:
        main()
    except (ValueError, KeyError, IndexError, OSError, subprocess.SubprocessError) as exc:
        raise SystemExit(f"Scope pack build failed: {exc}") from exc
    finally:
        counts = ", ".join(f"{key}: {count}" for key, count in sorted(CLI_CALLS.items()))
        print(
            f"WolvenKit calls: {sum(CLI_CALLS.values())} ({counts or 'none'}); elapsed: {time.perf_counter() - started:.1f}s"
        )
