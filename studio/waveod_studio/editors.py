"""Blocks' own editors kept on this computer (docs/blocks.md, "Editors for the Studio"): a folder for each under
the Studio's data folder, `editors/<name>/`, with the editor's manifest (editor.json) and its one file.

    kind "web"    editor.js: a page's code (an ES module), which the Studio runs in a frame of its own
    kind "wvui"   editor.wasm: the pedal's editor (sdk/wvui.h) built for the Studio (tools/wvui_wasm.py)

Nothing of an editor runs here: this module lists the folders and hands a file's bytes to the page.

An editor that came in an effect package (docs/wvfx_package.md) is in `editors/<uid>/`, the pedal's own (kind "wvui") in
`editors/<uid>.pedal/`: a package may bring both. Its manifest has the package's
`uid` and `release`, the `crc` of its file and, in `package`, its author, licence and so on, for the editor to be
given on (packaged(), waveod_studio/pack.py). install() and remove() touch only those, and only while the file is the
one the package brought: a folder somebody wrote, or changed, stays as it is.
"""
import base64
import json
import os
import re
import zlib

MANIFEST = 'editor.json'
FORMAT = 1                                      # the manifest's "waveod-editor"
KINDS = {'web': 'editor.js', 'wvui': 'editor.wasm'}     # kind: its file when the manifest names none
MOST = 2 * 1024 * 1024                          # bytes of an editor's file
NAME = re.compile(r'^[A-Za-z0-9][A-Za-z0-9._-]{0,69}$')        # (a uid of 64 and .pedal: place())


class EditorError(ValueError):
    pass


def _block(v):
    """a block's id: a number, or its text ("0x57080007")"""
    if isinstance(v, bool):
        raise EditorError('block: not an id')
    if isinstance(v, int):
        n = v
    elif isinstance(v, str):
        try:
            n = int(v, 0)
        except ValueError:
            raise EditorError('block: %r is not an id' % v)
    else:
        raise EditorError('block: not an id')
    if not 0 < n <= 0xFFFFFFFF:
        raise EditorError('block: %r is not an id' % v)
    return n


def manifest(d):
    """a manifest as the page takes it: kind, abi, blocks [id], params, name {language: word}, entry. Raises
    EditorError with what is wrong."""
    if not isinstance(d, dict):
        raise EditorError('not an object')
    if d.get('waveod-editor') != FORMAT:
        raise EditorError('"waveod-editor" is not %d' % FORMAT)
    kind = d.get('kind')
    if kind not in KINDS:
        raise EditorError('kind: one of %s' % ', '.join(sorted(KINDS)))
    abi = d.get('abi')
    if isinstance(abi, bool) or not isinstance(abi, int) or abi < 1:
        raise EditorError('abi: a number from 1')
    blocks = d.get('blocks', [d['block']] if 'block' in d else None)
    if not isinstance(blocks, list) or not blocks or len(blocks) > 16:
        raise EditorError('block: the id of the block the editor is for')
    params = d.get('params')
    if isinstance(params, bool) or not isinstance(params, int) or not 0 <= params <= 32:
        raise EditorError('params: the number of parameters of the block')
    name = d.get('name')
    if isinstance(name, str):
        name = {'en': name}
    if (not isinstance(name, dict) or not isinstance(name.get('en'), str) or not name['en'].strip()
            or not all(isinstance(k, str) and isinstance(v, str) for k, v in name.items())):
        raise EditorError('name: the word on the button, or one per language with "en" among them')
    entry = d.get('entry', KINDS[kind])
    if not isinstance(entry, str) or not NAME.match(entry) or entry == MANIFEST:
        raise EditorError('entry: a file name')
    out = dict(kind=kind, abi=abi, blocks=[_block(b) for b in blocks], params=params,
               name={k: v.strip()[:24] for k, v in name.items()}, entry=entry)
    for k in ('uid', 'release'):                        # it came in a package
        if isinstance(d.get(k), str) and NAME.match(d[k]):
            out[k] = d[k]
    return out


def listing(root):
    """the editors under `root`: [{dir, problem ('' when it can be used), and the manifest's fields}], by folder"""
    out = []
    try:
        names = sorted(os.listdir(root))
    except OSError:
        return out
    for name in names:
        path = os.path.join(root, name, MANIFEST)
        if not NAME.match(name) or not os.path.isfile(path):
            continue
        try:
            with open(path, encoding='utf-8') as f:
                m = manifest(json.load(f))
            size = os.path.getsize(os.path.join(root, name, m['entry']))
            if size > MOST:
                raise EditorError('%s: %d bytes, more than %d' % (m['entry'], size, MOST))
            out.append(dict(m, dir=name, problem=''))
        except (OSError, ValueError) as e:
            out.append(dict(dir=name, problem='%s: %s' % (MANIFEST, e)))
    return out


