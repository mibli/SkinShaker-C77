# Declarative YAML configuration

Install the dependencies from requirements.txt and run
`python controller.py --config config.yaml`. The user service reads
`~/.config/obs-control/config.yaml`. An explicit `--config` also accepts .yml.

When upgrading, copy [config.yaml](../config.yaml) to that location and transfer
your scene names, sources, and device settings. Keep credentials.env unchanged.
Install the updated requirements in the service virtual environment before restarting.

The sample [config.yaml](../config.yaml) keeps the keypad disabled until you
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
