#!/usr/bin/env python3
"""Experimental private-provider gold silencer pack; build on the owner's game data.

The patch uses standalone .mi files, like the proven scope pack.
Native materials with embedded mask/normal dependencies are reused by
name instead of copied to standalone materials. No geometry or embedded
texture payload is included, and no SkinShaker runtime integration yet.
"""

import argparse
import copy
import importlib.util
import shutil
import subprocess
import tempfile
from pathlib import Path

PACK = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("scope_pack", PACK / "generate.py")
pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)

NAMESPACE = Path("sss_custom_muzzles")
# This is a private import of the existing offline generator helpers.
pack.NAMESPACE = NAMESPACE
FACTORY = NAMESPACE / "private_muzzle_parts.csv"
TAG = "sss_custom_pimp"
FINISH = {"color": "#D4AF37", "roughness": 0.35, "metalness": 1.0, "layers": "auto"}
MODELS = tuple(f"power_{i:02}" for i in range(2, 5))
# Verified native attachment scan (2026-12-22).
ICONS = {"power_02": "silencer_1", "power_03": "silencer_3", "power_04": "silencer_4"}
ARCHIVE = "SSS_CustomMuzzles_Experimental"


def provider(model):
    stem = f"w_att__{model}"
    return Path("base/weapons/firearms/attachments/power") / stem / f"{stem}.app"


def alias(model):
    return f"sss_private_{model}__{TAG}"


def item(model):
    return f"Items.SSS_w_silencer_{model[-2:]}__{TAG}"


def embedded_chunk(mesh, path):
    matches = []
    for row in mesh["Data"].get("EmbeddedFiles") or []:
        name = row["FileName"]
        if isinstance(name, dict):
            if name.get("$storage") != "string":
                continue
            name = pack.value(name)
        if pack.relative(name) == path:
            matches.append(row["Content"])
    pack.require(len(matches) == 1, f"Expected exactly one embedded resource: {path}")
    return matches[0]


def bare_document(original, chunk):
    return {
        "Header": copy.deepcopy(original["Header"]),
        "Data": {"RootChunk": copy.deepcopy(chunk), "EmbeddedFiles": []},
    }


class SetupSource:
    """Expose just an extracted embedded setup as a standalone source document."""

    def __init__(self, assets, mesh, path):
        self.assets, self.mesh, self.path = assets, mesh, path

    def get(self, path):
        if path == self.path:
            chunk = embedded_chunk(self.mesh, path)
            pack.require(chunk["$type"] == "Multilayer_Setup", f"Not a setup: {path}")
            return bare_document(self.mesh, chunk)
        return self.assets.get(path)


def has_embedded_ref(value):
    if isinstance(value, dict):
        return ("DepotPath" in value and "Embedded" in str(value.get("Flags", ""))) or any(
            has_embedded_ref(v) for v in value.values()
        )
    if isinstance(value, list):
        return any(has_embedded_ref(v) for v in value)
    return False


