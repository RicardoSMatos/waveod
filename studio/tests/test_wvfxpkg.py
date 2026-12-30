"""Effect packages (waveod_studio/wvfxpkg.py, docs/wvfx_package.md): written, read back, and refused in the ways a file
from anyone can be wrong. With the toolchains there (Arm, zig cc, Node, unicorn), tools/wvfx.py pack too, and a preview
that is not the module's."""
import importlib.util, io, json, os, re, shutil, struct, subprocess, sys, tempfile, zipfile
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.dirname(HERE))
from waveod_studio import bench, wvfxpkg as W, wvlib  # noqa: E402
import test_pack  # noqa: E402

failed = 0
def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond

def refused(what, call, says):
    try:
        call()
    except W.PackageError as e:
        check(says in str(e), '%s: %s' % (what, e))
    except Exception as e:                      # anything else would reach the user as a crash
        check(False, '%s: %s: %s' % (what, type(e).__name__, e))
    else:
        check(False, '%s: taken' % what)

# ---------------------------------------------------------------- a preview's file, made by hand
def leb(n):
    out = bytearray()
    while True:
        out.append(n & 0x7f | (0x80 if n > 0x7f else 0)); n >>= 7
        if not n:
            return bytes(out)
def wasm(exports=W.PREVIEW_EXPORTS + ('memory',), memory=b'\x01\x01\x02', imports=False):
    sec = lambda i, body: bytes([i]) + leb(len(body)) + body
    b = b'\0asm\1\0\0\0'
    if imports:
        b += sec(2, b'\x01' + b'\x03env' + b'\x01f' + b'\0\0')
    b += sec(5, b'\x01' + memory)
    return b + sec(7, leb(len(exports)) + b''.join(
        leb(len(n)) + n.encode() + (b'\x02\0' if n == 'memory' else b'\0\0') for n in exports))

INFO = dict(uid='someone.my-effect', release='1.2.0', author='Someone', license='MIT',
            description={'en': 'It plays.', 'pt-BR': 'Ele toca, com acentuação.'}, homepage='https://example.org/x')
WEB = dict(kind='web', abi=1, name={'en': 'Steps', 'pt-BR': 'Passos'}, data='export default { abi: 1 }; // é'.encode())

def values():
    for v, good in (('a.b', 1), ('some-one.my-effect-2', 1), ('A.b', 0), ('a/b', 0), ('a', 0), ('a.b.c', 0), ('-a.b', 0),
                    ('a.b\n', 0), ('a' * 40 + '.' + 'b' * 24, 0), (5, 0)):
        check(W.is_uid(v) == bool(good), 'uid %r %s' % (v, 'taken' if good else 'refused'))
    for v, good in (('module.elf', 1), ('editors/studio.js', 1), ('../x', 0), ('/x', 0), ('a//b', 0), ('a\\b', 0),
                    ('.x', 0), ('C:/x', 0), ('x' * 101, 0), ('', 0)):
        check(W.is_path(v) == bool(good), 'path %r %s' % (v[:20], 'taken' if good else 'refused'))
    check(W.release_key('1.10.0') > W.release_key('1.9.9'), '1.10.0 is later than 1.9.9')
    for field, v in (('release', '1.0'), ('release', '01.0.0'), ('release', '1.0.0-beta'), ('uid', None),
                     ('author', 'x' * 81), ('description', {'pt-BR': 'x'}), ('description', 'x' * 601),
                     ('homepage', 'http://x'), ('source', 'javascript:x'), ('license', 3)):
        refused('%s = %r' % (field, str(v)[:20]), lambda: W.check_info(dict(INFO, **{field: v})), field)
    refused('a feature nobody knows', lambda: W.check_info(dict(INFO, requires=['later'])), 'later')

