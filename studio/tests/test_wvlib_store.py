"""O cliente do wvlib (wvstore) contra um servidor HTTP local: lista, download e erros, e o `webapp.Api` que
pré-visualiza e instala um efeito no pedal (um pedal de Python). Sem internet."""
import json, os, struct, subprocess, sys, tempfile, threading, time, zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from waveod_studio import i18n, pack, protocol as P, webapp, wvlib, wvstore  # noqa: E402
from waveod_studio.i18n import tr  # noqa: E402
import test_pack  # noqa: E402

i18n.set_language('pt-BR')
failed = 0
def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond

ELF = b'\x7fELF-fake'
ITEM = dict(slug='pack-test', name='Pack Test', menu='DRV', description='d', fileName='pack_test.elf',
            fileSize=len(ELF), abi=1, downloads=2, rating=dict(avg=4.5, count=1),
            author=dict(handle='dhymmy', name='Dhy'), createdAt='2026-12-06T00:00:00.000Z',
            download='/api/fx/pack-test/download')
ENVELOPE = dict(v=1, total=1, menus=dict(DRV=1), items=[ITEM])

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.server.fail:
            self.send_response(503); self.end_headers(); return
        if self.server.slow:
            time.sleep(0.6)
        if self.path.startswith('/api/effects'):
            body = self.server.body
        elif self.path == '/api/fx/pack-test/download':
            body = self.server.elf
        elif self.path == '/api/fx/huge/download':
            body = b'\0' * (wvstore.MAX_ELF + 1)
        else:
            self.send_response(404); self.end_headers(); return
        self.send_response(200)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass                    # the client gave up first (the timeout case): not an error of the server
    def log_message(self, *a):
        pass