def build_mesh(assets, source, model, mesh_path, mesh, native_look):
    mr = pack.root(mesh)
    pack.require(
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
    for old in map(pack.value, native_look["Data"]["chunkMaterials"]):
        if old in converted:
            names.append(converted[old])
            continue
        hits = [e for e in entries if pack.value(e["name"]) == old]
        pack.require(
            len(hits) == 1 and hits[0]["isLocalInstance"], f"Expected local material: {old}"
        )
        index = hits[0]["index"]
        pack.require(
            type(index) is int and 0 <= index < len(handles), f"Invalid material index: {old}"
        )
        handle = copy.deepcopy(handles[index])
        material = handle["Data"]
        pack.require(material["$type"] == "CMaterialInstance", f"Unsupported material: {old}")
        setup_fields = [v for v in material["values"] if "MultilayerSetup" in v]
        pack.require(len(setup_fields) == 1, f"Expected one housing setup per material: {old}")
        field = setup_fields[0]
        # An external material must not reference the originating mesh's
        # embedded mask or normal. Keep that native assignment for this trial.
        other_values = [v for v in material["values"] if v is not field]
        other_fields = {k: v for k, v in material.items() if k != "values"}
        if has_embedded_ref(other_values) or has_embedded_ref(other_fields):
            converted[old] = pack.cname(old)
            names.append(converted[old])
            print(f"  Retaining native material with embedded dependencies: {old}", flush=True)
            continue
        ref = field["MultilayerSetup"]
        old_setup = pack.resource(ref)
        embedded = "Embedded" in str(ref.get("Flags", ""))
        key = (old_setup, embedded)
        if key not in setups:
            setup_assets = SetupSource(assets, mesh, old_setup) if embedded else assets
            setup_doc = setup_assets.get(old_setup)
            layers = pack.root(setup_doc)["layers"]
            # includes opaque rubber/plastic path families
            chosen = pack.suggest_layers(layers)
            pack.require(chosen, f"No opaque housing layers: {old_setup}")
            new_path, files = pack.recolor_setup(
                setup_assets,
                source,
                old_setup,
                NAMESPACE / model / TAG,
                {**FINISH, "layers": chosen},
                TAG,
            )
            pack.require(new_path != old_setup, f"No recolour change: {old_setup}")
            setups[key] = new_path
            outputs.extend(files)
        field["MultilayerSetup"] = pack.ref(setups[key])
        pack.require(
            not has_embedded_ref(material),
            f"Embedded dependency remains in detached material: {old}",
        )
        idx = len(external)
        name = pack.cname(f"{TAG}_{model}_mat_{idx}")
        converted[old] = name
        names.append(name)
        mat_doc = bare_document(mesh, material)
        mat_path, file = pack.shared_resource(
            source, f"{mesh_path}#preload:{index}", mat_doc, material, ".mi"
        )
        outputs.append(file)
        external.append(pack.ref(mat_path))
        new_entries.append(
            {"$type": "CMeshMaterialEntry", "index": idx, "isLocalInstance": 0, "name": name}
        )
    pack.require(
        len(converted) == 2 and len(external) == 1 and len(setups) == 1,
        f"Expected exactly one externalizable primary and one retained native material: {mesh_path}",
    )
    look = copy.deepcopy(native_look)
    look["Data"]["name"] = pack.cname(TAG)
    look["Data"]["chunkMaterials"] = names
    # Keep only material patch data. In particular no native geometry, mask,
    # texture, nor embedded setup payload is reproduced in this patch.
    chunk = {
        "$type": "CMesh",
        "appearances": [look],
        "materialEntries": new_entries,
        "externalMaterials": external,
        **{k: mr[k] for k in ("resourceVersion", "cookingPlatform", "objectType")},
    }
    patch = NAMESPACE / model / TAG / "housing.mesh"
    outputs.append(pack.write_doc(source, patch, mesh, chunk, bare_document(mesh, chunk)["Data"]))
    return outputs, patch


def build_model(assets, source, model):
    app = assets.get(provider(model))
    appearance = pack.find_look(pack.root(app), "default")
    data = appearance["Data"]
    stem = f"w_att__{model}_01.mesh"
    authored = [
        c for c in pack.mesh_components(appearance) if pack.resource(c["mesh"]).name == stem
    ]
    pack.require(len(authored) == 1, f"Expected one native housing: {model}")
    path = pack.resource(authored[0]["mesh"])
    compiled = [
        c
        for c in data["compiledData"]["Data"]["Chunks"]
        if "meshAppearance" in c
        and c.get("mesh", {}).get("DepotPath", {}).get("$value") == pack.depot(path)
    ]
    pack.require(
        len(compiled) == 1 and pack.value(compiled[0]["name"]) == pack.value(authored[0]["name"]),
        "Authored/compiled housing mismatch",
    )
    pack.require(
        all(pack.value(c["meshAppearance"]) == "default" for c in authored + compiled),
        "Unexpected non-default native housing appearance",
    )
    mesh = assets.get(path)
    outputs, patch = build_mesh(
        assets, source, model, path, mesh, pack.find_look(pack.root(mesh), "default")
    )
    for c in authored + compiled:
        c["meshAppearance"] = pack.cname(TAG)
    data["name"] = pack.cname(TAG)
    data["visualTags"] = {"$type": "redTagList", "tags": [pack.cname(TAG)]}
    app_chunk = copy.deepcopy(pack.root(app))
    app_chunk["appearances"] = [appearance]
    if "DismWoundConfig" in app_chunk:
        app_chunk["DismWoundConfig"]["Configs"] = []
    outputs.append(pack.write_doc(source, NAMESPACE / model / TAG / "muzzle.app", app, app_chunk))
    return outputs, (patch, path)


def build_factory(assets, source, models):
    doc = assets.get(pack.FACTORY)
    chunk = copy.deepcopy(pack.root(doc))
    pack.require(chunk["$type"] == "C2dArray", "Unexpected parts factory type")
    for headers_key, data_key in (("headers", "data"), ("compiledHeaders", "compiledData")):
        rows = chunk.get(data_key, [])
        if data_key == "compiledData" and not rows:
            continue
        headers = chunk[headers_key]
        pack.require(
            len(headers) == 3 and set(headers) == {"name", "path", "shared"},
            "Unexpected factory columns",
        )
        n, p = headers.index("name"), headers.index("path")
        generated = []
        for model in models:
            hits = [
                r for r in rows if r[n] == f"w_att__{model}" and r[p] == pack.depot(provider(model))
            ]
            pack.require(len(hits) == 1, f"Missing or ambiguous native provider row: {model}")
            row = copy.deepcopy(hits[0])
            row[n] = alias(model)
            row[p] = pack.depot(NAMESPACE / model / TAG / "muzzle.app")
            generated.append(row)
        chunk[data_key] = generated
    return pack.write_doc(source, FACTORY, doc, chunk)


def build_sources(assets, work, models):
    import yaml

    source, install = work / "source", work / "install"
    sources, patches = [], []
    for model in models:
        files, patch = build_model(assets, source, model)
        sources.extend(files)
        patches.append(patch)
    sources.append(build_factory(assets, source, models))
    mod, tweaks = install / "archive/pc/mod", install / "r6/tweaks"
    mod.mkdir(parents=True)
    tweaks.mkdir(parents=True)
    (mod / (ARCHIVE + ".archive.xl")).write_text(
        yaml.safe_dump(
            {
                "factories": [pack.depot(FACTORY)],
                "resource": {"patch": {pack.depot(src): [pack.depot(dst)] for src, dst in patches}},
            },
            sort_keys=False,
        ),
        encoding="utf-8",
    )
    (tweaks / "sss_custom_muzzles_experimental.yaml").write_text(
        "\n".join(
            f"{item(model)}:\n  $base: Items.w_silencer_{model[-2:]}\n"
            f"  visualTags: [ {TAG} ]\n  appearanceResourceName: {alias(model)}\n"
            f"  iconPath: {pack.attachment_icon_path(alias(model), TAG)}\n"
            + pack.catalogue_metadata(item(model), f"Items.w_silencer_{model[-2:]}", "Pimp")
            + "\n"
            + pack.attachment_icon_record(alias(model), TAG, ICONS[model])
            for model in models
        ),
        encoding="utf-8",
    )
    (tweaks / "zzzz_skinshaker_custom_muzzle_names.yaml").write_text(
        pack.attachment_manifest(item(model) for model in models), encoding="utf-8"
    )
    return list(dict.fromkeys(sources)), source, install


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--cli", default="wolvenkit-cli")
    parser.add_argument("--cache", type=Path, default=PACK / ".scope-cache")
    parser.add_argument("--exports", type=Path)
    parser.add_argument(
        "--models", default="power_02", help="comma-separated power_02 through power_04, or all"
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=PACK / "build-muzzles",
        help="separate install tree (generated files are replaced on rebuild)",
    )
    parser.add_argument(
        "--generate-only", type=Path, help="write JSON/config to a new directory without compiling"
    )
    args = parser.parse_args()
    models = MODELS if args.models == "all" else args.models.split(",")
    pack.require(
        models and len(set(models)) == len(models) and all(m in MODELS for m in models),
        "Unknown or duplicate silencer",
    )
    assets = pack.Assets(args.game.resolve(), args.cli, args.cache.resolve(), args.exports)
    if args.generate_only:
        args.generate_only.mkdir(parents=True, exist_ok=False)
        build_sources(assets, args.generate_only, models)
        print(f"Generated JSON/config: {args.generate_only}")
        return
    with tempfile.TemporaryDirectory(prefix="build") as work:
        work = Path(work)
        sources, source, install = build_sources(assets, work, models)
        staging = work / ARCHIVE
        pack.compile_sources(args.cli, sources, source, staging)
        mod = install / "archive/pc/mod"
        pack.run(args.cli, "pack", staging, "-o", mod)
        arc = mod / (ARCHIVE + ".archive")
        pack.require(arc.is_file() and arc.read_bytes()[:4] == b"RDAR", "Missing packed archive")
        # Only overwrite generated files after successful compilation and packing.
        shutil.copytree(install, args.output, dirs_exist_ok=True)
        print(f"Experimental muzzle install tree: {args.output}")
        print(f"Archive bytes: {arc.stat().st_size}")


if __name__ == "__main__":
    try:
        main()
    except (
        ValueError,
        KeyError,
        TypeError,
        IndexError,
        OSError,
        subprocess.SubprocessError,
    ) as exc:
        raise SystemExit(f"Muzzle pack build failed: {exc}") from exc
