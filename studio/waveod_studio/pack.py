"""Preset packs (.wvpack): one preset together with what it needs to sound the same on another pedal, the NAM and
Clone captures of its Clone blocks, the user IRs of its User IR blocks and of their MIC B, and the effect modules
of waveod's library it uses.

    manifest = pack.export(pedal, index, 'lead.wvpack')         # a stored preset and what it uses
    pk = pack.read('lead.wvpack')                                # checked: sizes, CRCs, the preset, the modules
    t = pack.survey(pedal, pk)                                   # what the receiving pedal holds
    items = pack.plan(pk, t, choices)                            # where each thing goes (nothing written)
    pack.apply(pedal, pk, index, choices)                        # written: modules, captures, IRs, then the preset

A pack is a zip: manifest.json, preset.wvp (waveod's preset format, as the pedal gave it), clone/NN.bin (a Clone
slot's bytes: a NAM capture, src/nam/capture.h, or the original's capture), ir/NN.bin (a user IR slot's 4096 bytes)
and modules/<id>.elf (a module of waveod's library, tools/wvfx.py build), with modules/<id>.wvfx beside it when it has
an editor for the Studio (an effect package, wvfxpkg.py, without its preview). Factory captures and effects the firmware
has are named in the manifest, never packed.

A preset refers to a Clone or user IR slot by its id (fw/catalog.h) and to MIC B's user IR by its place in MIC B's
list (knob 12 of a Cab / User IR slot, engine/cabir.h: Off, Same Cab, the factory cabs, the user IRs). On import
every capture and IR goes where the same bytes already are, else into a free slot (the one it had when that is
free), else where the user says; the preset's ids and MIC B values (scene values too) are changed to match.
Nothing the receiving pedal holds is replaced unless the user picks that slot; a module of a pack is installed
only when the user asks for it (it is native code), and one installed with the same id is kept unless the user
asks for the pack's.
"""
import datetime
import io
import json
import struct
import zipfile
import zlib

from waveod_studio import irs, nam, wvfxpkg, wvlib
from waveod_studio import protocol as P
from waveod_studio import wvpreset as WP
from waveod_studio.i18n import tr

FORMAT, VERSION, EXT = 'waveod-preset-pack', 1, '.wvpack'
MANIFEST, PRESET_FILE = 'manifest.json', 'preset.wvp'
MENU_CAB, MENU_IR, MENU_CLONE = 5, 6, 11
SPECIAL = (MENU_CAB, MENU_IR, MENU_CLONE)
KNOB_B_SOURCE, B_FIRST = 12, 2                      # src/engine/cabir.h CABIR_KNOB_B_SOURCE, CABIR_B_FIRST
NAM_BYTES = nam.HEADER + nam.NUM_WEIGHTS * 4
MAX_PRESET, MAX_MANIFEST, MAX_ELF = 0x1000, 0x40000, 0x100000
CLONE_KINDS = {P.CLONE_ORIGINAL: 'original', P.CLONE_NAM: 'nam', P.CLONE_NAM_48K: 'nam', P.CLONE_NAM_BROKEN: 'broken',
               P.CLONE_LONG: 'original'}       # a long IR 2 capture travels as its bytes, as the original's do
BYTE_KINDS = (P.CLONE_ORIGINAL, P.CLONE_LONG)   # slots compared by their bytes
# the actions of plan(): what happens to each thing the preset uses
OK_ACTIONS = ('reuse', 'write', 'replace', 'factory', 'changed', 'empty', 'skip', 'firmware', 'installed', 'keep',
              'install', 'missing')
BLOCKING = ('pick', 'conflict', 'no_room')


class PackError(ValueError):
    pass


def is_wv_id(id_):
    return id_ >> 24 == 0x57                       # src/sdk/wvfx.h WVFX_IS_ID


# ---------------------------------------------------------------------- what a preset uses
def mic_b_ir(value, cabs):
    """a MIC B source value (knob 12 of a Cab / User IR slot) -> the user IR it names, or None (Off, Same Cab, a
    factory cab)"""
    n = int(round(value)) - B_FIRST - cabs
    return n if 0 <= n < irs.SLOTS else None