def previews():
    W.check_preview(wasm()); check(True, 'a preview with the interface')
    refused('with an import', lambda: W.check_preview(wasm(imports=True)), 'imports')
    refused('without fx_block', lambda: W.check_preview(
        wasm([e for e in W.PREVIEW_EXPORTS if e != 'fx_block'] + ['memory'])), 'fx_block')
    refused('without its memory', lambda: W.check_preview(wasm(W.PREVIEW_EXPORTS)), 'memory')
    refused('memory with no maximum', lambda: W.check_preview(wasm(memory=b'\0\1')), 'maximum')
    refused('65 MB', lambda: W.check_preview(wasm(memory=b'\1\1' + leb(1040))), 'maximum')
    refused('shared memory', lambda: W.check_preview(wasm(memory=b'\3\1\2')), 'shared')
    refused('not WebAssembly', lambda: W.check_preview(b'\x7fELF'), 'WebAssembly')
    whole, taken = wasm(), []
    for n in range(8, len(whole)):
        try:
            W.check_preview(whole[:n])
            taken.append(n)
        except W.PackageError:
            pass
    check(not taken, 'cut short anywhere: refused')

def screens():
    """the pedal's screen built for the Studio (an editor of kind "wvui")"""
    S = test_pack.screen_wasm
    W.check_screen(S()); check(True, 'a screen with the interface')
    W.check_screen(S(calls=('param', 'box'))); check(True, '... that calls less of it')
    refused('a call this interface does not have', lambda: W.check_screen(S(calls=W.SCREEN_CALLS + ('later',))), 'wvui.later')
    refused('a call of another module', lambda: W.check_screen(S(mod='env')), 'env.param')
    refused("a memory that is the page's", lambda: W.check_screen(S(calls=('param',), kind=2)), 'wvui.param')
    refused('a global import', lambda: W.check_screen(S(calls=('param',), kind=3)), 'wvui.param')
    refused('without wv_draw', lambda: W.check_screen(S(exports=[e for e in W.SCREEN_EXPORTS if e != 'wv_draw'])), 'wv_draw')
    refused('memory with no maximum', lambda: W.check_screen(S(memory=b'\0\1')), 'maximum of 4 MB')
    refused('5 MB', lambda: W.check_screen(S(memory=b'\1\1' + leb(80))), 'maximum of 4 MB')
    refused('a preview in its place', lambda: W.check_screen(wasm()), 'export')
    whole, taken = S(), []
    for n in range(8, len(whole)):
        try:
            W.check_screen(whole[:n]); taken.append(n)
        except W.PackageError:
            pass
    check(not taken, 'cut short anywhere: refused')
    # the names are the table's: one more function there is another interface (SCREEN_ABI)
    src = open(os.path.join(ROOT, 'src', 'sdk', 'wvui_wasm.c'), encoding='utf-8').read()
    ts = open(os.path.join(ROOT, 'studio', 'ui', 'src', 'lib', 'wvui.ts'), encoding='utf-8').read()
    ts = ts[ts.index('const TABLE = ['):]
    check(tuple(re.findall(r'^PAGE\((\w+)\)', src, re.M)) == W.SCREEN_CALLS == tuple(re.findall(r"'(\w+)'", ts[:ts.index(']', 15)])),
          "the calls: the pedal's table, the Studio's and the package reader's agree")
    ed = open(os.path.join(ROOT, 'studio', 'ui', 'src', 'lib', 'editors.ts'), encoding='utf-8').read()
    check('const SCREEN_ABI = %d;' % W.SCREEN_ABI in ed, '... and the version')

