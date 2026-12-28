#!/usr/bin/env python3
"""Build the experimental Skin Shaker Muzzles (SSM) install tree locally."""

import subprocess
import sys
import tempfile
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
from packs.packlib.redjson import read_json
from packs.packlib.wolvenkit import Assets, build_archive, stage_install
from packs.ssm.resources import NAMESPACE, build_model, native_app_path

PACK = Path(__file__).resolve().parent
ARCHIVE = "SSS_CustomMuzzles_Experimental"
FACTORY = NAMESPACE / "private_muzzle_parts.csv"
MODELS = ("power_02", "power_03", "power_04")
ICONS = read_json(PACK / "icons.json")


def generate_pack(args, assets, specs, work):
    """Generate muzzle assets and install config, then optionally compile and stage them."""
    source, install = work / "source", work / "install"
    sources, patches, providers = [], [], []
    records, names = [], []

    for model, presets in specs.items():
        base_name = f"w_silencer_{model[-2:]}"

        for tag, finish in presets.items():
            print(f"Generating {model}: {tag}", flush=True)
            files, patch = build_model(assets, source, model, tag, finish)
            sources.extend(files)
            patches.append(patch)
            alias = provider_alias(model, tag)
            providers.append(
                PrivateProvider(
                    alias,
                    NAMESPACE / model / tag / "muzzle.app",
                    native_app_path(model),
                    f"w_att__{model}",
                )
            )
            item = f"Items.SSS_{base_name}__{tag}"
            names.append(item)
            records.append(
                attachment_record(item, f"Items.{base_name}", alias, tag, finish["label"])
                + "\n"
                + attachment_icon(alias, tag, ICONS[model])
            )

    sources.append(write_factory(assets, source, FACTORY, providers))
    write_install_config(
        install,
        ARCHIVE,
        FACTORY,
        patches,
        "sss_custom_muzzles_experimental.yaml",
        "\n".join(records),
        "zzzz_skinshaker_custom_muzzle_names.yaml",
        names,
    )

    if args.generate_only:
        print(f"Generated JSON and install config: {work}")
        return

    archive = build_archive(
        args.cli,
        list(dict.fromkeys(sources)),
        source,
        work / ARCHIVE,
        install,
    )
    stage_install(install, args.output)
    print(f"Experimental muzzle install tree: {args.output}")
    print(f"Archive bytes: {archive.stat().st_size}")


def main():
    """Parse the muzzle CLI and build from its selected presets and models."""
    parser = build_parser(__doc__, PACK, ".asset-cache")
    args = parser.parse_args()
    models = model_override(args.models, MODELS)
    specs = load_config(args.config, MODELS, models, default_model="power_02")
    assets = Assets(args.game.resolve(), args.cli, args.cache.resolve(), args.exports, args.refresh)

    if args.generate_only:
        args.generate_only.mkdir(parents=True, exist_ok=False)
        generate_pack(args, assets, specs, args.generate_only)
    else:
        with tempfile.TemporaryDirectory(prefix="ssm-muzzle-build-") as work:
            generate_pack(args, assets, specs, Path(work))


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