def scene_values(pr):
    """[(slot, knob, offset of the first value in the SCENES chunk, count)] of the scene parameters"""
    b = pr.chunk(WP.SCENES)
    if not b or len(b) < 2:
        return []
    count, at = b[1], 2
    for _ in range(count):
        if at + 3 > len(b) or at + 3 + b[at + 2] > len(b):
            return []
        at += 3 + b[at + 2]
    if at >= len(b):
        return []
    n, at, out = b[at], at + 1, []
    for _ in range(n):
        if at + 2 + 4 * count > len(b):
            break
        out.append((b[at], b[at + 1], at + 2, count))
        at += 2 + 4 * count
    return out


def needs(pr, ir_ids, clone_ids, cabs):
    """What preset pr uses: dict(clones={slot: [preset slots]}, irs={slot: [preset slots]}, modules={id: menu}).
    ir_ids / clone_ids: {id: slot} of the pedal it was stored on (its catalog), cabs: its factory cabs."""
    clones, users, mods, mic = {}, {}, {}, set()
    for s in pr.slots():
        if s.menu == MENU_CLONE and s.id in clone_ids:
            clones.setdefault(clone_ids[s.id], []).append(s.slot)
        elif s.menu == MENU_IR and s.id in ir_ids:
            users.setdefault(ir_ids[s.id], []).append(s.slot)
        elif s.menu >= 0 and s.menu not in SPECIAL and is_wv_id(s.id):
            mods[s.id] = s.menu
        if s.menu in (MENU_CAB, MENU_IR):
            mic.add(s.slot)
            if len(s.knobs) > KNOB_B_SOURCE:
                n = mic_b_ir(s.knobs[KNOB_B_SOURCE], cabs)
                if n is not None:
                    users.setdefault(n, []).append(s.slot)
    b = pr.chunk(WP.SCENES)
    for slot, knob, at, count in scene_values(pr):
        if knob == KNOB_B_SOURCE and slot in mic:
            for k in range(count):
                n = mic_b_ir(struct.unpack_from('<f', b, at + 4 * k)[0], cabs)
                if n is not None and slot not in users.get(n, []):
                    users.setdefault(n, []).append(slot)
    return dict(clones=clones, irs=users, modules=mods)


def _ids(items):
    """a special menu's catalog -> ({id: slot}, {slot: id})"""
    return {e['id']: e['index'] for e in items}, {e['index']: e['id'] for e in items}


def _clone_reader(pedal):
    return lambda off, n: pedal.dump(irs.CLONE_FS_BASE + off, n)


def _clone_data(pedal, wanted, state=None):
    """{slot: None or dict(name, data)} for the Clone slots in `wanted`: the file system's read from the flash
    (irs.clone_slots), slots 25..33 from their own blocks, what they hold and their names as clones() reports them
    (state: its entries by slot, read when not given)"""
    wanted = list(wanted)
    fs = [n for n in wanted if n < irs.CLONE_FS_SLOTS]
    out = irs.clone_slots(_clone_reader(pedal), fs) if fs else {}
    ext = [n for n in wanted if n >= irs.CLONE_FS_SLOTS]
    if ext and state is None:
        state = {e['slot']: e for e in pedal.clones()}
    for n in ext:
        e = state.get(n)
        out[n] = None if not e or e['kind'] == P.CLONE_EMPTY else dict(
            name=e['name'] if e['named'] else '', data=bytes(pedal.dump(irs.clone_ext_at(n), irs.CLONE_DATA)))
    return out


# ---------------------------------------------------------------------- export
def _with_editor(m, editor_of):
    """module `m` as an effect package with its editors for the Studio, or None: it does not say its origin, or its
    package's editors are not here. The pack is made all the same."""
    origin = wvfxpkg.origin(m.elf)
    got = origin and editor_of and editor_of(origin[0], origin[1], m.id, len(m.params))
    if not got:
        return None
    info, eds = got
    info = {k: v for k, v in info.items() if k in wvfxpkg.INFO}
    for about in (info, {}):                            # (what it said of itself, unless somebody spoiled that)
        try:
            return wvfxpkg.build(dict(about, uid=origin[0], release=origin[1]), bytes(m.elf), eds)
        except wvfxpkg.PackageError:
            continue
    return None


