#!/usr/bin/env python3
"""Build the optional Skin Shaker Scopes (SSS) install tree locally."""

import json
import shutil
import subprocess
import sys
import tempfile
import time
from collections import Counter
from pathlib import Path

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from packs.packlib.attachments import (
    PrivateProvider,
    attachment_icon,
    attachment_record,
    provider_alias,
    write_factory,
    write_install_config,
)
from packs.packlib.cli import build_parser, model_override
from packs.packlib.presets import load_config
from packs.packlib.redjson import read_json, require
from packs.packlib.wolvenkit import CLI_CALLS, Assets, build_archive, stage_install
from packs.sss.inspection import inspect_model, prefetch_dependencies, print_inspection
from packs.sss.resources import NAMESPACE, build_look, locate_app_path

PACK = Path(__file__).resolve().parent
ARCHIVE = "SSS_CustomScopes"
MODELS = [
    f"{kind}_{i:02}"
    for kind, n in (("long", 6), ("short", 7), ("sniper", 3))
    for i in range(1, n + 1)
]
PRIVATE_FACTORY = NAMESPACE / "private_scope_parts.csv"
RECIPE_DIR = Path("bin/x64/plugins/cyber_engine_tweaks/mods/SkinShaker/recipes")
OBSOLETE_INSTALL_FILES = (
    "archive/pc/mod/SCP_CustomScopes.archive",
    "archive/pc/mod/SCP_CustomScopes.archive.xl",
    "r6/tweaks/scp_custom_scopes.yaml",
    "archive/pc/mod/SkinChangerPlus_ScopeThumbs.archive",
    "r6/tweaks/sss_scope_stock_icons.yaml",
    RECIPE_DIR / "sss.yaml",
    RECIPE_DIR / "sss.json",
)


def build_factory(assets, source, specs):
    """Write factory rows for the scope models and finishes that built successfully."""
    providers = []

    for model, tags in specs.items():
        native_app = locate_app_path(assets, model)
        providers.extend(
            PrivateProvider(
                provider_alias(model, tag), NAMESPACE / model / tag / "scope.app", native_app
            )
            for tag in tags
        )

    return write_factory(assets, source, PRIVATE_FACTORY, providers)


# Native UIIcon suffixes; no SCP records or archives are required.
ICONS = read_json(PACK / "icons.json")
TIER5 = {"long_04", "long_05", "short_06", "short_07", "sniper_01", "sniper_03"}


def scope_items(specs):
    """Yield the cosmetic record IDs, base items and finish details for each scope tier."""
    for model, presets in specs.items():
        for suffix in ("", "_legendary") if model in TIER5 else ("",):
            base = f"w_att_scope_{model}{suffix}"
            for tag, spec in presets.items():
                yield f"Items.SSS_{base}__{tag}", f"Items.{base}", model, tag, spec["label"]


def generate_pack(args, assets, specs, work):
    """Generate scope assets and install config, then optionally compile and stage them."""
    source, install = work / "source", work / "install"
    sources, patches = [], []
    built = {}
    skipped = {}
    for model, presets in specs.items():
        model_sources, model_patches = [], []
        try:
            for tag, spec in presets.items():
                print(f"Generating {model}: {tag}", flush=True)
                files, patch = build_look(
                    assets, source, model, tag, spec, compact=not args.no_dedup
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
    items = list(scope_items(built))
    records = [
        attachment_record(record, base, provider_alias(model, tag), tag, label)
        for record, base, model, tag, label in items
    ]
    # One icon per physical model and finish, shared by every item tier.
    records.extend(
        attachment_icon(provider_alias(model, tag), tag, ICONS[model])
        for model, tags in built.items()
        for tag in tags
    )
    write_install_config(
        install,
        ARCHIVE,
        PRIVATE_FACTORY,
        patches,
        "sss_custom_scopes.yaml",
        "\n".join(records),
        "zzzz_skinshaker_custom_scope_names.yaml",
        (record for record, *_ in items),
    )
    if args.generate_only:
        print(f"Generated JSON and install config: {work}")
        return
    build_archive(args.cli, sources, source, work / ARCHIVE, install)
    stage_install(install, args.output, obsolete=OBSOLETE_INSTALL_FILES)
    print(f"Generated SSS install tree: {args.output}")


def main():
    """Parse the scope CLI and run inspection or generation."""
    parser = build_parser(__doc__, PACK, ".scope-cache")
    parser.add_argument(
        "--no-dedup",
        action="store_true",
        help="Build per-look material clones, including unchanged chunks, for comparison or troubleshooting",
    )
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
    models = model_override(args.models, MODELS)
    assets = Assets(args.game.resolve(), args.cli, args.cache.resolve(), args.exports, args.refresh)
    if args.inspect:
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
    specs = load_config(args.config, MODELS, models, default_model="short_01")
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