def with_screen(elf, noted):
    """the module's screen on the pedal (src/sdk/wvui_image.h) is a section nothing else minds"""
    screen = b'WVUI' + bytes(range(256)) * 4
    drawn = W.with_section(elf, W.SCREEN, screen, 4)
    both = W.with_origin(drawn, INFO['uid'], '1.2.0')
    say = lambda e: {k: v for k, v in vars(wvlib.describe(e)).items() if k != 'elf'}
    check(say(both) == say(elf), 'a module with a screen and a note reads as the one without')
    check(W.origin(both) == (INFO['uid'], '1.2.0'), '... its note read')
    check(W.fate(both, W.with_origin(elf, INFO['uid'], '1.2.0')) == 'rebuilt' and W.fate(both, drawn) == 'same'
          and W.body(both) == W.body(drawn) != W.body(elf), 'the screen is part of the module, its note is not')
    lib = wvlib.Library(); lib.add(both)
    check(wvlib.Library.parse(lib.pack()).modules[0].elf == both, "both in the pedal's library")
    for what, e, want in (('drawn', drawn, elf), ('drawn and noted', both, noted)):
        bare = W.without_screen(e)
        names, secs = wvlib._elf_sections(bare)
        old, was = wvlib._elf_sections(want)
        same = all(bare[secs[names.index(n)][4]:][:s[5]] == want[s[4]:][:s[5]] and secs[names.index(n)][1:4] == s[1:4]
                   for n, s in zip(old, was) if n and s[1] != 8 and n != '.shstrtab')
        check(same and say(bare) == say(elf) and len(bare) <= len(e) - len(screen) and screen[:64] not in bare,
              'the screen taken out (%s): the rest as it was' % what)
    check(W.without_screen(elf) == elf, 'none to take out')
    check(W.has_screen(drawn) and not W.has_screen(elf) and not W.has_screen(W.without_screen(drawn)) and
          not W.has_screen(b'\x7fELF' + bytes(20)) and not W.has_screen(b''), 'whether a module has one, broken ones too')

    sent = []
    class Pedal:
        def request(self, cmd, body, timeout=0):
            sent.append(body[12:])
            return body[:4] + bytes(4)
    large = W.with_section(elf, W.SCREEN, bytes(bench.ELF_MAX - len(elf)), 4)
    bench.send_elf(Pedal(), large)
    check(len(large) > bench.ELF_MAX and len(b''.join(sent)) <= bench.ELF_MAX and say(b''.join(sent)) == say(elf),
          'too large for the bench only with its screen: sent without it')