class FakePedal:
    def __init__(self, capacity=0x10000):
        self.lib, self.writes, self.capacity = wvlib.Library(), [], capacity
    def library_info(self):
        return dict(offset=0, capacity=self.capacity, total=0, crc=0)
    def library(self, progress=None):
        return wvlib.Library(list(self.lib.modules))
    def write_library(self, img, progress=None):
        if len(img) > self.capacity:
            raise P.PedalError(tr('py.lib_too_big', size=len(img) // 1024, capacity=self.capacity // 1024))
        self.writes.append(bytes(img))
        self.lib = wvlib.Library.parse(img)
    def close(self):
        pass

def install_cases(srv, tmp):
    elf = test_pack.module_elf(tmp)
    if elf is None:
        print('     (sem toolchain: instalação pulada)')
        return
    srv.elf = elf
    webapp.Api._watch = lambda self: None
    api = webapp.Api()
    fake = FakePedal(); api._pedal = fake

    p = api.wvlib_preview('pack-test', 'pack_test.elf')
    check(p['error'] == '' and p['slug'] == 'pack-test' and p['file'] == 'pack_test.elf', 'prévia lê o descritor')
    check(p['menu'] == 3 and p['id'], 'prévia traz menu e id: %s' % p.get('hex'))

    r = api.wvlib_install('pack-test')
    check(r['module']['id'] == p['id'] and r['library']['modules'][0]['id'] == p['id'], 'instala e devolve a biblioteca')
    check(len(fake.writes) == 1 and wvlib.Library.parse(fake.writes[0]).find(p['id']) is not None, 'gravou o módulo')

    srv.elf = b'not an elf'
    api._wvlib.clear()
    bad = api.wvlib_preview('pack-test', 'x.elf')
    check(bool(bad['error']), 'ELF inválido volta com erro, sem gravar')

    # a download cut short: the ELF header is there, the sections are not; struct.error must not escape
    srv.elf = b'\x7fELF' + b'\0' * 48
    api._wvlib.clear()
    cut = api.wvlib_preview('pack-test', 'cut.elf')
    check(bool(cut['error']) and len(fake.writes) == 1, 'ELF truncado volta com erro, sem gravar')
    srv.elf = elf
    api._wvlib.clear()

    small = FakePedal(capacity=2048); api._pedal = small; api._wvlib.clear(); api._lib_cache = None
    try:
        api.wvlib_install('pack-test'); check(False, 'flash cheia recusa')
    except RuntimeError as e:
        check('KB' in str(e), 'flash cheia diz o motivo: %s' % e)

def other_abi(img, id_, abi, header=True):
    """the library image `img` with module `id_` made for another version of the interface: the ABI word of its
    descriptor (and of its module header) changed, a parameter flag this Studio does not know set, the CRC redone"""
    img = bytearray(img)
    m = wvlib.Library.parse(img).find(id_)
    at = bytes(img).index(struct.pack('<IiB', id_, -1, len(m.params))) - 8      # the entry: total, header size, id
    size, hdr = struct.unpack_from('<II', img, at)
    n = 0
    while True:                                                 # "WVFX", abi: the header's, then the descriptor's
        k = bytes(img).find(struct.pack('<II', wvlib.WVFX_MAGIC, wvlib.WVFX_ABI), at + hdr + n, at + size)
        if k < 0:
            break
        n = k - at - hdr + 8
        is_header = struct.unpack_from('<I', img, k + 32)[0] == 0xFFAA55AA      # module_magic, 0x24 into the header
        if header or not is_header:
            struct.pack_into('<I', img, k + 4, abi)
    img[at + 24 + 21] |= 0x04                                   # the first parameter's f1
    struct.pack_into('<I', img, 0x10, zlib.crc32(bytes(img[0x18:])))
    return bytes(img), bytes(img[at:at + size])


def other_abi_cases(tmp):
    """a module of another ABI on the pedal: listed and kept byte for byte, the others installed and removed around it"""
    elf = test_pack.module_elf(tmp)
    if elf is None:
        print('     (sem toolchain: outra ABI pulada)')
        return
    old, new = wvlib.describe(elf).id, 0x57030200
    lib = wvlib.Library()
    lib.add(elf, old, 'Old'); lib.add(elf, new, 'Newer')
    whole = lib.pack()
    check(wvlib.Library.parse(whole).pack() == whole, 'biblioteca comum: lida e regravada igual')

    for header in (True, False):
        img, entry = other_abi(whole, new, 3, header)
        got = wvlib.Library.parse(img)
        a, b = got.find(old), got.find(new)
        check(len(got) == 2 and not a.problem and a.raw is None and a.state > 0, 'o módulo comum continua lido')
        check(b.abi == 3 and b.problem == tr('py.lib_abi', abi=3) and b.name == 'Newer' and len(b.params) == len(a.params)
              and b.state == b.buffer == 0, 'ABI 3 (%s) aparece com nome, parâmetros e motivo' % (
                  'cabeçalho' if header else 'só o descritor'))
        check(got.pack() == img, 'regravada igual, com o que o Studio não conhece')
        try:
            wvlib.Library().add(b.elf); check(False, 'instalar ABI 3 recusa')
        except wvlib.AbiError as e:
            check(e.abi == 3, 'instalar ABI 3 recusa')

    api = webapp.Api()
    fake = FakePedal(); api._pedal = fake
    fake.lib = wvlib.Library.parse(img)
    r = api.library()
    view = {m['id']: m for m in r['modules']}
    check(view[new]['abi'] == 3 and view[new]['problem'] and not view[old]['problem'], 'a tela recebe o motivo')
    json.dumps(r)
    fake.library = lambda progress=None: wvlib.Library.parse(fake.writes[-1] if fake.writes else img)
    api._lib_cache = None
    r = api.remove_modules([old])
    left = wvlib.Library.parse(fake.writes[-1])
    check([m.id for m in left] == [new] and left.find(new).raw == entry, 'remover o outro deixa o ABI 3 intacto')
    path = os.path.join(tmp, 'third.elf')
    with open(path, 'wb') as f:
        f.write(elf)
    api._lib_cache = None
    api.install_modules([path])
    left = wvlib.Library.parse(fake.writes[-1])
    check(len(left) == 2 and left.find(new).raw == entry, 'instalar outro deixa o ABI 3 intacto')
    api._lib_cache = None
    r = api.remove_modules([new])
    check(new not in [m['id'] for m in r['modules']] and wvlib.Library.parse(fake.writes[-1]).find(new) is None,
          'o ABI 3 pode ser removido')

    # a preset that uses both, exported: the ABI 3 one is named, not packed (a pack with it would not open here)
    src = test_pack.FakePedal(builtin={3: [0x57030001]})
    src.lib = wvlib.Library.parse(img)
    src.factory.add(2)
    for n in (3, 5):
        src.ir[n] = ('IR %d' % n, test_pack.ir_bytes(n))
    src.clone[11] = ('Lead', test_pack.nam_capture(1))
    for id_, kind in ((old, 'module'), (new, 'missing')):
        src.store[0] = test_pack.preset_bytes(id_, 0x57030001, 0x57080999)
        path = os.path.join(tmp, '%x.wvpack' % id_)
        man = pack.export(src, 0, path)
        m = next(m for m in man['modules'] if m['id'] == id_)
        check(m['kind'] == kind and bool(m['name']) and bool(m.get('file')) == (kind == 'module') and pack.read(path),
              'pacote: %s sai como %s e o pacote abre' % (m['name'], kind))

    # broken in another way: no ABI to name, the reason still there
    broken = bytearray(whole)
    k = whole.index(struct.pack('<IiB', new, -1, len(a.params))) - 8
    hdr, = struct.unpack_from('<I', whole, k + 4)
    broken[k + hdr] = 0
    struct.pack_into('<I', broken, 0x10, zlib.crc32(bytes(broken[0x18:])))
    got = wvlib.Library.parse(broken)
    check(got.find(new).abi is None and got.find(new).problem == tr('py.lib_not_elf') and got.pack() == bytes(broken),
          'módulo quebrado não derruba a biblioteca')


def wide_cases(tmp):
    """blocks of more than 15 parameters (ABI 2): built as such, refused where the pedal's firmware is from before"""
    src = os.path.join(test_pack.WAVEOD, 'tests', 'wide_block.c')
    out = os.path.join(tmp, 'wide.elf')
    r = subprocess.run([sys.executable, os.path.join(test_pack.WAVEOD, 'tools', 'wvfx.py'), 'build', src, '-o', out],
                       capture_output=True, text=True)
    if r.returncode:
        print('     (sem toolchain: 32 parâmetros pulados)')
        return
    with open(out, 'rb') as f:
        elf = f.read()
    m, small = wvlib.describe(elf), wvlib.describe(test_pack.module_elf(tmp))
    check(m.abi == 2 and len(m.params) == 32 and max(q['knob'] for q in m.params) == 31, '32 parâmetros: módulo de ABI 2')
    check(small.abi == 1, 'até 15 parâmetros: continua ABI 1')
    lib = wvlib.Library()
    lib.add(test_pack.module_elf(tmp)); lib.add(elf)
    got = wvlib.Library.parse(lib.pack())
    check(got.find(m.id).abi == 2 and not got.find(m.id).problem and got.pack() == lib.pack(), 'na biblioteca, sem ressalvas')

    # an ABI 1 header on it: more parameters than that ABI has
    k, img = 0, bytearray(elf)
    while (k := bytes(img).find(struct.pack('<II', wvlib.WVFX_MAGIC, 2), k)) >= 0:
        struct.pack_into('<I', img, k + 4, 1)
    try:
        wvlib.describe(bytes(img)); check(False, '32 parâmetros em ABI 1 recusa')
    except wvlib.LibraryError as e:
        check('15' in str(e), '32 parâmetros em ABI 1 recusa: %s' % e)

    api = webapp.Api()
    for proto, ok in ((30, False), (31, True)):
        fake = FakePedal(); api._pedal = fake; api._lib_cache = None
        api._info = dict(api._info or {}, protocol=proto)
        try:
            api.install_modules([out]); done = True
        except (RuntimeError, wvlib.LibraryError) as e:
            done, why = False, str(e)
        check(done == ok and len(fake.writes) == ok, 'protocolo %d: %s' % (proto, 'instala' if ok else 'recusa sem gravar: ' + why))
        fake = FakePedal(); api._pedal = fake; api._lib_cache = None
        small_path = os.path.join(tmp, 'small.elf')
        with open(small_path, 'wb') as f:
            f.write(test_pack.module_elf(tmp))
        api.install_modules([small_path])
        check(len(fake.writes) == 1, 'protocolo %d: o de ABI 1 instala' % proto)

    # in a pack
    src = test_pack.FakePedal(builtin={3: [0x57030001]})
    src.lib = wvlib.Library.parse(lib.pack())
    src.factory.add(2)
    for n in (3, 5):
        src.ir[n] = ('IR %d' % n, test_pack.ir_bytes(n))
    src.clone[11] = ('Lead', test_pack.nam_capture(1))
    pr = pack.WP.Preset.decode(test_pack.preset_bytes(m.id, 0x57030001, 0x57080999))
    pr.chunks = [(t, b[:2] + bytes([m.menu]) + b[3:] if t == pack.WP.SLOT and b[0] == 4 else b) for t, b in pr.chunks]
    src.store[0] = pr.encode()
    path = os.path.join(tmp, 'wide.wvpack')
    man = pack.export(src, 0, path)
    check(next(x['kind'] for x in man['modules'] if x['id'] == m.id) == 'module', 'pacote: leva o módulo de 32 parâmetros')
    pk = pack.read(path)
    for proto, ok in ((30, False), (31, True)):
        dst = test_pack.FakePedal(builtin={3: [0x57030001]})
        dst.info = lambda proto=proto: dict(protocol=proto, version='test')
        dst.factory.add(2)
        try:
            pack.apply(dst, pk, 9, {'module:%08x' % m.id: 'install'}); done = True
        except pack.PackError as e:
            done = False
        check(done == ok and bool(dst.writes) == ok, 'pacote, protocolo %d: %s' % (proto, 'instala' if ok else 'recusa sem gravar'))


def main():
    srv =ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    srv.body, srv.elf, srv.fail, srv.slow = json.dumps(ENVELOPE).encode(), ELF, False, False
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    os.environ['WAVEOD_WVLIB_URL'] = 'http://127.0.0.1:%d' % srv.server_address[1]
    try:
        r = wvstore.list_effects()
        check(r['items'][0]['slug'] == 'pack-test' and r['menus'] == {'DRV': 1}, 'lista normalizada')
        check(r['items'][0]['rating'] == {'avg': 4.5, 'count': 1}, 'nota lida')
        check(wvstore.download('pack-test') == ELF, 'download do .elf')

        srv.fail = True
        try:
            wvstore.list_effects(); check(False, '503 levanta StoreError')
        except wvstore.StoreError as e:
            check(str(e) == tr('py.wvlib_http', status=503), '503 diz o status')
        srv.fail = False

        srv.body = b'not json'
        try:
            wvstore.list_effects(); check(False, 'JSON inválido levanta StoreError')
        except wvstore.StoreError as e:
            check(str(e) == tr('py.wvlib_answer'), 'resposta inválida diz o que houve')
        srv.body = json.dumps(ENVELOPE).encode()

        old, wvstore.TIMEOUT, srv.slow = wvstore.TIMEOUT, 0.2, True
        try:
            try:
                wvstore.list_effects(); check(False, 'timeout levanta StoreError')
            except wvstore.StoreError as e:
                check(str(e) == tr('py.wvlib_offline'), 'timeout diz fora do ar')
        finally:
            wvstore.TIMEOUT, srv.slow = old, False

        try:
            wvstore.download('huge'); check(False, 'grande demais recusa')
        except wvstore.StoreError as e:
            check(str(e) == tr('py.wvlib_too_big', max=wvstore.MAX_ELF // 1024), 'teto de 512 KB')
        try:
            wvstore.download('Bad Slug'); check(False, 'slug inválido recusa')
        except wvstore.StoreError as e:
            check(str(e) == tr('py.wvlib_bad_slug'), 'slug inválido diz o motivo')

        tmp = tempfile.mkdtemp(prefix='wvlib_')
        install_cases(srv, tmp)
        other_abi_cases(tmp)
        wide_cases(tmp)
    finally:
        srv.shutdown()
        os.environ.pop('WAVEOD_WVLIB_URL', None)
    return 0 if not failed else 1

if __name__ == '__main__':
    sys.exit(main())
