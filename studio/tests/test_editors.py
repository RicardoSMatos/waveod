"""Blocks' own editors on this computer (waveod_studio/editors.py) and the page's way in to Api behind its key
(waveod_studio/door.py). No pedal, no window.

    python tests/test_editors.py

(check_editor_frame.py does the part that needs a window: an editor's frame reaching for the page and for Python.)
"""
import base64
import json
import os
import sys
import tempfile
import traceback

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from waveod_studio import editors as ED  # noqa: E402
from waveod_studio.door import door, key_script  # noqa: E402

failed = 0


def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond


def refused(fn, kind, what):
    try:
        fn()
        check(False, what)
    except kind:
        check(True, what)


# ---------------------------------------------------------------- the door
class Api:
    """a stand-in for webapp.Api: public methods, a private one, a value"""
    secret = 'a value, not a method'

    def __init__(self):
        self.calls = []
        self._hidden = 'kept'

    def add(self, a, b=1):
        self.calls.append(('add', a, b))
        return a + b

    def none(self):
        self.calls.append(('none',))

    def _private(self):
        return 'private'


def bridge(obj, name, params):
    """a call as pywebview makes it (webview/util.py, js_bridge_call): a dotted name looked up attribute by
    attribute, private names too, called with the page's values, the answer or the error as JSON"""
    func = obj
    for attr in name.split('.'):
        func = getattr(func, attr, None)
        if func is None:
            return 'no such name'
    try:
        return json.dumps(func(*params))
    except Exception as e:                              # noqa: BLE001  (as pywebview: whatever it raises goes back)
        return json.dumps({'message': str(e), 'name': type(e).__name__, 'stack': traceback.format_exc()})


def test_door():
    api = Api()
    way, key = door(api)
    check(isinstance(key, str) and len(key) >= 32, 'a key of %d characters' % len(key))
    check(door(api)[1] != key, 'another key at each run')

    check(way.add(key, 2, 3) == 5 and way.add(key, 2) == 3, 'with the key: the method, with what follows the key')
    check(way.none(key) is None and api.calls == [('add', 2, 3), ('add', 2, 1), ('none',)], 'each call reached the Api once')
    for given, what in (((), 'no key'), (('',), 'an empty key'), ((key[:-1],), 'a key cut short'), ((key + 'x',), 'a longer key'),
                        ((key.upper(),), 'the key in other letters'), ((None,), 'null'), ((5,), 'a number'),
                        (({'encode': 1},), 'an object'), (([key],), 'the key in a list'), ((key.encode(),), 'bytes')):
        n = len(api.calls)
        refused(lambda: way.add(*given, 2, 3), PermissionError, 'refused: %s' % what)
        check(len(api.calls) == n, '    and the Api was not called')

    names = sorted(n for n in dir(way) if not n.startswith('_'))
    check(names == ['add', 'none'], 'the public methods and nothing else: %s' % names)
    check(not hasattr(way, '_private') and not hasattr(way, '_hidden') and not hasattr(way, 'secret'),
          'no private method, no value')
    check(not hasattr(way, '__dict__'), 'the object keeps nothing of its own')
    refused(lambda: setattr(way, 'x', 1), AttributeError, 'and takes nothing')

    # what a frame could ask pywebview for by name, with values of its own: none of it gives the key or the Api
    reach = ['add', 'none', '__class__', '__init__', '__reduce__', '__reduce_ex__', '__repr__', '__dir__', '__getstate__',
             '__getattribute__', '__class__.__dict__.__repr__', '__class__.__dict__.items', '__class__.__dict__.values',
             '__class__.add', '__class__.add.__closure__', '__class__.add.__closure__.__repr__',
             '__class__.add.__closure__.__getitem__', '__class__.add.__closure__.__iter__',
             '__class__.add.__closure__.__reduce_ex__', '__class__.add.__closure__.__str__',
             '__class__.add.__code__.co_consts.__repr__', '__class__.add.__code__.co_freevars.__repr__',
             '__class__.add.__defaults__.__repr__', '__class__.add.__kwdefaults__', '__class__.add.__dict__.__repr__',
             '__class__.add.__globals__.__repr__', '__class__.add.__globals__.get', '__class__.add.__globals__.keys',
             '__class__.add.__globals__.values', '__class__.add.__globals__.items', '__class__.add.__getattribute__',
             'add.__func__.__closure__.__getitem__', 'add.__self__.__repr__', 'add.__closure__.__repr__',
             'add.__getattribute__', 'add.__reduce_ex__', 'add.__globals__.__repr__', 'add.__globals__.copy',
             '__class__.__mro__.__repr__', '__class__.__subclasses__', '__class__.mro', '__class__.__base__.__subclasses__']
    args = [[], [0], [1], [2], [3], [4], ['door'], ['key'], ['wanted'], ['__closure__'], ['cell_contents'], [key[:8]],
            ['__closure__', None], [None], ['', 1, 2]]
    n, leaks = len(api.calls), []
    for name in reach:
        for a in args:
            out = bridge(way, name, a)
            if key in out or 'kept' in out or 'a value, not a method' in out:
                leaks.append('%s%r' % (name, a))
    check(not leaks, '%d names reached with %d sets of values: the key and the Api in none of the answers%s'
          % (len(reach), len(args), ''.join('\n        ' + x for x in leaks[:8])))
    check(len(api.calls) == n, '    and none of them called the Api')
    wrong = json.loads(bridge(way, 'add', ['wrong', 2, 3]))
    check(wrong.get('name') == 'PermissionError' and key not in json.dumps(wrong), 'a wrong key: an error, without the key in it')
    check(way.add(key, 4, 4) == 8, 'the door still opens to the key after all that')

    s = key_script(key)
    check(json.dumps(key) in s and 'window.__waveodKey' in s and 'waveodkey' in s, "the page's script carries the key")


