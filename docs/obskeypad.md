# obskeypad

Run the commands below from [utils/obskeypad](../utils/obskeypad).


Build with `make` and run `make test` for hardware-free packet tests.
Set OBS_KEYPAD_DEVICE to the K12 vendor hidraw path. Run
`./obskeypad --probe` to check read/write access, USB identity and the
report descriptor without sending reports.

Query the current mode and brightness with `./obskeypad --mode`.
The [vendor layout for 36ae:2473](https://www.sdcx-tech.com/_next/static/chunks/1727.d7aca168211b61c7.js)
assigns Custom to **12**. Use `./obskeypad --mode custom` for direct control.
Modes `horizontal` (4, legacy alias `tidal`) and `vertical` (5) animate the LEDs.
Use `./obskeypad --brightness 4` for full brightness (0–4). These changes may
persist across reboots. They preserve the other lighting fields, skip
redundant writes and verify the entire lighting block by reading it back.

Experimental LED commands (these send reports):

    ./obskeypad 0 '#ff8000'
    ./obskeypad all 000000

The CLI and C API number keys left to right, top to bottom. The provisional
mapping follows the vendor key layout, skipping the two encoder groups.

    API keys       Firmware slots
     0  1  2  3      0  1  2  3
     4  5  6  7      7  8  9 10
     8  9 10 11     14 15 16 17

Physical LED positions and
persistence on 36ae:2473 are unverified. LED commands assume Custom lighting
mode is already active and never switch modes automatically.
Each LED write waits for a matching device acknowledgement. Run
`./obskeypad --leds` to read the RGB table independently. Stored values
do not establish what is physically visible.

In C, call keypad_open(), stage colours with keypad_set_led() or
keypad_set_all(), then call keypad_flush(). The cache lasts until
keypad_close(). Only the low 24 bits of each colour are used.

Protocol reference: [sdcx-keypad §3.4](https://github.com/parsaj-dev/sdcx-keypad/blob/00a9ac0/docs/PROTOCOL.md).

The controller calls `obskeypad --frame` with twelve RRGGBB values in API order.
The helper reads the current table and sends only differing colours.
