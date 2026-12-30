"""Effect packages (.wvfx) installed by the Studio (docs/wvfx_package.md, "Installing over another block"): what each
file would do to the pedal's module of the same id, what is written, and the editor kept in the data folder. The pedal is
a Python one and the data folder a temporary one."""
import base64, json, os, shutil, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from waveod_studio import editors, i18n, webapp, wvfxpkg as fx, wvlib  # noqa: E402
import test_pack  # noqa: E402

i18n.set_language('en')
failed = 0
def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond


class FakePedal:
    def __init__(self, *elfs):
        self.img, self.writes, self.reads, self.broken = b'', 0, 0, False
        if elfs:
            lib = wvlib.Library()
            for e in elfs:
                lib.add(e)
            self.img = lib.pack()
    def library_info(self):
        return dict(offset=0, capacity=1 << 20, total=len(self.img), crc=hash(self.img))
    def library(self, progress=None):
        self.reads += 1
        return wvlib.Library.parse(self.img)
    def write_library(self, img, progress=None):
        if self.broken:
            raise RuntimeError('unplugged')
        self.writes += 1
        self.img = bytes(img)
    def close(self):
        pass


JS = b'export default () => {};\n'
def web(data=JS, abi=1):
    return dict(kind='web', abi=abi, name={'en': 'Steps', 'pt-BR': 'Passos'}, data=data)