def export(pedal, index, path, progress=None, library=None, editor_of=None):
    """Stored preset `index` and what it uses into a pack at `path`; the manifest. progress(done, total) counts the
    things read; library() gives the pedal's effect library (default pedal.library: a cached copy saves reading it);
    editor_of(uid, release, id, params) gives a module's editors kept on this computer (editors.packaged)."""
    info = pedal.info()
    _origin, data = pedal.get(index)
    pr = WP.Preset.decode(data)
    clone_ids, clone_at = _ids(pedal.catalog(MENU_CLONE))
    ir_ids, ir_at = _ids(pedal.catalog(MENU_IR))
    cabs = len(pedal.catalog(MENU_CAB))
    need = needs(pr, ir_ids, clone_ids, cabs)
    total = len(need['clones']) + len(need['irs']) + len(need['modules'])
    done = [0]

    def step():
        done[0] += 1
        if progress:
            progress(done[0], total)

    man = dict(format=FORMAT, version=VERSION, created=datetime.datetime.now().isoformat(timespec='seconds'),
               firmware=info['version'], protocol=info['protocol'], cabs=cabs,
               preset=dict(file=PRESET_FILE, name=pr.name.strip(), label=WP.preset_label(index)),
               clones=[], irs=[], modules=[])
    files = {PRESET_FILE: bytes(data)}

    if need['clones']:
        state = {e['slot']: e for e in pedal.clones()}
        got = _clone_data(pedal, sorted(need['clones']), state)      # None: no entry (factory or empty)
        for n in sorted(need['clones']):
            e = state.get(n) or dict(kind=P.CLONE_EMPTY, named=False, name='')
            item = dict(slot=n, id=clone_at.get(n, 0), name=e['name'], used_by=need['clones'][n])
            d = (got.get(n) or {}).get('data')
            if d is None:
                item['kind'] = 'factory' if e['kind'] == P.CLONE_ORIGINAL else 'empty'
            else:
                if nam.is_capture(d):
                    d = d[:NAM_BYTES]
                item.update(kind=CLONE_KINDS.get(e['kind'], 'original'), name=got[n]['name'] or e['name'],
                            file='clone/%02d.bin' % (n + 1), size=len(d), crc32=zlib.crc32(d))
                files[item['file']] = d
            man['clones'].append(item)
            step()

    if need['irs']:
        slots = pedal.user_irs()
        for n in sorted(need['irs']):
            s = slots[n] if n < len(slots) else None
            item = dict(slot=n, id=ir_at.get(n, 0), used_by=need['irs'][n])
            if s is None:
                item.update(kind='empty', name='')
            else:
                item.update(kind='user', name=s['name'], file='ir/%02d.bin' % (n + 1), size=len(s['data']),
                            crc32=zlib.crc32(s['data']))
                files[item['file']] = s['data']
            man['irs'].append(item)
            step()

    if need['modules']:
        kinds, lib = {}, None
        for menu in sorted(set(need['modules'].values())):
            for it in pedal.catalog(menu):
                kinds[(menu, it['id'])] = it
        for id_, menu in sorted(need['modules'].items()):
            it = kinds.get((menu, id_))
            item = dict(id=id_, menu=menu, name=it['name'] if it else '')
            if it is None or it['kind'] == 'missing':
                item['kind'] = 'missing'
            elif it['kind'] == 'module':                # a module: of the flash library, or of the update's
                lib = lib if lib is not None else (library or pedal.library)()
                m = lib.find(id_)
                if m is None:
                    item['kind'] = 'firmware'           # the update file's effect library has it
                elif m.problem:                         # not readable here: a pack with it would not open
                    item.update(kind='missing', name=m.name)
                else:
                    item.update(kind='module', name=m.name, category=m.category, file='modules/%08x.elf' % id_,
                                size=len(m.elf), crc32=zlib.crc32(m.elf))
                    files[item['file']] = bytes(m.elf)
                    package = _with_editor(m, editor_of)
                    if package:                         # beside the .elf, which readers from before it take
                        item['package'] = 'modules/%08x.wvfx' % id_
                        files[item['package']] = package
            else:
                item['kind'] = 'firmware'
            man['modules'].append(item)
            step()

    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr(MANIFEST, json.dumps(man, indent=1, ensure_ascii=False))
        for name, body in files.items():
            z.writestr(name, body)
    return man