# ---------------------------------------------------------------- the editors' folder
GOOD = {'waveod-editor': 1, 'kind': 'web', 'abi': 1, 'block': '0x57080007', 'params': 27, 'name': 'Steps'}


def put(root, name, man=None, files=None):
    d = os.path.join(root, name)
    os.makedirs(d, exist_ok=True)
    if man is not None:
        with open(os.path.join(d, ED.MANIFEST), 'w', encoding='utf-8') as f:
            f.write(man if isinstance(man, str) else json.dumps(man))
    for fname, data in (files or {}).items():
        with open(os.path.join(d, fname), 'wb') as f:
            f.write(data)


def test_manifest():
    m = ED.manifest(GOOD)
    check(m == dict(kind='web', abi=1, blocks=[0x57080007], params=27, name={'en': 'Steps'}, entry='editor.js'),
          'a manifest as the page takes it')
    m = ED.manifest(dict(GOOD, kind='wvui', blocks=[0x57000004, '0x57000001'], name={'en': ' Trace ', 'pt-BR': 'Traço'}, entry='comp.wasm'))
    check(m['blocks'] == [0x57000004, 0x57000001] and m['name'] == {'en': 'Trace', 'pt-BR': 'Traço'}
          and m['entry'] == 'comp.wasm' and m['kind'] == 'wvui', 'several blocks, a word per language, a file of its own name')
    check(ED.manifest(dict(GOOD, abi=7))['abi'] == 7, 'a newer abi is listed (the page refuses to run it)')
    less = lambda k: {a: b for a, b in GOOD.items() if a != k}                         # noqa: E731
    for bad, what in (
            ([], 'not an object'), (less('waveod-editor'), 'no format'), (dict(GOOD, **{'waveod-editor': 2}), 'another format'),
            (dict(GOOD, kind='html'), 'another kind'), (less('kind'), 'no kind'), (dict(GOOD, abi=0), 'abi 0'),
            (dict(GOOD, abi='1'), 'abi as text'), (dict(GOOD, abi=True), 'abi true'), (less('block'), 'no block'),
            (dict(GOOD, block='tremolo'), 'a block that is no id'), (dict(GOOD, block=0), 'block 0'),
            (dict(GOOD, block=1 << 32), 'a block past 32 bits'), (dict(GOOD, block=True), 'block true'),
            (dict(less('block'), blocks=[]), 'no blocks'), (dict(less('block'), blocks=list(range(1, 18))), '17 blocks'),
            (dict(GOOD, params=33), '33 parameters'), (dict(GOOD, params=-1), '-1 parameters'), (dict(GOOD, params=2.5), '2.5 parameters'),
            (less('name'), 'no name'), (dict(GOOD, name=''), 'an empty name'), (dict(GOOD, name={'pt-BR': 'Passos'}), 'no English name'),
            (dict(GOOD, name={'en': 'Steps', 'de': 5}), 'a name that is no text'), (dict(GOOD, entry='../editor.js'), 'a file outside the folder'),
            (dict(GOOD, entry='a/b.js'), 'a file in a folder'), (dict(GOOD, entry='C:\\x.js'), 'a path'),
            (dict(GOOD, entry='editor.json'), 'the manifest as the file'), (dict(GOOD, entry=''), 'an empty file name')):
        refused(lambda: ED.manifest(bad), ED.EditorError, 'refused: %s' % what)


