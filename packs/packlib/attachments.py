"""Author private attachment providers, mesh patches, and catalogue records."""

import copy
import json
from dataclasses import dataclass
from pathlib import Path

from .redjson import cname, depot, require, root, write_doc

NATIVE_FACTORY = Path("base/gameplay/factories/items/weapons/parts_appearances.csv")


@dataclass(frozen=True)
class PrivateProvider:
    """Map a generated factory alias to its private app and native source row."""

    alias: str
    app: Path
    native_app: Path
    native_alias: str | None = None


def provider_alias(model, tag):
    """Return the private factory alias for a model and visual tag."""
    return f"sss_private_{model}__{tag}"


def write_factory(assets, source, path, providers):
    """Write a private factory by copying the native metadata of each provider."""
    doc = assets.get(NATIVE_FACTORY)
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
        name_col, path_col, shared_col = (headers.index(key) for key in ("name", "path", "shared"))
        generated = []

        for provider in providers:
            native_path = depot(provider.native_app)
            matches = [row for row in rows if row[path_col] == native_path]

            if provider.native_alias is not None:
                matches = [row for row in matches if row[name_col] == provider.native_alias]
                require(
                    len(matches) == 1, f"Missing or ambiguous native provider row: {native_path}"
                )

            require(matches, f"No native factory row for {native_path}")
            # Several stock aliases may refer to the same app with identical metadata.
            require(
                len({row[shared_col] for row in matches}) == 1,
                f"Ambiguous native factory metadata for {native_path}",
            )
            row = copy.deepcopy(matches[0])
            row[name_col] = provider.alias
            row[path_col] = depot(provider.app)
            generated.append(row)

        chunk[data_key] = generated

    require(chunk.get("data"), "No private factory rows")
    return write_doc(source, path, doc, chunk)


def write_provider(source, path, app, appearance, tag):
    """Write a standalone app containing just the supplied private appearance."""
    appearance = copy.deepcopy(appearance)
    appearance["Data"]["name"] = cname(tag)
    appearance["Data"]["visualTags"] = {"$type": "redTagList", "tags": [cname(tag)]}
    chunk = copy.deepcopy(root(app))
    chunk["appearances"] = [appearance]

    if "DismWoundConfig" in chunk:
        chunk["DismWoundConfig"]["Configs"] = []

    return write_doc(source, path, app, chunk)


def write_mesh_patch(source, path, mesh, look, tag, names, entries, external, *, detach=False):
    """Write a material-only mesh patch; detach it from embedded data when requested."""
    look = copy.deepcopy(look)
    look["Data"]["name"] = cname(tag)
    look["Data"]["chunkMaterials"] = names
    native = root(mesh)
    chunk = {
        "$type": "CMesh",
        "appearances": [look],
        "materialEntries": entries,
        "externalMaterials": external,
        **{key: native[key] for key in ("resourceVersion", "cookingPlatform", "objectType")},
    }
    data = {"RootChunk": chunk, "EmbeddedFiles": []} if detach else None
    return write_doc(source, path, mesh, chunk, data)


def _icon_path(provider, tag):
    # Native resolver convention for an explicit provider, no appearanceName,
    # and a sole visual tag.
    return f"undefined_{provider}_None__{tag}"


def attachment_record(record, base, provider, tag, label):
    """Return TweakXL YAML for a cosmetic item and its standalone catalogue flats."""
    return (
        f"{record}:\n  $base: {base}\n"
        f"  visualTags: [ {tag} ]\n  appearanceResourceName: {provider}\n"
        f"  iconPath: {_icon_path(provider, tag)}\n"
        f"{record}.skinShakerSource: {json.dumps(base)}\n"
        f"{record}.skinShakerLabel: {json.dumps(label)}\n"
        f'{record}.skinShakerPack: "SSS"\n'
    )


def attachment_icon(provider, tag, stock_icon):
    """Return an appearance-specific UIIcon inheriting a stock atlas and part."""
    return f"UIIcon.{_icon_path(provider, tag)}:\n  $base: UIIcon.{stock_icon}\n"


def write_install_config(
    install, archive, factory, patches, tweaks_name, records, manifest_name, names
):
    """Write the sidecar, cosmetic tweaks and additive catalogue to the install tree."""
    import yaml

    require(
        all(src.suffix == ".mesh" and dst.suffix == ".mesh" for src, dst in patches),
        "Only mesh patches may be registered",
    )
    mod, tweaks = install / "archive/pc/mod", install / "r6/tweaks"
    mod.mkdir(parents=True)
    tweaks.mkdir(parents=True)
    (mod / f"{archive}.archive.xl").write_text(
        yaml.safe_dump(
            {
                "factories": [depot(factory)],
                "resource": {"patch": {depot(src): [depot(dst)] for src, dst in patches}},
            },
            sort_keys=False,
        ),
        encoding="utf-8",
    )
    (tweaks / tweaks_name).write_text(records, encoding="utf-8")
    (tweaks / manifest_name).write_text(
        "SkinShaker.attachmentLookNames:\n"
        + "".join(f'  - !append-once n"{name}"\n' for name in names),
        encoding="utf-8",
    )
