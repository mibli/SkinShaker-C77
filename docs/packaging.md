# Building obs-control

Use GNU Make, a C compiler, Xlib and Xext development headers, and Python
3.11+ with the dependencies in [requirements.txt](../requirements.txt).
See [the overlay guide](obsosd.md) for X11 build dependencies.

Run from the repository root. Activate a development environment first if
the Python dependencies are installed there.

    make
    make test
    make install
    make uninstall

The default prefix is `~/.local`. Install and uninstall accept the same
`PREFIX` and `DESTDIR`. For example, to inspect a system installation
without writing to the host, run the following command.

    make install PREFIX=/usr DESTDIR="$PWD/build/preview"

The private Python modules live under `lib/obs-control`. All four commands
are in `bin`. The user unit is installed into `lib/systemd/user` for /usr
and /usr/local, and `share/systemd/user` for the default home installation.
The generated ExecStart points at the final prefix, excluding DESTDIR.
Installation never enables the service or edits user settings.

## Packages

Install [nFPM](https://nfpm.goreleaser.com/) on the build host. The build
was tested with version 2.49.2. Override `NFPM=/path/to/nfpm` or
`PYTHON=/path/to/python` as needed.

| Make target | Result |
| --- | --- |
| `stage` | Fresh system tree under `build/root/usr` |
| `deb`, `rpm`, `arch` | One native binary package in `dist/` |
| `packages` | All three from the same staged installation |
| `check-packages` | Build and extract all formats with bsdtar, compare files and test initialization |
| `dist` | Source archive of the current working tree using GNU tar |
| `clean` | Remove compiled helpers, staging tree and generated archives |

The [shared nFPM configuration](../packaging/nfpm.yaml) records the runtime
dependencies for Debian, Fedora and Arch Linux. The packages use distribution
Python dependencies. They contain no virtual environment or credentials.
The Arch artifact can be installed with `pacman -U`. Publishing an AUR
recipe is a separate release step.

Build natively on each target distribution and architecture for releases.
Changing the package format does not change the ABI of the compiled helpers.
The initial x86-64 build needs glibc 2.38. Override `GLIBC_MIN` only after
checking the target build's symbol versions. Use clean distribution
environments to test dependency resolution and installation before publishing.

[VERSION](../VERSION) sets the upstream version. The packaging revision is
in nfpm.yaml. Set `MAINTAINER='Name <email>'` for release builds. Confirm
license and contact metadata before distributing packages. Review config.yaml
and i3.conf before building because both ship as examples.