def packages(elf, tmp):
    m, path = wvlib.describe(elf), os.path.join(tmp, 'x.wvfx')
    pk = W.write(path, INFO, elf, [WEB], wasm())
    check((pk.uid, pk.release, pk.module.id, pk.module.params) == (INFO['uid'], '1.2.0', m.id, m.params),
          'written and read back')
    check(pk.editors[0]['data'] == WEB['data'] and pk.preview == wasm()
          and pk.manifest['description'] == INFO['description'], 'its editor, preview and texts')
    check(W.origin(elf) is None and W.origin(pk.elf) == (INFO['uid'], '1.2.0'), 'the module says where it is from')
    lib = wvlib.Library(); lib.add(pk.elf)
    check(W.origin(wvlib.Library.parse(lib.pack()).modules[0].elf) == (INFO['uid'], '1.2.0'),
          "... and does in the pedal's library")
    check(W.with_origin(pk.elf, INFO['uid'], '1.2.0') == pk.elf, 'said once')
    refused('another origin over it', lambda: W.with_origin(pk.elf, 'x.y', '1.0.0'), 'already')
    with_screen(elf, pk.elf)
    first = open(path, 'rb').read()
    W.write(path, INFO, elf, [WEB], wasm())
    check(open(path, 'rb').read() == first, 'the same contents, the same bytes')
    refused('a field nobody knows', lambda: W.write(path, dict(INFO, name='x'), elf), 'name')
    refused('a bad preview', lambda: W.write(path, INFO, elf, [], b'no'), 'WebAssembly')
    check(open(path, 'rb').read() == first and 'x.wvfx.tmp' not in os.listdir(tmp),
          'an error leaves the old file as it was')
    check(not W.write(os.path.join(tmp, 'y.wvfx'), INFO, elf).editors, 'a module alone')

    with zipfile.ZipFile(path) as z:
        files = {i.filename: z.read(i) for i in z.infolist()}
    man = json.loads(files['manifest.json'])
    def made(change=None, manifest=None, raw=None, method=zipfile.ZIP_DEFLATED):
        f = dict(files, **(change or {}))
        f['manifest.json'] = raw if raw is not None else json.dumps(dict(man, **(manifest or {}))).encode()
        b = io.BytesIO()
        with zipfile.ZipFile(b, 'w', method) as z:
            for n, d in f.items():
                if d is not None:
                    z.writestr(n, d)
        return b.getvalue()
    rd = lambda b: (lambda: W.read(io.BytesIO(b)))
    check(rd(made(manifest=dict(later={'x': 1}), change={'notes/x.txt': b'?'}))().uid == INFO['uid'],
          'unknown fields and members: passed over')
    refused('not a zip', rd(b'nothing'), 'zip')
    refused('a preset pack', rd(made(manifest=dict(format='waveod-preset-pack'))), 'not an effect package')
    refused('a later version', rd(made(manifest=dict(version=2))), 'newer')
    refused('version true', rd(made(manifest=dict(version=True))), 'version')
    refused('a manifest that is a list', rd(made(raw=b'[]')), 'not an effect package')
    refused('a manifest of brackets', rd(made(raw=b'[' * 60000)), 'does not read')
    refused('no module', rd(made({'module.elf': None})), 'module.elf')
    refused('a path out of the package', rd(made(manifest=dict(module='../module.elf'))), 'path')
    refused('a module that is none', rd(made({'module.elf': b'\x7fELF'})), 'module')
    refused('a module without its origin', rd(made({'module.elf': elf})), 'origin')
    refused("another release than the module's", rd(made(manifest=dict(release='1.3.0'))), '1.2.0')
    both = W.read(io.BytesIO(W.build(INFO, elf, [WEB, dict(kind='wvui', abi=1, name={'en': 'Curve'}, data=test_pack.screen_wasm())])))
    check([e['kind'] for e in both.editors] == ['web', 'wvui'], "the Studio's editor and the pedal's in one package")
    refused("a pedal's screen that is none", lambda: W.build(INFO, elf, [dict(kind='wvui', abi=1, name={'en': 'C'}, data=b'no')]), 'WebAssembly')
    check(W.read(io.BytesIO(W.build(INFO, elf, [dict(kind='wvui', abi=2, name={'en': 'C'}, data=b'later')]))).editors[0]['abi'] == 2,
          'one of a later interface: not judged, the rest is good')
    refused('an editor of no kind', rd(made(manifest=dict(editors=[dict(man['editors'][0], kind='exe')]))), 'kind')
    refused('two web editors', rd(made(manifest=dict(editors=man['editors'] * 2))), 'two')
    refused('an editor that is not text', rd(made({'editors/studio.js': b'\xff\xfe'})), 'UTF-8')
    refused('a manifest too big', rd(made(raw=b' ' * (W.MAX_MANIFEST + 1))), 'KB')
    refused('an editor too big', rd(made({'editors/studio.js': b' ' * (W.MAX_EDITOR + 1)})), 'KB')
    refused('too many members', rd(made({'n%d' % i: b'' for i in range(70)})), 'members')
    refused('another compression', rd(made(method=zipfile.ZIP_BZIP2)), 'plain')
    refused('one name twice', rd(made({'MODULE.elf': b''})), 'twice')
    pk = rd(made(manifest=dict(preview=dict(man['preview'], abi=2)), change={'preview/effect.wasm': b'later'}))()
    check(pk.preview_abi == 2 and pk.module.id == m.id, 'a later preview: the rest is still good')
    big = bytearray(made({'editors/studio.js': b' ' * (W.MAX_EDITOR + 1)}))
    struct.pack_into('<I', big, big.rindex(b'editors/studio.js') - 46 + 24, 10)      # the directory's word on its size
    refused('a size that lies', rd(bytes(big)), 'studio.js')
    crashes = 0
    for n in range(0, len(first), 7):           # a byte changed anywhere: read as it was, or refused
        b = bytearray(first); b[n] ^= 0x55
        try:
            W.read(io.BytesIO(bytes(b)))
        except W.PackageError:
            pass
        except Exception as e:
            crashes += 1; print('     byte %d: %s %s' % (n, type(e).__name__, e))
    check(not crashes, 'a byte changed anywhere: never a crash')
    cut = 0
    for n in range(0, len(first), 50):
        try:
            W.read(io.BytesIO(first[:n])); cut += 1
        except W.PackageError:
            pass
    check(not cut, 'cut anywhere: refused')

