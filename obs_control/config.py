"""Resolve declarations once, before starting OBS or opening any devices."""
from dataclasses import dataclass, replace
import math
from pathlib import Path
import re

import yaml

SCENE_CODES = dict(zip(('intro', 'game', 'brb', 'outro'), 'IGBO'))
KEYCODES = [*range(71, 82), 98]
STATES = {'active', 'inactive', 'idle', 'holding', 'pressed', 'unavailable', 'error'}
PALETTES = {
    'default': dict(unavailable='#000000', error='#ff9900', holding='#ff9900'),
    'scene': dict(active='#00cfff', inactive='#000022'),
    'toggle': dict(active='#00ff40', inactive='#ff0000'),
    'stream': dict(active='#ff0000', inactive='#000000'),
    'broadcast': dict(idle='#300050'),
}


@dataclass(frozen=True)
class Action:
    id: str
    kind: str
    name: str
    colors: dict[str, str]
    indicator: bool = False
    hold: float = 0
    persistent: bool = True

    @property
    def command(self):
        if self.indicator or self.kind == 'stream':
            return None
        if self.kind == 'scene':
            return 'scene ' + self.name
        return self.kind + ' toggle'


def mapping(value, context):
    if not isinstance(value, dict) or not all(isinstance(k, str) and k for k in value):
        raise ValueError(f'{context} needs a mapping with nonempty string keys')
    return value


def merge(base, extra):
    result = base.copy()
    for key, value in extra.items():
        if isinstance(value, dict) and isinstance(result.get(key), dict):
            value = merge(result[key], value)
        result[key] = value
    return result


def read_yaml(text):
    class Loader(yaml.SafeLoader):
        def compose_node(self, parent, index):
            if self.check_event(yaml.AliasEvent):
                raise ValueError('Use object IDs instead of YAML aliases')
            return super().compose_node(parent, index)

        def construct_mapping(self, node, deep=False):
            seen = set()
            for key, _ in node.value:
                if not isinstance(key, yaml.ScalarNode) or key.value in seen:
                    raise ValueError(f'Invalid or duplicate key at line {key.start_mark.line + 1}')
                seen.add(key.value)
            return super().construct_mapping(node, deep)

    try:
        return mapping(yaml.load(text, Loader=Loader), 'configuration')
    except yaml.YAMLError as exc:
        raise ValueError(str(exc)) from exc


class Themes:
    def __init__(self, definitions):
        self.items = merge(PALETTES, mapping(definitions, 'theme'))

    def color(self, value, stack=()):
        if value is None:
            return '000000'
        if isinstance(value, str) and re.fullmatch('#[0-9a-fA-F]{6}', value):
            return value[1:].lower()
        if not isinstance(value, str) or value not in self.items or value in stack:
            raise ValueError(f'Unknown or circular colour {value!r}')
        return self.color(self.items[value], (*stack, value))

    def palette(self, name, stack=()):
        if isinstance(name, str):
            if name in stack or name not in self.items:
                raise ValueError(f'Unknown or circular theme {name!r}')
            stack = (*stack, name)
            name = self.items[name]
        obj = mapping(name, 'theme')
        if obj.keys() - STATES - {'extends'}:
            raise ValueError(f'Unknown theme fields: {obj.keys() - STATES - {"extends"}}')
        base = self.palette(obj['extends'], stack) if 'extends' in obj else {}
        return base | self.overrides(obj)

    def overrides(self, obj):
        return {key: self.color(obj[key]) for key in STATES & obj.keys()}


class Registry:
    def __init__(self, definitions, themes):
        self.definitions = definitions
        self.themes = themes
        self.objects = {}

    def resolve(self, spec, stack=()):
        if isinstance(spec, str):
            if spec in self.objects:
                return self.objects[spec]
            if spec in stack or spec not in self.definitions:
                raise ValueError(f'Unknown or circular reference: {" -> ".join((*stack, spec))}')
            item = self.build(spec, self.definitions[spec], (*stack, spec))
            self.objects[spec] = item
            return item
        return self.build('<inline>', mapping(spec, 'inline binding'), stack)

    def build(self, ident, obj, stack):
        unknown = obj.keys() - STATES - {
            'name', 'code', 'persistent', 'kind', 'theme', 'hold', 'ref', 'action', 'indicator'
        }
        if unknown:
            raise ValueError(f'{ident}: unknown properties {sorted(unknown)}')
        refs = obj.keys() & {'action', 'indicator', 'ref'}
        if len(refs) > 1:
            raise ValueError(f'{ident}: use only one of action, indicator or ref')
        if refs:
            if 'kind' in obj:
                raise ValueError(f'{ident}: cannot replace a source with a button reference')
            field = next(iter(refs))
            base = self.resolve(obj[field], stack)
            item = replace(base, id=ident, indicator=field == 'indicator' or base.indicator)
        else:
            kind = obj.get('kind')
            name = obj.get('name', ident)
            if kind not in ('mic', 'cam', 'scene', 'stream') or not isinstance(name, str) or not name.strip():
                raise ValueError(f'{ident}: expected a named OBS source, scene or action reference')
            palette = 'toggle' if kind in ('mic', 'cam') else kind
            colors = (self.themes.palette('default') | self.themes.palette(palette)
                      | self.themes.overrides(self.themes.items))
            persistent = obj.get('persistent', True)
            if type(persistent) is not bool:
                raise ValueError(f'{ident}: persistent must be true or false')
            item = Action(ident, kind, name, colors, persistent=persistent)
        hold = obj.get('hold', item.hold)
        if type(hold) not in (int, float) or not math.isfinite(hold) or hold < 0:
            raise ValueError(f'{ident}: invalid hold duration')
        if hold and item.kind != 'stream':
            raise ValueError(f'{ident}: hold is currently supported only for stream')
        colors = item.colors
        if obj.get('theme') is not None:
            colors = colors | self.themes.palette(obj['theme'])
        return replace(item, colors=colors | self.themes.overrides(obj), hold=hold)


