import asyncio
import unittest
import os
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock, Mock, call
from dataclasses import replace
from obs_control.controller import Controller

from obs_control.config import read_yaml, resolve_config
from obs_control.modules.keypad import DARK, EVENT, Keypad
from obs_control.state import State

EXAMPLE = Path(__file__).resolve().parents[1] / "config.yaml"


class KeypadTests(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        self.doc = read_yaml(EXAMPLE.read_text(encoding='utf-8'))
        self.cfg = resolve_config(self.doc)['keypad']
        self.pad = Keypad(self.cfg)
        self.state = State('(Desktop) RS Game', 'G', True, False, True)

    def test_feedback(self):
        self.pad.update(self.state)
        colors = self.pad.desired
        self.assertEqual(colors[:7], ('000022', '00cfff', '000022', '000022',
                                      '00ff40', 'ff0000', 'ff0000'))
        self.assertEqual(colors[7:], ('300050', *DARK[8:]))
        unknown = State('Other', None, None, False, False, camera_present=False)
        self.pad.update(unknown)
        self.assertEqual(self.pad.desired[4:7], ('ff9900', *DARK[:2]))

    async def test_keys(self):
        controller = SimpleNamespace(command=AsyncMock(), state=self.state)
        for code in self.cfg['keycodes']:
            for value in (1, 2, 0):
                await self.pad.handle(controller, EVENT.pack(0, 0, 1, code, value))
        controller.state = None
        await self.pad.handle(controller, EVENT.pack(0, 0, 1, 71, 1))
        self.assertEqual([c.args[0] for c in controller.command.await_args_list],
                         ['scene (Desktop) RS Intro', 'scene (Desktop) RS Game',
                          'scene (Desktop) RS BRB', 'scene (Desktop) RS Outro',
                          'mic toggle', 'cam toggle'])

    def with_hold(self, seconds):
        self.doc['broadcast']['hold'] = seconds
        return Keypad(resolve_config(self.doc)['keypad'])

    def stream_fixture(self, live):
        self.pad = self.with_hold(0.005)
        self.pad.pressed = Mock(return_value=True)
        controller = Controller({}, None, self.pad)
        controller.state = replace(self.state, live=live)
        controller.obs = SimpleNamespace(call=AsyncMock(return_value={'outputActive': live}),
                                         changed=asyncio.Event())
        self.pad.update(controller.state)
        return controller

    async def stream_key(self, controller, value):
        await self.pad.handle(controller, EVENT.pack(0, 0, 1, 78, value))

    async def test_stream_hold(self):
        for live, action in [(False, 'StartStream'), (True, 'StopStream')]:
            c = self.stream_fixture(live)
            await self.stream_key(c, 1)
            self.assertEqual(self.pad.desired[7], 'ff9900')
            self.assertEqual(self.pad.desired[6], 'ff0000' if live else '000000')
            await self.stream_key(c, 2)
            await self.pad.hold
            await self.stream_key(c, 2)
            await self.stream_key(c, 1)
            self.assertIsNone(self.pad.hold)
            await self.stream_key(c, 0)
            self.assertEqual(c.obs.call.await_args_list, [call('GetStreamStatus'), call(action)])
            self.assertTrue(c.obs.changed.is_set())

    async def test_cancel_stream_hold(self):
        for reason in ('release', 'offline', 'changed', 'dropped'):
            c = self.stream_fixture(False)
            await self.stream_key(c, 1)
            task = self.pad.hold
            await asyncio.sleep(0)
            if reason == 'release':
                await self.stream_key(c, 0)
            elif reason == 'dropped':
                await self.pad.handle(c, EVENT.pack(0, 0, 0, 3, 0))
            else:
                self.pad.update(None if reason == 'offline' else self.state)
            await asyncio.gather(task, return_exceptions=True)
            c.obs.call.assert_not_awaited()

    async def test_stream_recheck(self):
        for status, down in [({'outputActive': True}, True),
                             ({'outputActive': False, 'outputReconnecting': True}, True),
                             ({'outputActive': False}, False)]:
            c = self.stream_fixture(False)
            c.obs.call.return_value = status
            self.pad.pressed.return_value = down
            await self.stream_key(c, 1)
            await self.pad.hold
            c.obs.call.assert_awaited_once_with('GetStreamStatus')

    async def test_input_reader(self):
        reader, writer = os.pipe()
        self.pad.path = Path(f'/proc/self/fd/{reader}')
        commands = asyncio.Queue()
        controller = SimpleNamespace(command=commands.put, state=self.state)
        task = asyncio.create_task(self.pad.inputs(controller))
        try:
            os.write(writer, b''.join(EVENT.pack(0, 0, 1, code, value)
                                      for code, value in [(72, 1), (72, 0), (75, 1)]))
            self.assertEqual(await asyncio.wait_for(commands.get(), 1), 'scene (Desktop) RS Game')
            self.assertEqual(await asyncio.wait_for(commands.get(), 1), 'mic toggle')
        finally:
            task.cancel()
            await asyncio.gather(task, return_exceptions=True)
            os.close(reader)
            os.close(writer)

    def test_config(self):
        self.assertIsNone(self.with_hold(0).stream_code)
        for invalid in (-1, True, float('nan'), '2'):
            with self.assertRaises(ValueError):
                self.with_hold(invalid)
        self.assertFalse(Keypad(dict(self.cfg, keycodes=[])).commands)
        self.doc['broadcast']['hold'] = 2
        self.doc['keypad']['layout'][0][0] = 'stream start CONFIRM'
        with self.assertRaisesRegex(ValueError, 'Unknown or circular reference'):
            resolve_config(self.doc)

    async def test_feedback_lifecycle(self):
        sent = asyncio.Queue()
        self.pad.display = sent.put
        task = asyncio.create_task(self.pad.lights())
        try:
            self.assertEqual(await asyncio.wait_for(sent.get(), 1), DARK)
            self.pad.update(self.state)
            self.assertEqual(await asyncio.wait_for(sent.get(), 1), self.pad.desired)
            self.pad.update(self.state)
            await asyncio.sleep(0)
            self.pad.update(None)
            self.assertEqual(await asyncio.wait_for(sent.get(), 1), DARK)
            self.pad.update(self.state)
            await asyncio.wait_for(sent.get(), 1)
        finally:
            task.cancel()
            await asyncio.gather(task, return_exceptions=True)
        self.assertEqual(sent.get_nowait(), DARK)