def tool(tmp):
    if not (shutil.which('node') and importlib.util.find_spec('unicorn') and os.environ.get('WAVEOD_HOST_CC')):
        print('     (no Node, unicorn or WAVEOD_HOST_CC: tools/wvfx.py pack not tried)')
        return
    os.mkdir(os.path.join(tmp, 'b'))
    src, src2 = os.path.join(tmp, 'my_effect.c'), os.path.join(tmp, 'b', 'my_effect.c')
    info, out = os.path.join(tmp, 'my_effect.wvfx.json'), os.path.join(tmp, 'my_effect.wvfx')
    other, bad = os.path.join(tmp, 'other.wvfx'), os.path.join(tmp, 'bad.wvfx')
    def run(*a):
        r = subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'wvfx.py')] + list(a), capture_output=True,
                           text=True, encoding='utf-8', errors='replace')
        return r.returncode, r.stdout + r.stderr
    run('new', 'My Effect', '--menu', 'DRV', '-o', src)
    rc, said = run('pack', src, '-o', out)
    check(rc and '"uid"' in said and not os.path.exists(out), 'pack without the info file: says what goes in it')
    with open(info, 'w', encoding='utf-8') as f:
        json.dump(INFO, f)
    rc, said = run('pack', src, '-o', out, '--release', '2.0.0')
    check(rc == 0 and W.read(out).release == '2.0.0' and 'bit for bit' in said, 'pack: a block of `new`, --release')
    check(run('check', out)[0] == 0, 'check: the package')
    # the block changed a little, and its preview put beside the first one's module
    text, pk = open(src, encoding='utf-8').read(), W.read(out)
    for what, a, b, says in (
            ('a gain off by one part in ten million', 'x[0] = gain * l;', 'x[0] = gain * l * 1.0000001f;',
             'does not sound as the module'),
            ('another range', '-24.0f, 12.0f, 0.5f', '-24.0f, 13.0f, 0.5f', 'Level')):
        assert a in text
        with open(src2, 'w', encoding='utf-8') as f:
            f.write(text.replace(a, b))
        rc, said = run('pack', src2, '-o', other, '--info', info, '--release', '2.0.0')
        check(rc == 0, 'pack: the block with %s' % what)
        W.write(bad, dict(INFO, release='2.0.0'), pk.elf, [], W.read(other).preview)
        rc, said = run('check', bad)
        check(rc and says in said, 'check: a preview with %s is found: %s' % (what, said.strip().splitlines()[-1]))
    rc, said = run('pack', src, '-o', out, '--no-preview')
    check(rc == 0 and W.read(out).preview is None, 'pack --no-preview')
    everything(tmp, run)