def main():
    tmp = tempfile.mkdtemp(prefix='fxinst_')
    elf = test_pack.module_elf(tmp)
    if elf is None:
        print('     (no toolchain: skipped)')
        return 0
    # the same block with another default: another module, the same id
    m = wvlib.describe(elf)
    at = next(i for i in range(len(elf) - 4) if elf[i:i + 4] == b'WVFX')
    other = bytearray(elf)
    k = elf.index(m.name.encode() + b'\0', at)
    other[k] ^= 0x20
    other = bytes(other)
    check(wvlib.describe(other).id == m.id and other != elf, 'two modules of one id')

    # ---- the table
    A1, A2 = fx.with_origin(elf, 'me.fx', '1.0.0'), fx.with_origin(elf, 'me.fx', '1.10.0')
    B1 = fx.with_origin(elf, 'you.fx', '1.0.0')
    for name, new, old, want in (
            ('nothing there', A1, None, 'new'), ('the same', A1, A1, 'same'),
            ('a later release', fx.with_origin(elf, 'me.fx', '1.10.0'), fx.with_origin(elf, 'me.fx', '1.9.0'), 'update'),
            ('an earlier release', A1, A2, 'back'),
            ('the same release, another module', fx.with_origin(other, 'me.fx', '1.0.0'), A1, 'rebuilt'),
            ('another uid', B1, A1, 'other'), ('no origin there', A1, other, 'unknown'),
            ('no origin there, the same module', A1, elf, 'same'), ('no origin here', other, A1, 'unnamed'),
            ('no origin here, the same module', elf, A1, 'same'), ('neither says it', elf, other, 'replace'),
            ('neither says it, the same', elf, elf, 'same'), ('a broken one there', A1, b'\x7fELFxx', 'unknown')):
        check(fx.fate(new, old) == want, '%s: %s (%s)' % (name, want, fx.fate(new, old)))
    check(set(fx.ASKS) < {'new', 'same', 'update', 'replace', 'rebuilt', 'back', 'other', 'unknown', 'unnamed'}, 'ASKS')
    check(not fx.is_uid('aux.send') and not fx.is_uid('com1.fuzz') and fx.is_uid('auxiliary.send'),
          'a uid that is no folder on Windows is refused')

    # ---- the backend
    data = os.path.join(tmp, 'data')
    webapp.LOG_DIR = data
    webapp.Api._watch = lambda self: None
    api = webapp.Api()
    chosen = []
    api._ask_path = lambda *a, **k: list(chosen)

    def pedal(*elfs, proto=32):
        p = FakePedal(*elfs)
        api._pedal, api._lib_cache, api._info = p, None, dict(protocol=proto)
        api.library()
        return p

    def pick(*paths):
        chosen[:] = paths
        return api.pick_modules()

    def package(name, uid, release, module=elf, eds=(), **info):
        path = os.path.join(tmp, name)
        fx.write(path, dict(uid=uid, release=release, **info), module, list(eds))
        return path

    def folder(uid='me.fx'):
        return os.path.join(data, 'editors', uid)
    one = package('one.wvfx', 'me.fx', '1.0.0', eds=[web()], author='Me', license='MIT', description='A test')
    p = pedal()
    r = pick(one)[0]
    json.dumps(r)
    check(r['error'] == '' and r['uid'] == 'me.fx' and r['release'] == '1.0.0' and r['fate'] == 'new' and r['state'] == m.state,
          'a package is read: uid, release, new; the memory of the module is still there')
    check(r['package'] == dict(author='Me', license='MIT', description={'en': 'A test'},
                               editor=dict(kinds={'web': 1}, runs=webapp.package_editors())),
          'what it says of itself')
    check(p.writes == 0 and not os.path.exists(data), 'picking writes nothing, on the pedal or here')
    runs, webapp.package_editors = webapp.package_editors, lambda: True
    os.remove(one)                                      # what was shown is what is installed, not the file as it is by then
    got = api.install_modules([one])
    check(p.writes == 1 and got['notes'] == [] and got['modules'][0]['uid'] == 'me.fx', 'installed, with its origin')
    e = api.editors()['list']
    check([(x['dir'], x['uid'], x['release'], x['blocks'], x['params'], x['problem']) for x in e] ==
          [('me.fx', 'me.fx', '1.0.0', [m.id], len(m.params), '')], 'its editor is in the data folder')
    check(api.editor_file('me.fx') == dict(kind='web', text=JS.decode()), 'and reads')

    # the same package on a pedal that has it, from a computer that does not
    shutil.rmtree(data)
    one = package('one.wvfx', 'me.fx', '1.0.0', eds=[web()])
    check(pick(one)[0]['fate'] == 'same', 'the same again: already installed')
    api.install_modules([one])
    check(p.writes == 1 and os.path.isfile(os.path.join(folder(), 'editor.js')), 'nothing written on the pedal, the editor kept here')
    loose = os.path.join(tmp, 'loose.elf')
    with open(loose, 'wb') as f:
        f.write(elf)
    r = pick(loose)[0]
    api.install_modules([loose])
    check(r['fate'] == 'same' and r['package'] is None and p.writes == 1 and fx.origin(api._lib_cache[1].find(m.id).elf),
          'the same module as an .elf does not take the note away')

    # another release: its editor takes the place; one without an editor takes it away
    two = package('two.wvfx', 'me.fx', '1.1.0', eds=[web(JS + b'// 2\n')])
    check(pick(two)[0]['fate'] == 'update', 'a later release: update')
    api.install_modules([two])
    e = api.editors()['list'][0]
    check(p.writes == 2 and e['release'] == '1.1.0' and '// 2' in api.editor_file('me.fx')['text'], 'the editor of that release')
    check(sorted(os.listdir(folder())) == ['editor.js', 'editor.json'], 'nothing else in its folder')
    three = package('three.wvfx', 'me.fx', '1.2.0')
    api.install_modules([three])
    check(not os.path.exists(folder()), 'a release without an editor: the old one is gone')

    # a folder somebody made or changed stays
    api.install_modules([two])
    with open(os.path.join(folder(), 'editor.js'), 'ab') as f:
        f.write(b'// mine\n')
    r = api.install_modules([one])
    check(len(r['notes']) == 1 and folder() in r['notes'][0] and '// mine' in api.editor_file('me.fx')['text'],
          'an editor changed by hand stays, and is told: %s' % r['notes'])
    api.remove_modules([m.id])
    check(os.path.isfile(os.path.join(folder(), 'editor.js')), 'also when the module is removed')
    shutil.rmtree(folder())
    os.makedirs(folder())
    with open(os.path.join(folder(), 'notes.txt'), 'w') as f:
        f.write('x')
    check(len(api.install_modules([one])['notes']) == 1 and os.listdir(folder()) == ['notes.txt'], 'a folder with something else stays')
    shutil.rmtree(folder())

    # the module goes, or another uid takes its id: the package's editor goes too
    api.install_modules([one])
    api.remove_modules([m.id])
    check(not os.path.exists(folder()), 'removed: its editor too')
    api.install_modules([one])
    yours = package('yours.wvfx', 'you.fx', '1.0.0', eds=[web()])
    check(pick(yours)[0]['fate'] == 'other', 'another uid: asked')
    api.install_modules([yours])
    check(not os.path.exists(folder()) and os.path.isdir(folder('you.fx')), 'another uid: the editor of the one replaced is gone')

    api.install_modules([one])
    with open(loose, 'wb') as f:
        f.write(other)
    check(pick(loose)[0]['fate'] == 'unnamed', 'an .elf without origin over a package: asked')
    api.install_modules([loose])
    check(not os.path.exists(folder()), '... and the package\'s editor is gone')

    # the disk refuses the editor: the module is installed, and it is said
    real, editors.install = editors.install, lambda *a: (_ for _ in ()).throw(OSError('disk full'))
    p = pedal()
    r = api.install_modules([one])
    editors.install = real
    check(p.writes == 1 and 'disk full' in r['notes'][0], 'an editor that cannot be written: %s' % r['notes'])

    # a write that fails leaves nothing behind: neither the editor nor the module in what the Studio thinks is there
    shutil.rmtree(data, ignore_errors=True)
    p = pedal()
    p.broken = True
    try:
        api.install_modules([one]); check(False, 'the failure is told')
    except RuntimeError:
        check(not os.path.exists(folder()) and not api._lib_now(p).find(m.id), 'a write that fails: no editor, no module')

    # macOS: the module alone
    webapp.package_editors = lambda: False
    p = pedal()
    r = pick(one)[0]
    api.install_modules([one])
    check(r['package']['editor']['runs'] is False and p.writes == 1 and not os.path.exists(folder()), 'macOS: no editor is kept')
    webapp.package_editors = lambda: True

    # the pedal's screen, beside the web editor and alone
    shutil.rmtree(data, ignore_errors=True)
    p, pedals = pedal(), folder() + '.pedal'
    screen = dict(kind='wvui', abi=1, name={'en': 'Curve'}, data=test_pack.screen_wasm())
    both, drawn = package('both.wvfx', 'me.fx', '2.0.0', eds=[web(), screen]), package('drawn.wvfx', 'me.fx', '2.1.0', eds=[screen])
    check(pick(both)[0]['package']['editor'] == dict(kinds={'web': 1, 'wvui': 1}, runs=True), 'a package with both')
    r = api.install_modules([both])
    e = {x['dir']: x for x in api.editors()['list']}
    check(r['notes'] == [] and sorted(e) == ['me.fx', 'me.fx.pedal'] and all(x['uid'] == 'me.fx' and not x['problem'] for x in e.values())
          and e['me.fx.pedal']['kind'] == 'wvui' and e['me.fx.pedal']['name'] == {'en': 'Curve'}, 'both are kept, each in its folder')
    check(base64.b64decode(api.editor_file('me.fx.pedal')['data']) == screen['data'], "the pedal's reads")
    api.install_modules([drawn])
    check(not os.path.exists(folder()) and os.path.isdir(pedals), "a release with the pedal's screen alone: that one kept, the other gone")
    api.install_modules([package('later.wvfx', 'me.fx', '2.2.0', eds=[web()])])
    check(os.path.isdir(folder()) and not os.path.exists(pedals), '... and the other way round')
    api.install_modules([both])
    with open(os.path.join(pedals, 'editor.wasm'), 'ab') as f:
        f.write(b'mine')
    r = api.install_modules([drawn])
    check(len(r['notes']) == 1 and pedals in r['notes'][0] and not os.path.exists(folder()), 'one changed by hand stays, and is told: %s' % r['notes'])
    shutil.rmtree(pedals)
    api.install_modules([both])
    api.remove_modules([m.id])
    check(not os.path.exists(folder()) and not os.path.exists(pedals), 'removed: both go')
    long = 'a' * 40 + '.' + 'b' * 23
    api.install_modules([package('long.wvfx', long, '1.0.0', eds=[web(), screen])])
    check(sorted(x['dir'] for x in api.editors()['list']) == [long, long + '.pedal'] and
          api.editor_file(long + '.pedal')['kind'] == 'wvui', 'the longest uid: both listed and read')
    later = package('abi2.wvfx', 'me.fx', '3.0.0', eds=[dict(screen, abi=2, data=b'later')])
    check(pick(later)[0]['error'] == '' and pick(later)[0]['package']['editor']['kinds'] == {'wvui': 2}, 'one for a later table: the module installs')

    # the module's screen on the pedal, which the page tells an older firmware's user about
    own = package('own.wvfx', 'me.fx', '4.0.0', fx.with_section(elf, fx.SCREEN, bytes(64), 4))
    check(pick(own)[0]['screen'] is True and pick(both)[0]['screen'] is False, 'a module that carries its screen is told apart')
    pedal(proto=32)
    api.install_modules([own])
    check(api.library()['modules'][0]['screen'] is True, '... and it installs on a firmware from before that')

    # files that are not to be installed
    bad = os.path.join(tmp, 'bad.wvfx')
    with open(two, 'rb') as f, open(bad, 'wb') as g:
        g.write(f.read()[:-40])
    text = os.path.join(tmp, 'text.wvfx')
    with open(text, 'w') as f:
        f.write('hello')
    named = os.path.join(tmp, 'package.elf')            # a package under another name is still a package
    shutil.copy(two, named)
    r = pick(bad, text, named, loose)
    check([bool(x['error']) for x in r] == [True, True, False, True] and r[2]['uid'] == 'me.fx' and 'package.elf' in r[3]['error'],
          'a damaged one, one that is not a zip, two of one block: %s' % [x['error'] for x in r])

    wide = os.path.join(tmp, 'wide.elf')
    import subprocess
    subprocess.run([sys.executable, os.path.join(test_pack.WAVEOD, 'tools', 'wvfx.py'), 'build',
                    os.path.join(test_pack.WAVEOD, 'tests', 'wide_block.c'), '-o', wide], capture_output=True, check=True)
    for proto, ok in ((30, False), (31, True)):
        pedal(proto=proto)
        r = pick(wide)[0]
        check((r['error'] == '') == ok, 'ABI 2, protocol %d: %s' % (proto, r['error'] or 'can be installed'))
    api._lib_cache = None
    check(pick(loose)[0]['fate'] == '', 'the library not read yet: no word about it')
    webapp.package_editors = runs
    shutil.rmtree(tmp, ignore_errors=True)
    print('%d failed' % failed)
    return 0 if not failed else 1


if __name__ == '__main__':
    sys.exit(main())