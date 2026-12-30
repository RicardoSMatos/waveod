"""Effect packages (.wvfx, docs/wvfx_package.md): one block's module with its editor for the Studio and its preview for
a web page.

    pk = wvfxpkg.read('tremolo.wvfx')               # checked: PackageError says what is wrong
    pk.uid, pk.release, pk.module, pk.elf           # .module: a wvlib.Module; .elf: its bytes, ready to install
    pk.editors, pk.preview                          # [{kind, abi, name, data}], bytes or None
    wvfxpkg.write(path, info, elf, editors, preview)        # or build(info, elf, ...): its bytes
    wvfxpkg.origin(elf)                             # (uid, release) a module carries, or None

A file may come from anyone: only the members the manifest names are read, each up to its limit. Nothing of a package
runs here.
"""
import io
import json
import os
import re
import struct
import zipfile
import zlib

from waveod_studio import editors as ed
from waveod_studio import wvlib

FORMAT, VERSION, EXT = 'waveod-effect', 1, '.wvfx'
MANIFEST, MODULE, PREVIEW = 'manifest.json', 'module.elf', 'preview/effect.wasm'
EDITOR = {'web': 'editors/studio.js', 'wvui': 'editors/pedal.wasm'}
MAX_FILE, MAX_MEMBERS = 8 << 20, 64
MAX_MANIFEST, MAX_ELF, MAX_EDITOR, MAX_PREVIEW = 64 << 10, 512 << 10, ed.MOST, 1 << 20
MAX_AUTHOR, MAX_TEXT = 80, 600
REQUIRES = ()                                   # the features of `requires` this reader knows
SECTION = '.wvfx.release'                       # in the module: uid NUL release NUL
SCREEN = '.wvui'                                # in the module: its screen on the pedal (src/sdk/wvui_image.h)
PREVIEW_ABI = 1
PREVIEW_EXPORTS = ('fx_abi', 'fx_block', 'fx_desc', 'fx_io', 'fx_knobs', 'fx_start', 'fx_status', 'fx_status_at')
PREVIEW_PAGES = 1024                            # 64 MB
# the block's screen on the pedal built for the Studio (an editor of kind "wvui": tools/wvui_wasm.py, src/sdk/wvui_wasm.c)
SCREEN_ABI = 1                                  # one more when the table of src/sdk/wvui.h gets a function
SCREEN_CALLS = ('param', 'set', 'nudge', 'title', 'changed', 'dock', 'dock_param', 'dock_param_as', 'box', 'label',
                'text', 'font', 'colour', 'place', 'show', 'ring', 'on_draw', 'on_touch', 'redraw', 'text_width',
                'line_height', 'disc', 'line', 'curve', 'word', 'fill', 'columns', 'status', 'tempo')
SCREEN_EXPORTS = ('wv_start', 'wv_id', 'wv_name', 'wv_flags', 'wv_create', 'wv_open', 'wv_refresh', 'wv_input', 'wv_live',
                  'wv_draw', 'wv_touch')
SCREEN_PAGES = 64                               # 4 MB
UID = re.compile(r'[a-z0-9][a-z0-9-]*\.[a-z0-9][a-z0-9-]*')
RESERVED = re.compile(r'(con|prn|aux|nul|com[0-9]|lpt[0-9])\.')      # not a folder's name on Windows (editors/<uid>/)
RELEASE = re.compile(r'(0|[1-9][0-9]{0,3})\.(0|[1-9][0-9]{0,3})\.(0|[1-9][0-9]{0,3})')
PART = re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]*')
INFO = ('uid', 'release', 'author', 'license', 'description', 'homepage', 'source', 'requires')


class PackageError(ValueError):
    pass


def release_key(release):
    """for comparing two releases"""
    return tuple(int(n) for n in release.split('.'))


# ---------------------------------------------------------------- the module's own note of where it is from

def origin(elf):
    """(uid, release) of a module, or None when it says nothing (or nothing that reads)"""
    try:
        names, secs = wvlib._elf_sections(bytes(elf))
        s = secs[names.index(SECTION)]
        uid, release, end = bytes(elf)[s[4]:s[4] + s[5]].decode('ascii').split('\0')
    except (ValueError, struct.error, IndexError):
        return None
    return (uid, release) if not end and is_uid(uid) and RELEASE.fullmatch(release) else None