# ---------------------------------------------------------------------- reading a pack
class Pack:
    def __init__(self, manifest, preset, files, packages=None):
        self.manifest, self.preset, self.files = manifest, preset, files
        self.packages = packages or {}              # module id: its wvfxpkg.Package

    @property
    def name(self):
        return self.manifest['preset'].get('name', '')

    def data(self, item):
        return self.files.get(item.get('file'))


def read(path):
    """a pack checked: the manifest's format, every file's size and CRC, the preset's format, each module's
    descriptor and id (PackError when anything is wrong). Only the files the manifest names are read. A module's
    effect package that does not read, or holds another module, is left out: the module is there without it, and
    `package_error` in its entry says why."""
    try:
        z = zipfile.ZipFile(path)
    except (OSError, zipfile.BadZipFile) as e:
        raise PackError(tr('py.pack_not_zip', error=e)) from None
    with z:
        def member(name, most, exact=None, crc=None):
            try:
                zi = z.getinfo(name)
            except KeyError:
                raise PackError(tr('py.pack_member_missing', name=name)) from None
            if zi.file_size > most or (exact is not None and zi.file_size != exact):
                raise PackError(tr('py.pack_member_size', name=name, size=zi.file_size))
            body = z.read(zi)
            if crc is not None and zlib.crc32(body) != crc:
                raise PackError(tr('py.pack_member_crc', name=name))
            return body

        try:
            man = json.loads(member(MANIFEST, MAX_MANIFEST).decode('utf-8'))
        except (UnicodeDecodeError, json.JSONDecodeError):
            raise PackError(tr('py.pack_not_pack')) from None
        if not isinstance(man, dict) or man.get('format') != FORMAT:
            raise PackError(tr('py.pack_not_pack'))
        if not isinstance(man.get('version'), int) or man['version'] > VERSION:
            raise PackError(tr('py.pack_newer', version=man.get('version')))
        try:
            preset = member(man['preset']['file'], MAX_PRESET)
            WP.Preset.decode(preset)
            files, packages = {}, {}
            for group in ('clones', 'irs', 'modules'):
                if not isinstance(man.setdefault(group, []), list) or \
                        not all(isinstance(x, dict) for x in man[group]):
                    raise PackError(tr('py.pack_manifest', error=group))
            for item in man['clones']:
                item['slot'], item['id'] = int(item['slot']), int(item.get('id', 0))
                if not 0 <= item['slot'] < irs.CLONE_SLOTS:
                    raise PackError(tr('py.pack_manifest', error='clone %d' % item['slot']))
                item['name'] = str(item.get('name') or '')
                if item.get('file'):
                    files[item['file']] = member(item['file'], irs.CLONE_DATA, crc=item.get('crc32'))
                    item.setdefault('kind', 'nam' if nam.is_capture(files[item['file']]) else 'original')
                else:
                    item['kind'] = item.get('kind') if item.get('kind') in ('factory', 'empty') else 'empty'
            for item in man['irs']:
                item['slot'], item['id'] = int(item['slot']), int(item.get('id', 0))
                if not 0 <= item['slot'] < irs.SLOTS:
                    raise PackError(tr('py.pack_manifest', error='ir %d' % item['slot']))
                item['name'] = str(item.get('name') or '')
                if item.get('file'):
                    files[item['file']] = member(item['file'], irs.DATA_SIZE, exact=irs.DATA_SIZE,
                                                 crc=item.get('crc32'))
                item['kind'] = 'user' if item.get('file') else 'empty'
            for item in man['modules']:
                item['id'], item['menu'] = int(item['id']), int(item['menu'])
                item['name'] = str(item.get('name') or '')
                if item.get('file'):
                    elf = member(item['file'], MAX_ELF, crc=item.get('crc32'))
                    try:
                        m = wvlib.describe(elf)
                    except (wvlib.LibraryError, struct.error, IndexError, ValueError) as e:
                        raise PackError(tr('py.pack_module_bad', name=item['name'], error=e)) from None
                    # the ids the library takes (wvlib.Library.add)
                    if m.id != item['id'] or m.menu != item['menu'] or not is_wv_id(m.id) or \
                            (m.id >> 16 & 0xff) != m.menu or m.menu >= wvlib.MENUS:
                        raise PackError(tr('py.pack_module_bad', name=item['name'], error='id %#x' % m.id))
                    files[item['file']] = elf
                    item['kind'] = 'module'
                    item['package_error'] = ''
                    if item.get('package') is not None:
                        try:
                            pk = wvfxpkg.read(io.BytesIO(member(str(item['package']), wvfxpkg.MAX_FILE)))
                            if pk.elf != elf:
                                raise PackError(tr('py.pack_package_other'))
                            packages[m.id] = pk
                        except (PackError, wvfxpkg.PackageError, zipfile.BadZipFile, zlib.error, RuntimeError,
                                NotImplementedError) as e:
                            item['package_error'] = str(e)
                else:
                    item['kind'] = item.get('kind') if item.get('kind') in ('firmware', 'missing') else 'missing'
            man['cabs'] = int(man.get('cabs') or 0)
            if not isinstance(man.get('preset'), dict):
                raise PackError(tr('py.pack_manifest', error='preset'))
        except (KeyError, TypeError, ValueError) as e:
            if isinstance(e, PackError):
                raise
            raise PackError(tr('py.pack_manifest', error=e)) from None
    return Pack(man, preset, files, packages)


