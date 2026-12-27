# K12 StreamPad

Build and install with `make -C utils/obskeypad install`. Set
`OBS_KEYPAD_DEVICE` to the vendor HID path in the controller environment
(for the user service, use its credentials.env). Check `obskeypad --probe`
and `obskeypad --mode`. Select `obskeypad --mode custom` once if needed.
Mode changes may persist. The controller only sends LED colours.

Copy the `keypad:` section from [config.yaml](../config.yaml) into the active config and set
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

## Hold to start or stop streaming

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

See the [hardware guide](obskeypad.md) for LED commands and firmware slots.
