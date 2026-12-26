# obs-control
Python 3.11+, websockets and PyYAML. Native OBS WebSocket v5, no MQTT; built-in local Unix socket. Uses your existing obs-osd executable unchanged. Linux only for interactive stdin and X11 OSD.

## Run locally
Enable OBS Tools > WebSocket Server Settings, port 4455. Keep authentication enabled.

    python -m venv .venv
    .venv/bin/pip install -r requirements.txt
    read -rsp 'OBS WebSocket password: ' OBS_PASSWORD; export OBS_PASSWORD; echo
    .venv/bin/python controller.py --config config.yaml --interactive --no-osd

Use `scenes`, `inputs`, `items Game` to discover exact names and edit config.yaml. Restart without --no-osd to enable the overlay. Set binary and args to match your local OSD. Commands: help, state, i/g/b/o, scene NAME, mic on/off/toggle, cam on/off/toggle, stream start CONFIRM, stream stop CONFIRM, quit. The last two really control your broadcast. Do not test them against a live stream unless intended. EOF also exits. No actions are issued automatically on connect/reconnect. Optional per-scene microphone mode can issue mute changes on later scene switches.

Camera discovery follows the current program scene, including nested scenes and groups. No camera.scene setting is needed. The OSD indicates enabled camera references whose ancestors are enabled; absent sources display 0. This is not a guarantee of actual on-air pixels. With `cam.persistent: true`, explicit cam on/off/toggle commands update existing camera references in all configured scenes plus the current scene; shared references are deduplicated. No items are created and no parent is enabled. Manual OBS visibility edits remain local, and nothing is automatically synchronized on connection or scene changes. Enabling all existing references may enable a camera previously deliberately disabled in another scene; disable persistent mode if that is undesirable. Toggle requires a reference in the current scene. Microphone state combines input mute with scene membership/enabled ancestry or global audio input membership. `mic.persistent: true` leaves OBS global mute semantics untouched; false remembers and restores mute preferences for visited scenes during the connection (may automatically unmute on return to a scene). Unmapped scenes or RPC failures hide the OSD rather than publishing a false state. Terminal state remains available. State is refreshed on relevant events and every 3 seconds as a fallback; separate requests are not a transactional snapshot. OSD is started only after valid state, restarted on subsequent refresh if it exits, terminated on disconnect. The runtime file is atomically replaced and removed on disconnect. Run only one instance per session; stop the service before interactive testing.

## Install user service

    mkdir -p ~/.local/share/obs-control ~/.config/obs-control ~/.config/systemd/user
    cp -r controller.py obs_control requirements.txt ~/.local/share/obs-control/
    make install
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

## Tests
    .venv/bin/python -m unittest -v
Mock OBS WebSocket handshake, snapshot, scene command, event notification; dummy OSD subprocess and state-file lifecycle. No live OBS or X11 integration test. Authentication, real OBS requests, reconnection and session environment need local validation.

## i3 shortcuts (v4)
Keep your existing config.yaml and credentials. Replace controller.py and install obsctl:

    cp -r controller.py obs_control ~/.local/share/obs-control/
    make install
    systemctl --user restart obs-control.service
    ~/.local/bin/obsctl state

For foreground testing, stop the service and run the updated controller with --interactive. Both input paths work simultaneously. Add the bindings from i3.conf to your existing i3 configuration, avoiding conflicts, and reload i3. Stream shortcuts use Shift and explicit CONFIRM; pressing them really starts/stops streaming. Release bindings reduce repeated actions. The socket accepts one UTF-8 command per connection and returns OK or ERR followed by text until EOF. No queued offline commands or automatic retries. Socket directory mode 0700, socket 0600; a lock prevents two controllers. Client timeout does not cancel an already submitted action. Commands share the existing asyncio lock with snapshots, so scene traversal and OBS response times may affect latency.

## v4 native client and modular daemon
Build with `make` (C compiler and libc headers only). `make install` replaces the old Python obsctl with the native executable. Existing i3 bindings and service entry point are unchanged. Keep your existing config and credentials. No Python interpreter is started by shortcut commands. Client waits for the server response, returns nonzero on errors, and never retries a submitted command. The controller still serializes commands and snapshots.

## Optional K12 StreamPad

