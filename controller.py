#!/usr/bin/env python3
import os
from pathlib import Path
import sys

if __name__ == "__main__":
    # Prefer the helpers installed beside the launcher, including user installs.
    sys.dont_write_bytecode = True
    launcher = Path(sys.argv[0]).absolute()
    if launcher.name == "obs-control":
        os.environ["PATH"] = str(launcher.parent) + os.pathsep + os.environ.get("PATH", os.defpath)

    from obs_control.daemon import cli
    cli()