def body(elf):
    """a number for what the pedal runs of a module: the same with and without the note of its origin"""
    elf = bytes(elf)
    try:
        names, secs = wvlib._elf_sections(elf)
        c = 0
        for i, (name, s) in enumerate(zip(names, secs)):
            if name != SECTION and i != struct.unpack_from('<H', elf, 50)[0]:      # (nor the sections' names)
                c = zlib.crc32(repr((name, s[1], s[2], s[3], s[5])).encode(), c)
                c = zlib.crc32(elf[s[4]:s[4] + s[5]] if s[1] != 8 else b'', c)
        return c
    except (ValueError, struct.error, IndexError):
        return zlib.crc32(elf)


# what installing a module does to the one of the same id in the pedal (docs/wvfx_package.md, "Installing over another
# block"); ASKS: only after the user says so
ASKS = ('rebuilt', 'back', 'other', 'unknown', 'unnamed')


def fate(elf, installed):
    """`installed`: the ELF in the pedal, None when the id is free.
    new      nothing is there
    same     the same module (at most the note of its origin is new)
    update   the same uid, an earlier release
    rebuilt  the same uid and release, another module
    back     the same uid, a later release
    other    another uid
    unknown  the one there does not say its origin, this one does
    unnamed  the other way round
    replace  neither says it"""
    if installed is None:
        return 'new'
    a, b = origin(elf), origin(installed)
    same = body(elf) == body(installed)
    if not a or not b:
        return 'same' if same else 'unknown' if a else 'unnamed' if b else 'replace'
    if a[0] != b[0]:
        return 'other'
    x, y = release_key(a[1]), release_key(b[1])
    return 'update' if x > y else 'back' if x < y else 'same' if same else 'rebuilt'


def with_origin(elf, uid, release):
    """the module with its note"""
    if SECTION in wvlib._elf_sections(elf)[0]:
        if origin(elf) == (uid, release):
            return bytes(elf)
        raise PackageError('the module already says it is %s %s' % (origin(elf) or ('?', '?')))
    return with_section(elf, SECTION, uid.encode() + b'\0' + release.encode() + b'\0')


def with_section(elf, name, data, align=1):
    """the module with one more section, not loaded, after all the others"""
    names, secs = wvlib._elf_sections(elf)
    if name in names:
        raise PackageError('the module already has a section %s' % name)
    shoff, = struct.unpack_from('<I', elf, 32)
    count, shstr = struct.unpack_from('<HH', elf, 48)
    secs = [list(s) for s in secs]
    s = secs[shstr]
    text = elf[s[4]:s[4] + s[5]]
    out = bytearray(elf[:shoff])                # (tools/wvfx.py build writes the section headers last)
    if len(elf) != shoff + 40 * count:
        raise PackageError('not a module of tools/wvfx.py build')

    def put(data):
        out.extend(b'\0' * (-len(out) % 4))
        out.extend(data)
        return len(out) - len(data)
    s[4], s[5] = put(text + name.encode() + b'\0'), len(text) + len(name) + 1
    secs.append([len(text), 1, 0, 0, put(data), len(data), 0, 0, align, 0])
    struct.pack_into('<I', out, 32, put(b''.join(struct.pack('<10I', *x) for x in secs)))
    struct.pack_into('<H', out, 48, count + 1)
    return bytes(out)



def has_screen(elf):
    """whether the module carries its block's screen on the pedal (a firmware from before editor protocol 33 passes over
    it)"""
    try:
        names, secs = wvlib._elf_sections(bytes(elf))
        return secs[names.index(SCREEN)][5] > 0
    except (ValueError, struct.error, IndexError):
        return False


def without_screen(elf):
    """the module without its screen on the pedal: what plays is the same"""
    names, secs = wvlib._elf_sections(elf)
    if SCREEN not in names:
        return bytes(elf)
    gone = names.index(SCREEN)
    at, size = secs[gone][4], secs[gone][5]
    if size % 4 or secs[gone][2]:               # (whole words, so nothing after it moves off its alignment; not loaded)
        return bytes(elf)
    out = bytearray(elf[:at] + elf[at + size:])
    shoff, = struct.unpack_from('<I', elf, 32)
    shoff -= size if shoff > at else 0
    struct.pack_into('<I', out, 32, shoff)
    for i, s in enumerate(secs):
        s = list(s)
        if i == gone:
            s[1:6] = [0] * 5
        elif s[4] > at:
            s[4] -= size
        struct.pack_into('<10I', out, shoff + 40 * i, *s)
    return bytes(out)