def read(root, name):
    """an editor's file: {kind, text} for "web", {kind, data (base64)} for "wvui". Raises EditorError."""
    if not isinstance(name, str) or not NAME.match(name):
        raise EditorError('not an editor: %r' % (name,))
    try:
        with open(os.path.join(root, name, MANIFEST), encoding='utf-8') as f:
            d = json.load(f)
    except (OSError, ValueError) as e:                  # not there, not JSON, not UTF-8
        raise EditorError('%s: %s' % (MANIFEST, e))
    m = manifest(d)
    try:
        path = os.path.join(root, name, m['entry'])
        if os.path.getsize(path) > MOST:
            raise EditorError('%s: more than %d bytes' % (m['entry'], MOST))
        with open(path, 'rb') as f:
            data = f.read(MOST + 1)
    except OSError as e:
        raise EditorError(str(e))
    if m['kind'] == 'web':
        try:
            return dict(kind='web', text=data.decode('utf-8'))
        except UnicodeDecodeError:
            raise EditorError('%s: not UTF-8 text' % m['entry'])
    return dict(kind='wvui', data=base64.b64encode(data).decode('ascii'))


# ---------------------------------------------------------------- the editors of effect packages

def place(root, uid, kind='web'):
    """the folder of a package's editor of that kind (a uid has one dot, so `<uid>.pedal` is nobody's uid)"""
    return os.path.join(root, uid + ('.pedal' if kind == 'wvui' else ''))


def state(root, uid, kind='web'):
    """'free' (nothing there), 'package' (what install() left) or 'own' (somebody's work)"""
    folder, entry = place(root, uid, kind), KINDS[kind]
    if not os.path.isdir(folder) or not os.listdir(folder):
        return 'free'
    try:
        with open(os.path.join(folder, MANIFEST), encoding='utf-8') as f:
            d = json.load(f)
        with open(os.path.join(folder, entry), 'rb') as f:
            data = f.read()
    except (OSError, ValueError):
        return 'own'
    ours = isinstance(d, dict) and d.get('uid') == uid and d.get('kind') == kind and d.get('crc') == zlib.crc32(data) and \
        set(os.listdir(folder)) == {MANIFEST, entry}
    return 'package' if ours else 'own'


def install(root, uid, release, block, params, editor, info=None):
    """a package's editor ({kind, abi, name, data}) in its folder; `info`: what the package says of itself. False: the
    folder has somebody's own editor, left as it is. EditorError when the one there is for another block, OSError when
    it cannot be written."""
    kind = editor['kind']
    there, folder, entry = state(root, uid, kind), place(root, uid, kind), KINDS[kind]
    if there == 'own':
        return False
    if there == 'package':
        with open(os.path.join(folder, MANIFEST), encoding='utf-8') as f:
            if manifest(json.load(f))['blocks'] != [block]:         # a uid is one block's, whatever a file claims
                raise EditorError('the editor of %s here is for another block' % uid)
    man = {'waveod-editor': FORMAT, 'kind': kind, 'abi': editor['abi'], 'block': '0x%08X' % block, 'params': params,
           'name': editor['name'], 'entry': entry, 'uid': uid, 'release': release,
           'crc': zlib.crc32(editor['data']), 'package': dict(info or {})}
    manifest(man)                                       # EditorError before anything is written
    os.makedirs(folder, exist_ok=True)
    for name, data in ((entry, editor['data']),
                       (MANIFEST, (json.dumps(man, indent=2, ensure_ascii=False) + '\n').encode('utf-8'))):
        path = os.path.join(folder, name)
        with open(path + '.tmp', 'wb') as f:
            f.write(data)
        os.replace(path + '.tmp', path)
    return True


def packaged(root, uid, release, block, params):
    """(info, [editor {kind, abi, name, data}]) as install() was given them, or None: no editor of that release for that
    block, or somebody changed it"""
    info, out = {}, []
    for kind in KINDS if NAME.match(uid) else ():
        if state(root, uid, kind) != 'package':
            continue
        folder = place(root, uid, kind)
        try:
            with open(os.path.join(folder, MANIFEST), encoding='utf-8') as f:
                d = json.load(f)
            m = manifest(d)
            with open(os.path.join(folder, KINDS[kind]), 'rb') as f:
                data = f.read(MOST + 1)
        except (OSError, ValueError):
            continue
        if (m['kind'], m.get('release'), m['blocks'], m['params']) != (kind, release, [block], params) or len(data) > MOST:
            continue
        out.append(dict(kind=kind, abi=m['abi'], name=m['name'], data=data))
        if not info and isinstance(d.get('package'), dict):
            info = d['package']
    return (info, out) if out else None


def remove(root, uid, kinds=tuple(KINDS)):
    """the editors install() left for a package, taken away with its module. False: there is none, or it is
    somebody's own."""
    gone = False
    for kind in kinds:
        if state(root, uid, kind) == 'package':
            folder = place(root, uid, kind)
            for name in (MANIFEST, KINDS[kind]):
                os.remove(os.path.join(folder, name))
            os.rmdir(folder)
            gone = True
    return gone
