"""Common command-line options for offline attachment builds."""

import argparse
from pathlib import Path

from .presets import select_models


def build_parser(description, pack, cache_name):
    """Create the common build parser with paths relative to the pack directory."""
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--cli", default="wolvenkit-cli")
    parser.add_argument("--config", type=Path, default=pack / "presets.yaml")
    parser.add_argument("--cache", type=Path, default=pack / cache_name)
    parser.add_argument(
        "--output", type=Path, default=pack / "build", help="Generated install directory"
    )
    parser.add_argument("--exports", type=Path, help="Use existing matching WolvenKit JSON exports")
    parser.add_argument("--refresh", action="store_true", help="Refresh cached JSON for this game")
    parser.add_argument(
        "--generate-only", type=Path, help="Write JSON/config to a new directory without compiling"
    )
    parser.add_argument("--models", help="Override config model list: all or comma-separated names")
    return parser


def model_override(argument, supported):
    """Validate the CLI model override, or return None to defer to the YAML config."""
    if argument is None:
        return None

    return select_models(argument if argument == "all" else argument.split(","), supported)