# ---------------------------------------------------------------- the WebAssembly files

def _leb(b, at):
    v = shift = 0
    while True:
        c = b[at]
        at += 1
        v |= (c & 0x7f) << shift
        shift += 7
        if not c & 0x80:
            return v, at
        if shift > 35:
            raise ValueError('a number too long')


def _wasm(b, what):
    """a WebAssembly module read, not compiled: imports [(module, name, kind)], exports {name: kind}, memories
    [(flags, most pages or None)]. kind: 0 a function, 2 a memory. PackageError when it does not read."""
    try:
        if b[:8] != b'\0asm\1\0\0\0':
            raise PackageError('%s is not a WebAssembly module' % what)
        imports, exports, memories, at = [], {}, [], 8

        def text(at):
            n, at = _leb(b, at)
            if at + n > len(b):
                raise ValueError('a name cut short')
            return b[at:at + n].decode('utf-8'), at + n

        def limits(at):
            flags = b[at]
            _, at = _leb(b, at + 1)
            most = None
            if flags & 1:
                most, at = _leb(b, at)
            return (flags, most), at
        while at < len(b):
            sec = b[at]
            size, at = _leb(b, at + 1)
            end = at + size
            if end > len(b):
                raise PackageError('%s is cut short' % what)
            if sec == 2:
                n, at = _leb(b, at)
                for _ in range(n):
                    mod, at = text(at)
                    name, at = text(at)
                    kind = b[at]
                    imports.append((mod, name, kind))
                    if kind == 0:
                        _, at = _leb(b, at + 1)
                    elif kind in (1, 2):
                        _, at = limits(at + (2 if kind == 1 else 1))
                    else:                           # (a global; no later kind is one either check takes)
                        at += 3
            if sec == 5:
                n, at = _leb(b, at)
                for _ in range(n):
                    m, at = limits(at)
                    memories.append(m)
            if sec == 7:
                n, at = _leb(b, at)
                for _ in range(n):
                    name, at = text(at)
                    exports[name] = b[at]
                    _, at = _leb(b, at + 1)
            at = end
    except (IndexError, ValueError) as e:
        if isinstance(e, PackageError):
            raise
        raise PackageError('%s does not read (%s)' % (what, e)) from None
    return imports, exports, memories


def _gives(what, exports, memories, wanted, pages):
    missing = [n for n in wanted if exports.get(n) != 0] + ([] if exports.get('memory') == 2 else ['memory'])
    if missing:
        raise PackageError('%s does not export %s' % (what, ', '.join(missing)))
    if len(memories) != 1 or memories[0][0] not in (0, 1):
        raise PackageError('%s needs one memory of its own, not shared' % what)
    if memories[0][1] is None or memories[0][1] > pages:
        raise PackageError('%s: its memory has no maximum of %d MB or less' % (what, pages >> 4))


def check_preview(b):
    """PackageError unless `b` is a WebAssembly module a page may start: no imports, the exports of the interface, a
    memory of its own with a maximum. It is not compiled here."""
    imports, exports, memories = _wasm(b, 'the preview')
    if imports:
        raise PackageError('the preview has imports')
    _gives('the preview', exports, memories, PREVIEW_EXPORTS, PREVIEW_PAGES)


def check_screen(b):
    """PackageError unless `b` is a block's screen the Studio may start: it calls the functions of src/sdk/wvui.h's
    table and nothing else, gives what the Studio calls, and has a memory of its own with a maximum"""
    imports, exports, memories = _wasm(b, 'the pedal editor')
    other = ['%s.%s' % (mod, name) for mod, name, kind in imports if mod != 'wvui' or kind or name not in SCREEN_CALLS]
    if other:
        raise PackageError('the pedal editor calls what interface %d does not have: %s' % (
            SCREEN_ABI, ', '.join(other[:5])))
    _gives('the pedal editor', exports, memories, SCREEN_EXPORTS, SCREEN_PAGES)


# ---------------------------------------------------------------- the manifest

def is_uid(v):
    return isinstance(v, str) and len(v) <= 64 and bool(UID.fullmatch(v)) and not RESERVED.match(v)


def is_path(v):
    return isinstance(v, str) and len(v) <= 100 and all(PART.fullmatch(p) for p in v.split('/'))