def everything(tmp, run):
    """one command: the module with its screen, that screen for the Studio, the web editor built, the preview"""
    ui = os.path.join(ROOT, 'studio', 'ui')
    screen, info, out = (os.path.join(tmp, n) for n in ('screen.c', 'all.json', 'all.wvfx'))
    text = '#include "ui/editors/pattern_tremolo_editor.c"\n%sconst struct wvui_entry WVUI_ENTRY = { %s, "Steps", &%s };\n'
    block = os.path.join(ROOT, 'src', 'blocks', 'pattern_tremolo.c')
    def pack(source, **more):
        with open(screen, 'w', encoding='utf-8') as f:
            f.write(source)
        with open(info, 'w', encoding='utf-8') as f:
            json.dump(dict(INFO, pedal_editor='screen.c', **more), f)
        return run('pack', block, '-o', out, '--info', info)
    good = text % ('', '0x57080007', 'pattern_tremolo_editor')
    built = os.path.isfile(os.path.join(ui, 'node_modules', 'vite', 'bin', 'vite.js'))
    rc, said = pack(good, **(dict(editor=os.path.join(ui, 'editors', 'pattern-tremolo')) if built else {}))
    pk = W.read(out) if rc == 0 else None
    check(pk and [e['kind'] for e in pk.editors] == ['web'] * built + ['wvui'] and pk.preview and
          W.SCREEN in wvlib._elf_sections(pk.elf)[0], 'pack: everything in one command%s' % ('' if built else ' (no web editor: npm ci in studio/ui)'))
    check(run('check', out)[0] == 0, 'check: the preview played, the screen opened')
    was = open(out, 'rb').read()
    rc, said = pack(text % ('', '0x57080008', 'pattern_tremolo_editor'))
    check(rc and 'is for block' in said, "pack: another block's screen: %s" % said.strip().splitlines()[-1])
    trap = ('static void bad(void *s, const struct wvui *ui) { (void)s; (void)ui; %s }\n'
            'static const struct wvui_editor e = { WVUI_EDITOR, .state_size = 600, .create = create, .refresh = bad, .input = input };\n')
    for what, body, says in (('stops', '__builtin_trap();', 'stops: '), ('never comes back', 'for (;;) __asm__ volatile("");', 'did not come back'),
                             ('sets what is no number', 'ui->set(0, __builtin_nanf(""));', 'NaN')):
        rc, said = pack(text % (trap % body, '0x57080007', 'e'))
        check(rc and says in said and 'no package' in said, 'pack: a screen that %s: %s' % (what, said.strip().splitlines()[-2]))
    project = os.path.join(tmp, 'project')
    os.mkdir(project)
    with open(os.path.join(project, 'package.json'), 'w') as f:
        f.write('{ "scripts": { "build": "node -e \\"process.exit(3)\\"" } }')
    rc, said = pack(good, editor='project')
    check(rc and 'npm install' in said, 'pack: a project without its packages: %s' % said.strip().splitlines()[-1])
    os.mkdir(os.path.join(project, 'node_modules'))
    rc, said = pack(good, editor='project')
    check(rc and 'was not built' in said, 'pack: a project that does not build: %s' % said.strip().splitlines()[-1])
    with open(os.path.join(project, 'package.json'), 'w') as f:
        f.write('{ "scripts": { "build": "node make.cjs" } }')
    with open(os.path.join(project, 'make.cjs'), 'w') as f:
        f.write("const fs = require('fs'); fs.mkdirSync('dist'); fs.writeFileSync('dist/editor.js', 'export default { abi: 1 }');"
                "fs.writeFileSync('dist/editor.json', JSON.stringify({ 'waveod-editor': 1, kind: 'web', abi: 1, block: 0x57080007, params: 27, name: 'Mine' }));")
    check(open(out, 'rb').read() == was, 'what failed left the package as it was')
    rc, said = pack(good, editor='project')
    check(rc == 0 and W.read(out).editors[0]['name'] == {'en': 'Mine'}, 'pack: a project built with its own `npm run build`')

values()
previews()
screens()
with tempfile.TemporaryDirectory() as tmp:
    elf = test_pack.module_elf(tmp)
    if elf is None:
        print('     (no Arm toolchain: the packages were not tried)')
    else:
        packages(elf, tmp)
        tool(tmp)
print('%d failed' % failed)
sys.exit(bool(failed))