def test_folder():
    with tempfile.TemporaryDirectory() as root:
        check(ED.listing(os.path.join(root, 'none')) == [], 'no folder: no editors')
        put(root, 'tremolo', GOOD, {'editor.js': b'export default { abi: 1, mount() {} };\n'})
        put(root, 'comp', dict(GOOD, kind='wvui', block=0x57000004, params=9, name='Trace'), {'editor.wasm': b'\x00asm\x01\x00\x00\x00'})
        put(root, 'broken', '{ not json', {'editor.js': b''})
        put(root, 'nofile', GOOD)
        put(root, 'big', GOOD, {'editor.js': b' ' * (ED.MOST + 1)})
        put(root, 'latin', GOOD, {'editor.js': b'// caf\xe9\n'})
        put(root, 'nomanifest', None, {'editor.js': b''})
        put(root, 'a b', GOOD, {'editor.js': b''})
        with open(os.path.join(root, 'file.txt'), 'w') as f:
            f.write('not a folder')

        ls = ED.listing(root)
        by = {e['dir']: e for e in ls}
        check([e['dir'] for e in ls] == ['big', 'broken', 'comp', 'latin', 'nofile', 'tremolo'],
              'the folders with a manifest, by name: %s' % [e['dir'] for e in ls])
        check(by['tremolo']['problem'] == '' and by['tremolo']['kind'] == 'web' and by['tremolo']['blocks'] == [0x57080007],
              'a web editor listed')
        check(by['comp']['problem'] == '' and by['comp']['kind'] == 'wvui' and by['comp']['params'] == 9, "a pedal's editor listed")
        check(all(by[n]['problem'] and 'kind' not in by[n] for n in ('big', 'broken', 'nofile')),
              'a manifest that does not read, a missing file, a file too big: listed with what is wrong')
        json.dumps(ls)

        r = ED.read(root, 'tremolo')
        check(r == dict(kind='web', text='export default { abi: 1, mount() {} };\n'), "a web editor's code, as text")
        r = ED.read(root, 'comp')
        check(r['kind'] == 'wvui' and base64.b64decode(r['data']) == b'\x00asm\x01\x00\x00\x00', "a pedal's editor, its bytes")
        for name, what in (('latin', 'code that is not UTF-8'), ('big', 'a file too big'), ('broken', 'a manifest that does not read'),
                           ('nofile', 'a missing file'), ('nomanifest', 'a folder without a manifest'), ('none', 'no such editor'),
                           ('..', 'the folder above'), ('../tremolo', 'a path'), ('tremolo/editor.js', 'a path into a folder'),
                           ('C:\\Windows', 'a path elsewhere'), ('', 'an empty name'), ('x' * 71, 'a name too long'), (None, 'null'), (5, 'a number'), (['tremolo'], 'a list')):
            refused(lambda: ED.read(root, name), ED.EditorError, 'refused: %s' % what)

        # the manifest names a file outside the folder: nothing outside is read
        with open(os.path.join(root, 'outside.js'), 'w') as f:
            f.write('outside')
        put(root, 'escape', dict(GOOD, entry='..\\outside.js'), {'editor.js': b''})
        check(next(e for e in ED.listing(root) if e['dir'] == 'escape')['problem'] != '', 'a manifest pointing outside its folder: a problem')
        refused(lambda: ED.read(root, 'escape'), ED.EditorError, '    and not read')


def main():
    test_door()
    test_manifest()
    test_folder()
    print('\n%d failed' % failed)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
