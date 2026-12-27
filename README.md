# obs-control

Control OBS over WebSocket v5 from the terminal, i3 or a K12 StreamPad.
The controller runs on Python 3.11+ with websockets and PyYAML. Linux users
can also display scene, microphone, camera and streaming status on X11.

## Install

Install a binary package or run `make install` with the [build dependencies](docs/packaging.md).
Run `obs-control --init` and follow the [service setup guide](docs/installation.md).
To build DEB, RPM and Arch packages together, run `make packages` with nFPM installed.

## Run locally
Enable OBS Tools > WebSocket Server Settings, port 4455. Keep authentication enabled.

    python -m venv .venv
    .venv/bin/pip install -r requirements.txt
    read -rsp 'OBS WebSocket password: ' OBS_PASSWORD; export OBS_PASSWORD; echo
    .venv/bin/python controller.py --config config.yaml --interactive --no-osd

Use `help` for commands and `state` to check the connection. Edit
[config.yaml](config.yaml) to match your OBS sources and scenes.

## Guides

- [Configuration and action IDs](docs/configuration.md)
- [Controller commands and OBS state](docs/controller.md)
- [User service and i3 shortcuts](docs/installation.md)
- [K12 StreamPad setup and controls](docs/keypad.md)
- [Keypad hardware and LED commands](docs/obskeypad.md)
- [X11 overlay](docs/obsosd.md)

## Tests

Run from the repository root after installing the Python dependencies.

    make test PYTHON=.venv/bin/python

The [Python tests](tests/) use local mock sockets, simulated keypad events
and a dummy overlay process. The C tests simulate HID traffic. Neither suite
requires a running OBS instance, a display or a physical keypad.
