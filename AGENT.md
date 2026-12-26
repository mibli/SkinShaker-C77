* Use OBS_KEYPAD_DEVICE for HID communication.
* Use /dev/input/event-k12-* for input discovery.
* Avoid hardcoded kernel device numbers.
* Don't grab input devices during passive testing.
* Don't perform firmware updates or factory resets.
* Avoid unnecessary persistent configuration writes.
* Use Xvfb for OSD testing.
* Keep hardware handling in a separate module.