# ---------------------------------------------------------------------- the receiving pedal
def survey(pedal, pk, library=None):
    """what the receiving pedal holds, as far as the pack needs it (plan()'s `t`); library() as export()'s"""
    man = pk.manifest
    t = dict(cabs=len(pedal.catalog(MENU_CAB)), clones=pedal.clones(), clone_data={}, irs=[None] * irs.SLOTS,
             modules={}, library=None, capacity=0)
    t['clone_ids'] = _ids(pedal.catalog(MENU_CLONE))[1]
    t['ir_ids'] = _ids(pedal.catalog(MENU_IR))[1]
    # the original's captures of the file system: compared with the pack's, and a factory slot is one without
    # an entry (clone_data holds the slots read that have one)
    want = {c['slot'] for c in man['clones'] if c['kind'] == 'factory'}
    if any(c.get('file') and c.get('kind') != 'nam' for c in man['clones']):
        want |= {e['slot'] for e in t['clones'] if e['kind'] in BYTE_KINDS}
    if want:
        got = _clone_data(pedal, sorted(want), {e['slot']: e for e in t['clones']})
        t['clone_data'] = {n: g['data'] for n, g in got.items() if g}
    if man['irs']:
        t['irs'] = pedal.user_irs()
        names = pedal.ir_names()
        t['ir_names'] = names
    if man['modules']:
        for menu in sorted({m['menu'] for m in man['modules']}):
            for it in pedal.catalog(menu):
                t['modules'][(menu, it['id'])] = it['kind']
        if any(m.get('file') for m in man['modules']):
            t['library'] = (library or pedal.library)()
            t['capacity'] = pedal.library_info()['capacity']
    return t


def _nam_header(d):
    loud, rate, crc, flags = struct.unpack_from('<ffII', d, 8)
    return crc, flags, rate, loud


