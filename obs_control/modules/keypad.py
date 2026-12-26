"""K12 feedback and optional passive Linux input, independent of the X11 OSD."""
import asyncio
import fcntl
import logging
import math
import os
import struct
from pathlib import Path

LOG = logging.getLogger('obs-control')
EVENT = struct.Struct('@llHHi')  # Linux input_event
OFF = '000000'
DARK = (OFF,) * 12
ACTIONS = {'I': 'i', 'G': 'g', 'B': 'b', 'O': 'o',
           'mic': 'mic toggle', 'cam': 'cam toggle'}


def indicator(present, enabled):
    if enabled is None:
        return 'ff9900'
    if not present:
        return OFF
    return '00ff40' if enabled else 'ff0000'


def frame(state, layout):
    if state is None:
        return DARK
    colors = {code: '00cfff' if state.code == code else '000022' for code in 'IGBO'}
    colors.update(mic=indicator(state.mic_present, state.mic),
                  cam=indicator(state.camera_present, state.camera),
                  live='ff0000' if state.live else OFF)
    return tuple(colors.get(key, OFF) for key in layout)


class Keypad:
    def __init__(self, cfg):
        self.binary = os.path.expanduser(cfg['binary'])
        self.layout = cfg['layout']
        if len(self.layout) != 12 or set(self.layout) - ACTIONS.keys() - {'live', 'stream_toggle', '-'}:
            raise ValueError('keypad.layout needs 12 entries from I G B O mic cam live stream_toggle -')
        self.path = Path(cfg.get('input', '/dev/input/event-k12-main'))
        if not self.path.match('/dev/input/event-k12-*'):
            raise ValueError('Use a /dev/input/event-k12-* input')
        codes = cfg.get('keycodes', [])
        if codes and (len(codes) != 12 or len(set(codes)) != 12 or
                      any(type(c) is not int or not 0 < c <= 0x2ff for c in codes)):
            raise ValueError('keypad.keycodes needs 12 distinct positive Linux key codes')
        self.commands = {c: ACTIONS[key] for c, key in zip(codes, self.layout) if key in ACTIONS}
        self.seconds = cfg.get('stream_toggle_hold', 0)
        if (type(self.seconds) not in (int, float) or not math.isfinite(self.seconds)
                or self.seconds < 0 or self.layout.count('stream_toggle') > 1):
            raise ValueError('Use one stream_toggle and a finite nonnegative stream_toggle_hold in seconds')
        self.button = self.layout.index('stream_toggle') if (
            self.seconds and codes and 'stream_toggle' in self.layout) else None
        self.stream_code = codes[self.button] if self.button is not None else None
        self.hold = None
        self.stream_down = False
        self.held_live = None
        self.state = None
        self.desired = DARK
        self.changed = asyncio.Event()
        self.changed.set()

    def update(self, state):
        self.state = state
        if state is None or (self.hold and state.live != self.held_live):
            self.cancel_hold()
        self.render()

    def render(self):
        colors = list(frame(self.state, self.layout))
        if self.state and self.button is not None:
            colors[self.button] = 'ff9900' if self.hold else '300050'
        self.desired = tuple(colors)
        self.changed.set()

    async def display(self, colors):
        proc = await asyncio.create_subprocess_exec(self.binary, '--frame', *colors)
        try:
            if await asyncio.wait_for(proc.wait(), 5):
                raise OSError(f'{self.binary} exited with {proc.returncode}')
        finally:
            if proc.returncode is None:
                try:
                    proc.kill()
                except ProcessLookupError:
                    pass
                await proc.wait()

    async def lights(self):
        last = None
        try:
            while True:
                await self.changed.wait()
                self.changed.clear()
                colors = self.desired
                if colors == last:
                    continue
                last = None  # a cancelled transfer may have applied only part of the frame
                try:
                    await self.display(colors)
                    last = colors
                except OSError as exc:
                    LOG.warning('Keypad LED update failed: %s', exc)
                    await asyncio.sleep(3)
                    self.changed.set()
        finally:
            if last != DARK:
                try:
                    await self.display(DARK)
                except OSError as exc:
                    LOG.warning('Cannot clear keypad: %s', exc)

    def cancel_hold(self):
        if self.hold:
            self.hold.cancel()
            self.hold = None
            self.render()

    def pressed(self, device):
        # Linux EVIOCGKEY: verify physical state even if the release is queued.
        bits = bytearray(self.stream_code // 8 + 1)
        fcntl.ioctl(device, 0x80004518 | (len(bits) << 16), bits)
        return bool(bits[-1] & (1 << (self.stream_code % 8)))

    async def confirm(self, controller, device, was_live):
        try:
            await asyncio.sleep(self.seconds)
            await controller.toggle_held_stream(was_live, lambda: self.pressed(device))
        except Exception as exc:
            LOG.warning('Stream hold failed: %s', exc)
        finally:
            if self.hold is asyncio.current_task():
                self.hold = None
                self.render()

    async def handle(self, controller, event, device=None):
        _, _, kind, code, value = EVENT.unpack(event)
        if kind == 0 and code == 3:  # SYN_DROPPED
            self.cancel_hold()
            return
        if kind == 1 and code == self.stream_code:
            if value == 0:
                self.stream_down = False
                self.cancel_hold()
            elif value == 1 and not self.stream_down:
                self.stream_down = True
                if controller.state is None:
                    return
                self.held_live = controller.state.live
                self.hold = asyncio.create_task(self.confirm(controller, device, self.held_live))
                self.render()
            return
        command = self.commands.get(code)
        if kind == 1 and value == 1 and command and controller.state is not None:
            try:
                await controller.command(command)
            except Exception as exc:
                LOG.warning('Keypad command failed: %s', exc)

    async def inputs(self, controller):
        try:
            await self.read_inputs(controller)
        finally:
            self.cancel_hold()

    async def read_inputs(self, controller):
        loop = asyncio.get_running_loop()
        while True:
            try:
                with self.path.open('rb', buffering=0) as device:
                    self.stream_down = False
                    os.set_blocking(device.fileno(), False)
                    while True:
                        ready = asyncio.Event()
                        loop.add_reader(device, ready.set)
                        try:
                            await ready.wait()
                        finally:
                            loop.remove_reader(device)
                        data = device.read(EVENT.size * 32)
                        if data is None:
                            continue
                        if not data or len(data) % EVENT.size:
                            raise OSError('Incomplete input event')
                        for i in range(0, len(data), EVENT.size):
                            await self.handle(controller, data[i:i+EVENT.size], device)
            except OSError as exc:
                self.cancel_hold()
                LOG.warning('Keypad input unavailable: %s', exc)
                await asyncio.sleep(3)
