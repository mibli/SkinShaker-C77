# User service and i3 shortcuts

Run these commands from the repository root. See [the OSD guide](obsosd.md) for X11 build dependencies.

## Install the user service

    mkdir -p ~/.local/share/obs-control ~/.config/obs-control ~/.config/systemd/user
    cp -r controller.py obs_control requirements.txt ~/.local/share/obs-control/
    make -C utils/obsctl install
    make -C utils/obsosd install
    cp config.yaml ~/.config/obs-control/
    cp obs-control.service ~/.config/systemd/user/
    python -m venv ~/.local/share/obs-control/.venv
    ~/.local/share/obs-control/.venv/bin/pip install -r requirements.txt
    install -m 600 /dev/null ~/.config/obs-control/credentials.env

Edit credentials.env to contain OBS_PASSWORD='your password' (systemd EnvironmentFile syntax). Do not commit it. Edit config.yaml. Then:

    systemctl --user daemon-reload
    systemctl --user import-environment DISPLAY
    # If XAUTHORITY is set, also import XAUTHORITY.
    systemctl --user start obs-control.service
    journalctl --user -u obs-control.service -f

For i3 autostart, use a single ordered command in i3 config:

    exec --no-startup-id sh -c 'systemctl --user import-environment DISPLAY; if [ -n "$XAUTHORITY" ]; then systemctl --user import-environment XAUTHORITY; fi; systemctl --user start obs-control.service'

Do not enable a second OSD service. The controller owns its subprocess. Stop controller with systemctl --user stop obs-control.service.

## i3 shortcuts (v4)
Keep your existing config.yaml and credentials. Replace controller.py and install obsctl:

    cp -r controller.py obs_control ~/.local/share/obs-control/
    make -C utils/obsctl install
    systemctl --user restart obs-control.service
    ~/.local/bin/obsctl state

For foreground testing, stop the service and run the updated controller with --interactive. Both input paths work simultaneously. Add the bindings from i3.conf to your existing i3 configuration, avoiding conflicts, and reload i3. Stream shortcuts use Shift and explicit CONFIRM; pressing them really starts/stops streaming. Release bindings reduce repeated actions. The socket accepts one UTF-8 command per connection and returns OK or ERR followed by text until EOF. No queued offline commands or automatic retries. Socket directory mode 0700, socket 0600; a lock prevents two controllers. Client timeout does not cancel an already submitted action. Commands share the existing asyncio lock with snapshots, so scene traversal and OBS response times may affect latency.

## v4 native client and modular daemon
Build in [utils/obsctl](../utils/obsctl) with `make` (C compiler and libc headers only). `make install` replaces the old Python obsctl with the native executable. Existing i3 bindings and service entry point are unchanged. Keep your existing config and credentials. No Python interpreter is started by shortcut commands. Client waits for the server response, returns nonzero on errors, and never retries a submitted command. The controller still serializes commands and snapshots.
