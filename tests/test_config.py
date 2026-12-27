import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock

from obs_control.config import load_config, read_yaml, resolve_config
from obs_control.modules.keypad import EVENT, Keypad
from obs_control.state import State

EXAMPLE = Path(__file__).resolve().parents[1] / "config.yaml"


class ConfigTests(unittest.IsolatedAsyncioTestCase):
    def test_example(self):
        cfg = load_config(EXAMPLE)
        self.assertEqual(cfg['obs']['url'], 'ws://127.0.0.1:4455')
        self.assertEqual(cfg['microphone']['name'], 'Mic/Aux')
        self.assertEqual(cfg['camera']['source'], 'Camera')
        self.assertTrue(cfg['osd']['enabled'])
        self.assertFalse(cfg['keypad']['enabled'])
        self.assertEqual(set(cfg['scenes']), set('IGBO'))
        self.assertEqual(Keypad(cfg['keypad']).seconds, 2)

    def test_references(self):
        compact = resolve_config(read_yaml('scenes: {intro: Intro, game: Game}'))
        extended = resolve_config(read_yaml("""
intro: {name: Intro}
obs:
  scenes: [intro, game]
  microphone: voice
  camera: {cam: Webcam}
game: Game
voice: {name: Desk, persistent: false}
"""))
        self.assertEqual(compact['scenes'], extended['scenes'])
        self.assertEqual(compact['objects']['game'], extended['objects']['game'])
        self.assertEqual(extended['microphone'], dict(name='Desk', persistent=False))
        self.assertEqual(extended['camera']['source'], 'Webcam')

    async def test_merge_and_local_overrides(self):
        cfg = resolve_config(read_yaml("""
keypad:
  layout:
    - [game, game, {ref: game, active: '#aaaaaa'}, mic]
    - [null, null, {indicator: stream}, {action: stream, hold: 3}]
    - [null, null, null, null]
obs:
  scenes:
    game: {name: Play, theme: {inactive: '#abcdef'}}
game:
  theme: {active: accent}
mic: {theme: special, pressed: accent}
theme:
  accent: '#123456'
  special: {extends: toggle, inactive: '#ffff00'}
"""))
        game = cfg['objects']['game']
        pad = Keypad(cfg['keypad'])
        self.assertIs(pad.layout[0], game)
        self.assertIs(pad.layout[1], game)
        self.assertIsNot(pad.layout[2], game)
        self.assertEqual(game.colors['inactive'], 'abcdef')
        self.assertEqual(pad.seconds, 3)
        state = State('Play', 'G', False, False, False)
        pad.update(state)
        self.assertEqual(pad.desired[:4], ('123456', '123456', 'aaaaaa', 'ffff00'))
        controller = SimpleNamespace(state=state, command=AsyncMock())
        await pad.handle(controller, EVENT.pack(0, 0, 1, 74, 1))
        self.assertEqual(pad.desired[3], '123456')
        await pad.handle(controller, EVENT.pack(0, 0, 1, 74, 0))
        self.assertEqual(pad.desired[3], 'ffff00')
        await pad.handle(controller, EVENT.pack(0, 0, 1, 77, 1))
        controller.command.assert_awaited_once_with('mic toggle')

    def test_invalid(self):
        for text in ['mic: {}\nmic: {}', 'scenes: [missing]', 'a: {ref: b}\nb: {action: a}',
                     'mic: {theme: missing}', 'mic: {active: missing}', 'keypad: {layout: []}',
                     'theme: {a: b, b: a}\ncam: {active: a}',
                     'broadcast: {hold: -1}', 'mic: !!python/object:os.system {}']:
            with self.subTest(text=text), self.assertRaises(ValueError):
                resolve_config(read_yaml(text))
