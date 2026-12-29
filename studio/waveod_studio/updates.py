"""Is there a newer waveod? The latest release on GitHub (the project's public releases, no account needed), its
notes, and its firmware fetched and checked against the release's own SHA256SUMS.txt.

Only GitHub's public API and the release's files are asked for; the requests carry a generic User-Agent and
nothing about the user or the pedal. GitHub allows 60 unauthenticated requests an hour per address: the Studio
asks once when it opens (unless the user turned that off) and when asked to.
"""
import hashlib
import json
import os
import re
import ssl
import urllib.request

REPO = 'zxmarcos/waveod'
API = 'https://api.github.com/repos/%s/releases/latest' % REPO
RAW = 'https://raw.githubusercontent.com/%s/%s/%s'
PAGES = ('https://github.com/%s/' % REPO, 'https://zxmarcos.github.io/waveod/')   # the only places open_url opens
AGENT = 'waveod-Studio'
TIMEOUT = 10
VERSION = re.compile(r'^v?(\d+)\.(\d+)\.(\d+)$')
CHANGELOGS = {'pt-BR': 'CHANGELOG.pt-BR.md'}       # the languages whose notes the repository has; others: English


def _tls():
    """certifi's CA list when it is there (the packaged macOS Studio: a bundled Python may find no CA file of the
    system's), else the system's"""
    try:
        import certifi
        return ssl.create_default_context(cafile=certifi.where())
    except Exception:
        return ssl.create_default_context()


def _get(url, timeout=TIMEOUT, accept='application/vnd.github+json'):
    req = urllib.request.Request(url, headers={'User-Agent': AGENT, 'Accept': accept})
    with urllib.request.urlopen(req, timeout=timeout, context=_tls()) as r:
        return r.read()


def parse(v):
    """'v0.4.1' / '0.4.1' -> (0, 4, 1); None for anything else (a build between releases, v0.4.1+abc.dirty)"""
    m = VERSION.match(str(v or '').strip())
    return tuple(int(x) for x in m.groups()) if m else None


def section(changelog, tag):
    """the text of `## vX.Y.Z` in a changelog, without its heading; '' when it has none"""
    m = re.search(r'^## %s[ \t]*\n(.*?)(?=^## |\Z)' % re.escape(tag), changelog, re.M | re.S)
    return m.group(1).strip() if m else ''


def latest(lang='en'):
    """the latest published release: dict(version 'X.Y.Z', tag, name, notes, url, published, assets {name: url});
    notes in `lang` when the repository has them (CHANGELOGS), else the release's own (English)"""
    d = json.loads(_get(API).decode('utf-8'))
    tag = str(d.get('tag_name') or '')
    v = parse(tag)
    if v is None or d.get('draft') or d.get('prerelease'):
        raise ValueError(tag or '?')
    notes = str(d.get('body') or '').strip()
    if lang in CHANGELOGS:
        try:
            own = section(_get(RAW % (REPO, tag, CHANGELOGS[lang]), accept='text/plain').decode('utf-8'), tag)
            notes = own or notes
        except Exception:                           # noqa: BLE001 - the English notes then
            pass
    assets = {str(a.get('name')): str(a.get('browser_download_url')) for a in d.get('assets') or []
              if a.get('name') and a.get('browser_download_url')}
    return dict(version='%d.%d.%d' % v, tag=tag, name=str(d.get('name') or tag), notes=notes,
                url=str(d.get('html_url') or PAGES[0] + 'releases/tag/' + tag),
                published=str(d.get('published_at') or ''), assets=assets)


def firmware_name(version):
    return 'waveod-v%s.bin' % version


def studio_name(version, platform):
    ends = {'darwin': 'macos.zip', 'linux': 'linux-x86_64.AppImage'}
    return 'waveod-studio-v%s-%s' % (version, ends.get(platform, 'windows.zip'))


def sums(text):
    """SHA256SUMS.txt -> {file name: sha256 hex}"""
    out = {}
    for line in text.splitlines():
        parts = line.strip().split()
        if len(parts) == 2 and re.fullmatch(r'[0-9a-fA-F]{64}', parts[0]):
            out[parts[1].lstrip('*')] = parts[0].lower()
    return out


class Mismatch(Exception):
    """the file downloaded is not the one the release lists"""


def download_firmware(release, folder, progress=None, chunk=65536):
    """the release's firmware into `folder`, checked against its SHA256SUMS.txt; the file's path. progress(done,
    total) in bytes. Raises KeyError when the release lacks the files, Mismatch when the check fails."""
    name = firmware_name(release['version'])
    assets = release['assets']
    if name not in assets or 'SHA256SUMS.txt' not in assets:
        raise KeyError(name if name not in assets else 'SHA256SUMS.txt')
    want = sums(_get(assets['SHA256SUMS.txt'], accept='text/plain').decode('utf-8', 'replace')).get(name)
    if not want:
        raise KeyError('SHA256SUMS.txt: ' + name)
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, name)
    tmp = path + '.part'
    h = hashlib.sha256()
    req = urllib.request.Request(assets[name], headers={'User-Agent': AGENT, 'Accept': 'application/octet-stream'})
    with urllib.request.urlopen(req, timeout=TIMEOUT, context=_tls()) as r, open(tmp, 'wb') as f:
        total = int(r.headers.get('Content-Length') or 0)
        done = 0
        while True:
            block = r.read(chunk)
            if not block:
                break
            f.write(block)
            h.update(block)
            done += len(block)
            if progress:
                progress(done, total)
    if h.hexdigest() != want:
        os.remove(tmp)
        raise Mismatch(name)
    os.replace(tmp, path)
    return path


def openable(url):
    """whether open_url may open it: the project's GitHub pages and website only"""
    return isinstance(url, str) and url.startswith(PAGES)