def _text(d, field, most):
    v = d.get(field)
    if v is not None and (not isinstance(v, str) or not v.strip() or len(v) > most):
        raise PackageError('%s: a text of up to %d characters' % (field, most))


def check_info(d):
    """the fields an author writes: PackageError with the first that is wrong"""
    if not is_uid(d.get('uid')):
        raise PackageError('uid: author.effect, of a-z 0-9 and -, up to 64 characters')
    if not isinstance(d.get('release'), str) or not RELEASE.fullmatch(d['release']):
        raise PackageError('release: three numbers, such as 1.0.0')
    _text(d, 'author', MAX_AUTHOR)
    _text(d, 'license', MAX_TEXT)
    v = d.get('description')
    if isinstance(v, dict):
        if not isinstance(v.get('en'), str):
            raise PackageError('description: one per language, with "en" among them')
        for k in v:
            _text(v, k, MAX_TEXT)
    else:
        _text(d, 'description', MAX_TEXT)
    for field in ('homepage', 'source'):
        _text(d, field, 300)
        if d.get(field) is not None and not re.fullmatch(r'https://[^\s"<>]+', d[field]):
            raise PackageError('%s: an https:// address' % field)
    v = d.get('requires', [])
    if not isinstance(v, list) or not all(isinstance(x, str) for x in v):
        raise PackageError('requires: a list of names')
    unknown = [x for x in v if x not in REQUIRES]
    if unknown:
        raise PackageError('needs a newer reader (%s)' % ', '.join(unknown))


def _entry(d, what):
    if not isinstance(d, dict):
        raise PackageError('%s: not an object' % what)
    if isinstance(d.get('abi'), bool) or not isinstance(d.get('abi'), int) or d['abi'] < 1:
        raise PackageError('%s: abi is a number from 1' % what)
    if not is_path(d.get('entry')):
        raise PackageError('%s: entry is a path in the package' % what)


def _check_manifest(d):
    if not isinstance(d, dict) or d.get('format') != FORMAT:
        raise PackageError('not an effect package')
    v = d.get('version')
    if isinstance(v, bool) or not isinstance(v, int) or v < 1:
        raise PackageError('version: a number from 1')
    if v > VERSION:
        raise PackageError('made for a newer reader (package version %d)' % v)
    check_info(d)
    if not is_path(d.get('module')):
        raise PackageError('module: a path in the package')
    eds = d.get('editors', [])
    if not isinstance(eds, list):
        raise PackageError('editors: a list')
    for e in eds:
        _entry(e, 'editors')
        try:
            ed.manifest({'waveod-editor': ed.FORMAT, 'kind': e.get('kind'), 'abi': e['abi'], 'block': 1, 'params': 0,
                         'name': e.get('name')})
        except ed.EditorError as x:
            raise PackageError('editors: %s' % x) from None
    if len({e['kind'] for e in eds}) != len(eds):
        raise PackageError('editors: two of one kind')
    if d.get('preview') is not None:
        _entry(d['preview'], 'preview')


# ---------------------------------------------------------------- reading and writing

class Package:
    """manifest, uid, release; module (wvlib.Module), elf; editors [{kind, abi, name, data}]; preview (bytes, None when
    there is none) and preview_abi"""

    def __init__(self, **kw):
        self.__dict__.update(kw)


