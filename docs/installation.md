# User service and i3 shortcuts

Install a [binary package or build from source](packaging.md). For a local
source install, put `~/.local/bin` on PATH and ensure the service's
`python3` has the dependencies from requirements.txt.

## First run

    obs-control --version
    obs-control --init

This creates missing files in `~/.config/obs-control` without replacing
existing ones. Edit config.yaml for your OBS scenes and sources. Set
`OBS_PASSWORD='your password'` in credentials.env and keep it private.
See [configuration](configuration.md) and [keypad setup](keypad.md).

If upgrading from a manually copied service, review
`systemctl --user cat obs-control.service`. A unit in
`~/.config/systemd/user` takes precedence over the installed unit. Move
the old unit aside if it still points at the old virtual environment.

## Start the user service

    systemctl --user daemon-reload
    systemctl --user import-environment DISPLAY
    # If XAUTHORITY is set, also import XAUTHORITY.
    systemctl --user start obs-control.service
    journalctl --user -u obs-control.service -f

For i3 autostart, use a single ordered command in i3 config:

    exec --no-startup-id sh -c 'systemctl --user import-environment DISPLAY; if [ -n "$XAUTHORITY" ]; then systemctl --user import-environment XAUTHORITY; fi; systemctl --user start obs-control.service'

Do not enable a second OSD service. The controller owns its subprocess. Stop controller with systemctl --user stop obs-control.service.

## i3 shortcuts

Use the example i3.conf under `share/obs-control` in the installation
prefix. Ensure i3 can find `obsctl` on PATH. Check the connection with
`obsctl state`.

For foreground testing, stop the service and run the updated controller with --interactive. Both input paths work simultaneously. Add the bindings from i3.conf to your existing i3 configuration, avoiding conflicts, and reload i3. Stream shortcuts use Shift and explicit CONFIRM; pressing them really starts/stops streaming. Release bindings reduce repeated actions. The socket accepts one UTF-8 command per connection and returns OK or ERR followed by text until EOF. No queued offline commands or automatic retries. Socket directory mode 0700, socket 0600; a lock prevents two controllers. Client timeout does not cancel an already submitted action. Commands share the existing asyncio lock with snapshots, so scene traversal and OBS response times may affect latency.