def _same_clone(item, data, e, t):
    """whether target Clone slot e holds the bytes `data` of the pack's item"""
    if e['kind'] in (P.CLONE_NAM, P.CLONE_NAM_48K) and nam.is_capture(data):
        crc, flags, rate, loud = _nam_header(data)
        return (e.get('crc'), e.get('flags')) == (crc, flags) and abs(e.get('sample_rate', 0) - rate) < 0.5 and \
            abs(e.get('loudness', 0) - loud) < 1e-4
    have = t['clone_data'].get(e['slot'])
    return have is not None and e['kind'] in BYTE_KINDS and have[:len(data)] == data and \
        all(b == 0xFF for b in have[len(data):])


def _slot_options(kind, t, same):
    if kind == 'clone':
        return [dict(slot=e['slot'], name=e['name'], used=e['kind'] != P.CLONE_EMPTY, same=e['slot'] in same)
                for e in t['clones']]
    names = t.get('ir_names') or [''] * irs.SLOTS
    return [dict(slot=n, name=(t['irs'][n] or {}).get('name') or names[n], used=t['irs'][n] is not None,
                 same=n in same) for n in range(irs.SLOTS)]


def plan(pk, t, choices=None):
    """Where each thing the pack brings goes, nothing written: [dict(key, type ('clone', 'ir', 'module'), src, name,
    kind, action, dst, options, size)]. choices: {key: slot | 'skip' | 'install' | 'replace' | 'keep'} the user set.
    Actions: reuse (the same bytes are at dst), write (dst is free), replace (dst is used: the user picked it),
    factory (the factory capture is still there), changed (the factory capture's slot holds something else now: the
    preset plays that), empty (the slot was empty when the pack was made), skip (left out: the preset's reference
    stays as it was), pick (no free slot: the user must choose; blocks), conflict (two things for one slot; blocks);
    modules: firmware (the receiving firmware has the effect), installed (the same module is there), keep (another
    version with the same id, or another effect, is there and stays: `fate`, wvfxpkg.fate, and `old` say which), install (the user asked for it), replace (the pack's replaces the
    other version), skip (not installed: the block shows as missing), missing (in neither), no_room (the library
    would not fit; blocks)."""
    choices = choices or {}
    man, items, taken = pk.manifest, [], {}
    # slots the preset keeps pointing at (nothing packed for them, or left out): never filled automatically
    reserved = {(kind, c['slot']) for kind, group in (('clone', man['clones']), ('ir', man['irs'])) for c in group
                if not c.get('file') or choices.get('%s:%d' % (kind, c['slot'])) == 'skip'}

    def place(kind, item, same, free):
        key = '%s:%d' % (kind, item['slot'])
        it = dict(key=key, type=kind, src=item['slot'], name=item.get('name', ''), kind=item['kind'],
                  size=item.get('size', 0), dst=None)
        data = pk.data(item)
        if data is None:
            it['action'] = item['kind'] if item['kind'] in ('factory', 'empty') else 'empty'
            it['dst'] = item['slot']
            if kind == 'clone' and item['kind'] == 'factory':
                e = next((x for x in t['clones'] if x['slot'] == item['slot']), None)
                if not e or e['kind'] != P.CLONE_ORIGINAL or item['slot'] in t['clone_data']:
                    it['action'] = 'changed'
            taken.setdefault((kind, it['dst']), []).append(it)
            items.append(it)
            return
        it['options'] = _slot_options(kind, t, same)
        pick = choices.get(key)
        if pick == 'skip':
            it['action'], it['dst'] = 'skip', item['slot']
        elif isinstance(pick, int) and 0 <= pick < len(it['options']):
            it['dst'] = pick
            it['action'] = 'reuse' if pick in same else 'write' if pick in free else 'replace'
        elif same:
            it['action'], it['dst'] = 'reuse', item['slot'] if item['slot'] in same else same[0]
        else:
            open_ = [n for n in free if (kind, n) not in taken and (kind, n) not in reserved and n not in same]
            if open_:
                it['action'], it['dst'] = 'write', item['slot'] if item['slot'] in open_ else open_[0]
            else:
                it['action'] = 'pick'
        if it['action'] in ('write', 'replace', 'reuse', 'skip'):
            taken.setdefault((kind, it['dst']), []).append(it)
        items.append(it)

    clone_free = [e['slot'] for e in t['clones'] if e['kind'] == P.CLONE_EMPTY]
    for c in man['clones']:
        data = pk.data(c)
        same = [e['slot'] for e in t['clones'] if data is not None and _same_clone(c, data, e, t)]
        place('clone', c, same, clone_free)
    ir_free = [n for n in range(irs.SLOTS) if t['irs'][n] is None]
    for c in man['irs']:
        data = pk.data(c)
        same = [n for n in range(irs.SLOTS) if data is not None and t['irs'][n] is not None and
                t['irs'][n]['data'][:irs.DATA_SIZE] == data]
        place('ir', c, same, ir_free)
    for share in taken.values():                    # a slot written for one thing and used by another
        if len(share) > 1:
            for it in share:
                if it['action'] in ('write', 'replace'):
                    it['action'] = 'conflict'

    lib =wvlib.Library(list(t['library'].modules)) if t['library'] is not None else None
    grew = False
    for m in man['modules']:
        key = 'module:%08x' % m['id']
        it = dict(key=key, type='module', src=m['id'], name=m.get('name', ''), kind=m['kind'], menu=m['menu'],
                  size=m.get('size', 0), dst=None, category=m.get('category', ''), fate='', uid='', release='', old=None,
                  screen=False)
        have = t['modules'].get((m['menu'], m['id']))
        if have == 'missing':
            have = None
        elf = pk.data(m)
        it['screen'] = elf is not None and wvfxpkg.has_screen(elf)
        pick = choices.get(key)
        old = lib.find(m['id']) if lib is not None else None
        if have is not None and have != 'module':
            it['action'] = 'firmware'
        elif elf is None:                           # not packed: present here as the pack's pedal had it, or not
            it['action'] = 'missing' if have is None else 'firmware' if m['kind'] == 'firmware' else 'installed'
        elif have == 'module':
            if old is None:                         # not the flash library's: the update file's effect library
                it['action'] = 'firmware'
            else:
                it['fate'] = wvfxpkg.fate(elf, old.elf)
                it['uid'], it['release'] = wvfxpkg.origin(elf) or ('', '')
                was = wvfxpkg.origin(old.elf) or ('', '')
                it['old'] = dict(name=old.name, uid=was[0], release=was[1])
                it['action'] = 'installed' if it['fate'] == 'same' else 'replace' if pick == 'replace' else 'keep'
        else:
            it['action'] = 'install' if pick == 'install' else 'skip'
        if it['action'] in ('install', 'replace'):
            lib = lib if lib is not None else wvlib.Library()
            lib.add(elf)
            grew = True
        items.append(it)
    if grew and t['capacity'] and len(lib.pack()) > t['capacity']:
        for it in items:
            if it['type'] == 'module' and it['action'] in ('install', 'replace'):
                it['action'] = 'no_room'
    return items