def read(file):
    """a package from a path or a file object, checked whole"""
    try:
        if isinstance(file, (str, os.PathLike)):
            with open(file, 'rb') as f:
                data = f.read(MAX_FILE + 1)
        else:
            data = file.read(MAX_FILE + 1)
    except OSError as e:
        raise PackageError(str(e)) from None
    if len(data) > MAX_FILE:
        raise PackageError('more than %d MB' % (MAX_FILE >> 20))
    try:
        z = zipfile.ZipFile(io.BytesIO(data))
    except (zipfile.BadZipFile, ValueError, struct.error, NotImplementedError) as e:
        raise PackageError('not a zip (%s)' % e) from None
    with z:
        members = {}
        infos = z.infolist()
        if len(infos) > MAX_MEMBERS:
            raise PackageError('more than %d members' % MAX_MEMBERS)
        for i in infos:
            if i.filename.lower() in members:
                raise PackageError('%s is there twice' % i.filename)
            members[i.filename.lower()] = i

        def member(path, most):
            i = members.get(path.lower())
            if i is None or i.filename != path:
                raise PackageError('%s is missing' % path)
            if i.flag_bits & 1 or i.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED) or \
                    (i.external_attr >> 16) & 0o170000 not in (0, 0o100000):
                raise PackageError('%s: not a plain file' % path)
            try:
                with z.open(i) as f:                # (its CRC is checked at the end of the member)
                    body = f.read(most + 1)
            except (zipfile.BadZipFile, zlib.error, EOFError, OSError, ValueError, NotImplementedError,
                    RuntimeError) as e:
                raise PackageError('%s is damaged (%s)' % (path, e)) from None
            if len(body) > most:
                raise PackageError('%s: more than %d KB' % (path, most >> 10))
            return body

        try:
            man = json.loads(member(MANIFEST, MAX_MANIFEST).decode('utf-8'))
        except (UnicodeDecodeError, json.JSONDecodeError, RecursionError):
            raise PackageError('%s does not read' % MANIFEST) from None
        _check_manifest(man)
        elf = member(man['module'], MAX_ELF)
        eds = [dict(kind=e['kind'], abi=e['abi'], name=e['name'] if isinstance(e['name'], dict) else {'en': e['name']},
                    data=member(e['entry'], MAX_EDITOR)) for e in man.get('editors', [])]
        pv = man.get('preview')
        preview = member(pv['entry'], MAX_PREVIEW) if pv else None
    m = _module(elf)
    if origin(elf) != (man['uid'], man['release']):
        raise PackageError('the module says it is %s, the package %s %s' % (
            ' '.join(origin(elf) or ('of no known origin',)), man['uid'], man['release']))
    for e in eds:
        if e['kind'] == 'web':
            try:
                e['data'].decode('utf-8')
            except UnicodeDecodeError:
                raise PackageError('the web editor is not UTF-8 text') from None
        elif e['abi'] <= SCREEN_ABI:                # (a later one is not this reader's to judge)
            check_screen(e['data'])
    if pv and pv['abi'] == PREVIEW_ABI:             # (a later one is not this reader's to judge)
        check_preview(preview)
    return Package(manifest=man, uid=man['uid'], release=man['release'], module=m, elf=elf, editors=eds,
                   preview=preview, preview_abi=pv['abi'] if pv else None)


def _module(elf):
    try:
        m = wvlib.describe(elf)
        wvlib.Library().add(elf)                    # its id is one the library takes
        return m
    except wvlib.LibraryError as e:
        raise PackageError('the module: %s' % e) from None


def build(info, elf, editors=(), preview=None):
    """a package's bytes, checked by reading them. `info`: the fields of INFO; `editors`: [{kind, abi, name, data}];
    the module gets its origin here. The same contents give the same bytes."""
    unknown = [k for k in info if k not in INFO]
    if unknown:
        raise PackageError('not a field of a package: %s' % ', '.join(unknown))
    check_info(info)
    man = dict(format=FORMAT, version=VERSION)
    man.update((k, info[k]) for k in INFO if info.get(k) is not None)
    files = {MODULE: with_origin(elf, info['uid'], info['release'])}
    man['module'] = MODULE
    if editors:
        man['editors'] = [dict(kind=e['kind'], abi=e['abi'], entry=EDITOR[e['kind']], name=e['name']) for e in editors]
        files.update((EDITOR[e['kind']], e['data']) for e in editors)
    if preview is not None:
        man['preview'] = dict(abi=PREVIEW_ABI, entry=PREVIEW)
        files[PREVIEW] = preview
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w') as z:
        for name, body in [(MANIFEST, (json.dumps(man, indent=2, ensure_ascii=False) + '\n').encode('utf-8'))] + \
                list(files.items()):
            i = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            i.create_system, i.external_attr = 3, 0o100644 << 16
            z.writestr(i, body, zipfile.ZIP_DEFLATED, 9)
    read(io.BytesIO(b.getvalue()))
    return b.getvalue()


def write(path, info, elf, editors=(), preview=None):
    """a package (build()) at `path`: its Package. On an error nothing is left (and what was there stays)."""
    data = build(info, elf, editors, preview)
    pk = read(io.BytesIO(data))
    tmp = '%s.tmp' % path
    try:
        with open(tmp, 'wb') as f:
            f.write(data)
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)
    return pk