def resolve_config(doc):
    doc = mapping(doc, 'configuration')
    obs = mapping(doc.get('obs', {}), 'obs').copy()
    definitions = {
        'mic': dict(kind='mic', name='Mic/Aux', persistent=True),
        'cam': dict(kind='cam', name='Camera', persistent=True),
        'stream': dict(kind='stream', hold=2, idle='#300050'),
        'live': dict(indicator='stream'),
        'broadcast': dict(action='stream', theme='broadcast'),
    }

    actions = mapping(doc.get('actions', {}), 'actions')

    def declare(key, value, kind=None):
        data = {'name': value} if isinstance(value, str) else mapping(value, key)
        old = definitions.get(key, {})
        if kind and old.get('kind', kind) != kind:
            raise ValueError(f'{key}: conflicting object types')
        if 'kind' in data:
            raise ValueError(f'{key}: kind is determined by the declaration context')
        if 'source' in data:
            data = dict(data)
            data['name'] = data.pop('source')
        definitions[key] = merge(old | ({'kind': kind} if kind else {}), data)

    scenes = {}
    for group in (obs.pop('scenes', {}), doc.get('scenes', {})):
        if isinstance(group, list):
            if (any(not isinstance(key, str) or not key for key in group)
                    or len(set(group)) != len(group)):
                raise ValueError('Expected distinct scene references')
            group = dict.fromkeys(group)
        for key, value in mapping(group, 'scenes').items():
            if value is not None:
                declare(key, value, 'scene')
            scenes[key] = None
    for key in scenes:
        if key not in definitions and key not in doc and key not in actions:
            raise ValueError(f'Unknown scene reference {key}')
        declare(key, {}, 'scene')

    sources = {}
    for field, kind in [('microphone', 'mic'), ('camera', 'cam')]:
        spec = obs.pop(field, kind)
        if isinstance(spec, str):
            key = spec
            if key != kind and key not in doc and key not in actions:
                raise ValueError(f'Unknown {field} reference {key}')
            declare(key, {}, kind)
        else:
            spec = mapping(spec, field)
            if len(spec) == 1 and not spec.keys() & (STATES | {'name', 'source', 'persistent', 'theme'}):
                key, value = next(iter(spec.items()))
            else:
                key, value = kind, spec
            declare(key, value, kind)
        sources[field] = key

    for key, value in actions.items():
        declare(key, value)
    for key, value in doc.items():
        if key not in {'obs', 'scenes', 'theme', 'actions', 'keypad', 'osd'}:
            declare(key, value)

    registry = Registry(definitions, Themes(doc.get('theme', {})))
    for key in definitions:
        registry.resolve(key)
    objects = registry.objects
    scene_map = {}
    for key in scenes:
        code = definitions[key].get('code', SCENE_CODES.get(key, key))
        if not isinstance(code, str) or not code or objects[key].kind != 'scene':
            raise ValueError(f'Invalid scene {key}')
        if code in scene_map or objects[key].name in scene_map.values():
            raise ValueError('Scene names and codes must be distinct')
        scene_map[code] = objects[key].name

    cfg = {'obs': {'url': 'ws://127.0.0.1:4455'} | obs,
           'scenes': scene_map, 'objects': objects}
    for field, key in sources.items():
        item = objects[key]
        prop = 'source' if field == 'camera' else 'name'
        cfg[field] = {prop: item.name, 'persistent': item.persistent}

    if 'osd' in doc:
        cfg['osd'] = dict(enabled=True, binary='~/.local/bin/obsosd', args=[-1, 10, 0.85]) | mapping(doc['osd'], 'osd')
    if 'keypad' in doc:
        pad = dict(enabled=True, binary='~/.local/bin/obskeypad', keycodes=KEYCODES.copy()) | mapping(doc['keypad'], 'keypad')
        rows = pad.get('layout')
        if not isinstance(rows, list) or len(rows) != 3 or any(not isinstance(r, list) or len(r) != 4 for r in rows):
            raise ValueError('keypad.layout needs three rows of four buttons')
        pad['layout'] = tuple(None if v is None else registry.resolve(v) for row in rows for v in row)
        unknown = pad.keys() - {'enabled', 'binary', 'layout', 'keycodes', 'input'}
        if unknown:
            raise ValueError(f'Unknown keypad properties: {sorted(unknown)}')
        if type(pad['enabled']) is not bool:
            raise ValueError('keypad.enabled must be true or false')
        cfg['keypad'] = pad
    return cfg


def load_config(path):
    return resolve_config(read_yaml(Path(path).read_text(encoding='utf-8')))
