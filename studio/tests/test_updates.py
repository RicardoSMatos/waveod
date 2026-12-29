"""The update check (waveod_studio/updates.py) without the network: versions, the changelog's section, SHA256SUMS.txt,
the links it may open, and a download checked against its checksum (urlopen replaced by local data).

    python tests/test_updates.py
"""
import hashlib
import io
import json
import os
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from waveod_studio import updates as UP  # noqa: E402

failed = 0


def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond


# ---------------------------------------------------------------- versions
check(UP.parse('v0.4.1') == (0, 4, 1) and UP.parse('0.4.10') == (0, 4, 10), 'parse: vX.Y.Z and X.Y.Z')
check(UP.parse('v0.4.1+5f4fb22.dirty') is None and UP.parse('v0.4.1+5f4fb22') is None, 'parse: builds between releases')
check(UP.parse('') is None and UP.parse(None) is None and UP.parse('V122') is None, 'parse: anything else')
check(UP.parse('0.4.10') > UP.parse('0.4.9'), 'versions compare as numbers')

# ---------------------------------------------------------------- the changelog's section
LOG = '# Changelog\n\n## v0.4.2\n\nNew.\n\n- a\n  b\n\n## v0.4.1\n\nOld.\n'
check(UP.section(LOG, 'v0.4.2') == 'New.\n\n- a\n  b', 'section: up to the next heading')
check(UP.section(LOG, 'v0.4.1') == 'Old.', 'section: the last one')
check(UP.section(LOG, 'v0.4.3') == '', 'section: none')
check(UP.section('## v0.4.10\n\nx\n## v0.4.1\n\ny\n', 'v0.4.1') == 'y', 'section: v0.4.1 is not v0.4.10')

# ---------------------------------------------------------------- names, sums, links
check(UP.firmware_name('0.4.1') == 'waveod-v0.4.1.bin', 'firmware file name')
check(UP.studio_name('0.4.1', 'win32') == 'waveod-studio-v0.4.1-windows.zip' and
      UP.studio_name('0.4.1', 'darwin') == 'waveod-studio-v0.4.1-macos.zip' and
      UP.studio_name('0.4.1', 'linux') == 'waveod-studio-v0.4.1-linux-x86_64.AppImage', 'Studio file per platform')
H = 'ab' * 32
check(UP.sums('%s  waveod-v0.4.1.bin\n%s *other.zip\nnoise\n' % (H, H.upper())) ==
      {'waveod-v0.4.1.bin': H, 'other.zip': H}, 'SHA256SUMS.txt read')
check(UP.openable('https://github.com/zxmarcos/waveod/releases/tag/v0.4.1'), 'opens the release page')
check(UP.openable('https://github.com/zxmarcos/waveod/releases/download/v0.4.1/x.zip'), 'opens a release file')
check(UP.openable('https://zxmarcos.github.io/waveod/'), 'opens the website')
check(not UP.openable('https://github.com/someone/else') and not UP.openable('https://github.com.evil.example/zxmarcos/waveod/')
      and not UP.openable('file:///C:/x') and not UP.openable(None), 'refuses any other link')


# ---------------------------------------------------------------- latest() and the download, the network faked
class Reply(io.BytesIO):
    def __init__(self, data):
        super().__init__(data)
        self.headers = {'Content-Length': str(len(data))}

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.close()


def serve(files):
    def urlopen(req, timeout=None, context=None):
        url = req.full_url
        if url not in files:
            raise OSError('404 ' + url)
        return Reply(files[url])
    UP.urllib.request.urlopen = urlopen


BIN = bytes(range(256)) * 300
D = 'https://github.com/zxmarcos/waveod/releases/download/v0.4.2/'
RELEASE = dict(tag_name='v0.4.2', name='waveod v0.4.2', body='English notes', draft=False, prerelease=False,
               html_url='https://github.com/zxmarcos/waveod/releases/tag/v0.4.2', published_at='2026-12-07T00:00:00Z',
               assets=[dict(name='waveod-v0.4.2.bin', browser_download_url=D + 'waveod-v0.4.2.bin'),
                       dict(name='SHA256SUMS.txt', browser_download_url=D + 'SHA256SUMS.txt')])
PT = UP.RAW % (UP.REPO, 'v0.4.2', 'CHANGELOG.pt-BR.md')
files = {UP.API: json.dumps(RELEASE).encode(), PT: LOG.encode(),
         D + 'waveod-v0.4.2.bin': BIN,
         D + 'SHA256SUMS.txt': ('%s  waveod-v0.4.2.bin\n' % hashlib.sha256(BIN).hexdigest()).encode()}
serve(files)
r = UP.latest('pt-BR')
check(r['version'] == '0.4.2' and r['tag'] == 'v0.4.2' and r['notes'] == 'New.\n\n- a\n  b', 'latest: pt-BR notes from the changelog')
check(UP.latest('de')['notes'] == 'English notes', 'latest: the release\'s own notes elsewhere')
check(set(r['assets']) == {'waveod-v0.4.2.bin', 'SHA256SUMS.txt'}, 'latest: assets')
files[UP.API] = json.dumps(dict(RELEASE, tag_name='v0.4.2-rc1')).encode()
try:
    UP.latest('en')
    check(False, 'latest: a tag that is no version refused')
except ValueError:
    check(True, 'latest: a tag that is no version refused')
files[UP.API] = json.dumps(RELEASE).encode()

with tempfile.TemporaryDirectory() as tmp:
    seen = []
    path = UP.download_firmware(r, tmp, lambda d, t: seen.append((d, t)))
    check(open(path, 'rb').read() == BIN and seen[-1] == (len(BIN), len(BIN)), 'download: the file, progress to the end')
    files[D + 'waveod-v0.4.2.bin'] = BIN[:-1] + b'\0'
    os.remove(path)
    try:
        UP.download_firmware(r, tmp)
        check(False, 'download: a wrong checksum refused')
    except UP.Mismatch:
        check(not os.listdir(tmp), 'download: a wrong checksum refused, nothing left')
    try:
        UP.download_firmware(dict(r, assets={'waveod-v0.4.2.bin': D + 'waveod-v0.4.2.bin'}), tmp)
        check(False, 'download: no SHA256SUMS.txt refused')
    except KeyError:
        check(True, 'download: no SHA256SUMS.txt refused')

# ---------------------------------------------------------------- the browser, from the packed Linux app
from waveod_studio import webapp as W               # noqa: E402

APP = '/opt/waveod-studio/_internal'
env = dict(PATH='/usr/bin', HOME='/home/u', LD_LIBRARY_PATH=APP, QT_PLUGIN_PATH=APP + '/PySide6/Qt/plugins')
check(W.outside_env(env, APP) == dict(PATH='/usr/bin', HOME='/home/u'), 'browser: none of the app\'s libraries')
check(W.outside_env(dict(env, LD_LIBRARY_PATH=APP + ':/own', LD_LIBRARY_PATH_ORIG='/own'), APP) ==
      dict(PATH='/usr/bin', HOME='/home/u', LD_LIBRARY_PATH='/own'), 'browser: the user\'s own library path is back')

print('%d failed' % failed)
sys.exit(1 if failed else 0)