def ready(items):
    return not any(it['action'] in BLOCKING for it in items)


# ---------------------------------------------------------------------- the preset for the receiving pedal
def _slot_chunk(body):
    slot, on, menu, index, id_, n = struct.unpack_from('<BBbhIB', body)
    n = min(n, (len(body) - 10) // 4)
    return [slot, on, menu, index, id_, n], list(struct.unpack_from('<%df' % n, body, 10)), body[10 + 4 * n:]


def remap(preset, man, t, items):
    """the pack's preset bytes with its Clone / user IR ids and MIC B values changed to the slots `items` chose"""
    clone_to = {it['src']: it['dst'] for it in items if it['type'] == 'clone' and it['dst'] is not None}
    ir_to = {it['src']: it['dst'] for it in items if it['type'] == 'ir' and it['dst'] is not None}
    clone_src = {c['id']: c['slot'] for c in man['clones'] if c.get('id')}
    ir_src = {c['id']: c['slot'] for c in man['irs'] if c.get('id')}
    src_cabs, dst_cabs = man.get('cabs') or t['cabs'], t['cabs']

    def mic(v):
        n = mic_b_ir(v, src_cabs)
        if n is None:
            return v
        return float(B_FIRST + dst_cabs + ir_to.get(n, n))

    pr = WP.Preset.decode(preset)
    mic_slots = set()
    for k, (tag, body) in enumerate(pr.chunks):
        if tag != WP.SLOT or len(body) < 10:
            continue
        head, knobs, rest = _slot_chunk(body)
        slot, menu, id_ = head[0], head[2], head[4]
        if menu == MENU_CLONE and id_ in clone_src and clone_src[id_] in clone_to:
            dst = clone_to[clone_src[id_]]
            head[3], head[4] = dst, t['clone_ids'].get(dst, id_)
        elif menu == MENU_IR and id_ in ir_src and ir_src[id_] in ir_to:
            dst = ir_to[ir_src[id_]]
            head[3], head[4] = dst, t['ir_ids'].get(dst, id_)
        if menu in (MENU_CAB, MENU_IR):
            mic_slots.add(slot)
            if len(knobs) > KNOB_B_SOURCE:
                knobs[KNOB_B_SOURCE] = mic(knobs[KNOB_B_SOURCE])
        pr.chunks[k] = (tag, struct.pack('<BBbhIB', *head) + struct.pack('<%df' % len(knobs), *knobs) + rest)
    sc = pr.chunk(WP.SCENES)
    if sc:
        b = bytearray(sc)
        for slot, knob, at, count in scene_values(pr):
            if knob == KNOB_B_SOURCE and slot in mic_slots:
                for j in range(count):
                    v = struct.unpack_from('<f', b, at + 4 * j)[0]
                    struct.pack_into('<f', b, at + 4 * j, mic(v))
        pr.set_chunk(WP.SCENES, bytes(b))
    return pr.encode()


def apply(pedal, pk, index, choices=None, progress=None, library=None):
    """The pack into the pedal: the modules asked for (one library write), the captures and IRs that need a slot,
    then the preset at `index` with its references changed to match. The plan is made again against what the pedal
    holds now; nothing is written when it has a blocking item (PackError). (the items as written, the library
    written or None)"""
    t = survey(pedal, pk, library)
    items = plan(pk, t, choices)
    if not ready(items):
        raise PackError(tr('py.pack_not_ready'))
    writes = [it for it in items if it['type'] != 'module' and it['action'] in ('write', 'replace')]
    mods = [it for it in items if it['type'] == 'module' and it['action'] in ('install', 'replace')]
    total = len(writes) + len(mods) + 1
    done = [0]

    def step():
        done[0] += 1
        if progress:
            progress(done[0], total)

    by_key = {('clone', c['slot']): c for c in pk.manifest['clones']}
    by_key.update({('ir', c['slot']): c for c in pk.manifest['irs']})
    lib = None
    if mods:
        lib = wvlib.Library(list(t['library'].modules) if t['library'] is not None else [])     # the cached one kept
        protocol = pedal.info()['protocol']
        for it in mods:
            m = next(x for x in pk.manifest['modules'] if x['id'] == it['src'])
            try:
                wvlib.check_protocol(lib.add(pk.data(m)), protocol)
            except wvlib.LibraryError as e:         # nothing is written yet
                raise PackError(str(e)) from None
        pedal.write_library(lib.pack())
        for _ in mods:
            step()
    for it in writes:
        item = by_key[(it['type'], it['src'])]
        name = (item.get('name') or '').strip()[:irs.NAME_MAX] or ('Pack %d' % (it['src'] + 1))
        if it['type'] == 'clone':
            pedal.write_clone(it['dst'], name, pk.data(item))
        else:
            pedal.write_ir(it['dst'], name, pk.data(item))
        step()
    pedal.put(index, remap(pk.preset, pk.manifest, t, items))
    step()
    return items, lib