Build and install with `make -C utils/obskeypad install`. Set
`OBS_KEYPAD_DEVICE` to the vendor HID path in the controller environment
(for the user service, use its credentials.env). Check `obskeypad --probe`
and `obskeypad --mode`. Select `obskeypad --mode custom` once if needed.
Mode changes may persist. The controller only sends LED colours.

Copy the `keypad:` section from config.yaml into the active config and set
`enabled: true`. Use `--no-keypad` to bypass it for a session.
The OSD and keypad work independently. Defaults in physical order:

| Left | Centre left | Centre right | Right |
|---|---|---|---|
| Intro | Game | BRB | Outro |
| Mic toggle | Camera toggle | Live indicator | Hold to start/stop |
| Unused | Unused | Unused | Unused |

The active scene is cyan and other scene buttons are dim blue. Mic and
camera show green when active, red when inactive, amber on a query error,
and dark when absent. Live is red while streaming and has no button action.
Unused keys are dark. OBS disconnect and normal shutdown clear the pad.

Reorder the 12 layout entries to move buttons and their colours together.
Use `null` for unused positions. The 12 Linux keycodes stay in physical order.
These defaults assume the factory numpad layout. Verify the input path
and codes using `utils/obskeypad/watch.sh` (Bash and Perl) before use.
The reader does not grab keys, so they also reach the focused application.
Set `keycodes: []` for LEDs only.

### Hold to start or stop streaming

Assign one layout entry to `broadcast`. Set the duration in seconds with
`broadcast: {action: stream, hold: 2}` at the top level. The sample uses the rightmost key
of the middle row (index 7, KP+, Linux code 78). Verify this keycode before
enabling the button. The default is two seconds. Setting it to zero disables
the action. The separate `live` indicator remains read-only.

The button is purple at rest and amber during a hold. Once the timer
expires the controller checks OBS and the physical key again. A continuous
hold starts an inactive stream or stops an active one, without another
prompt. Release early to cancel. Release before another hold can fire.
A disconnect, dropped input events or a detected stream state change
cancels the hold. Terminal and IPC commands still require CONFIRM.

## Declarative YAML configuration

Install the dependencies from requirements.txt and run
`python controller.py --config config.yaml`. The user service reads
`~/.config/obs-control/config.yaml`. An explicit `--config` also accepts .yml.

When upgrading, copy [config.yaml](config.yaml) to that location and transfer
your scene names, sources, and device settings. Keep credentials.env unchanged.
Install the updated requirements in the service virtual environment before restarting.

The sample [config.yaml](config.yaml) keeps the keypad disabled until you
set `enabled: true`. Including a keypad section without an enabled flag
enables it. Use `keycodes: []` for LED feedback only.

These two scene declarations resolve to the same objects.

```yaml
obs:
  scenes: {intro: Intro, game: Game}
```

```yaml
intro: {name: Intro}
game: {name: Game}
scenes: [intro, game]
```

Named declarations accumulate in this order, independent of file order.
Built-ins come first, then OBS declarations, top-level scenes, the optional
actions mapping and finally individual top-level IDs. Nested mappings merge,
while a later scalar or list replaces an earlier one. References may point
forward. Duplicate YAML keys and YAML aliases are rejected. Use IDs for reuse.

The built-in mic and cam sources default to Mic/Aux and Camera. Set their
name and persistent properties directly, or reference your own declarations
with `obs.microphone` and `obs.camera`. The IDs intro, game, brb and outro
supply the I/G/B/O shortcuts and OSD codes. Additional scenes work on the pad.
Use `code: G` on a differently named scene to assign a legacy code.

```yaml
theme:
  accent: '#55ff88'
  pressed: '#ffffff'
  studio: {extends: toggle, active: accent}
mic: {theme: studio}
broadcast: {action: stream, hold: 3}
live: {indicator: stream}
keypad:
  layout:
    - [mic, {ref: mic, active: '#00ffff'}, cam, null]
    - [live, broadcast, null, null]
    - [null, null, null, null]
```

Quote hex colours. Named palettes can extend scene, toggle, stream or another
palette. A button can override active, inactive, unavailable, error, pressed,
holding or idle colours. A null colour turns that state dark. Each layout ID
shares a resolved Action object. Inline overrides apply at that position only.
A null position is unused. Indicators never dispatch commands. The stream
action defaults to a two-second hold, with zero disabling it. Only one stream
hold button is supported. Volume, shell commands and soundboard actions are
outside the current set of operations.
