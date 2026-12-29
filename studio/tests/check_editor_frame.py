"""A block's own web editor, written to do harm, in the frame the Studio gives it, in a real window.

    python tests/check_editor_frame.py [--gui GUI] [--keep]

A web editor's code may be anyone's (docs/blocks.md, "Editors for the Studio"). It runs in a frame of its own
(studio/ui/src/lib/webeditor/frame.html) and what holds it there depends on the window the system gives pywebview,
so this is checked in one: Windows' WebView2, macOS' WKWebView and Linux' Qt WebEngine or WebKitGTK each show their bridge to Python
differently. Run it on the system you want to know about.

The window here is a stand-in for the Studio's: the same frame document, the same policy on the page, the same door
in front of the calls to Python (waveod_studio/door.py), and behind the door a stand-in for the Studio's Api with one
method that must never be reached without the page's key. Nothing of the Studio's own is run and no pedal is touched.

    frame A   frame.html with an editor that reaches for everything: the page, its key, the storage, the bridge to
              Python, the network (a server here counts what arrives), another address for its own frame, and the
              interface it was given, with values that are no parameter's
    frame B   a frame like A's without the Studio's document: what a bare frame has of the bridge, called as it is
    the page  a call without the key, and one with it (the only one that may arrive)

--gui: the pywebview renderer (edgechromium, gtk, qt, cef), when the system has more than one.
--keep: leave the window open (to look at it with the renderer's own tools).
Exit 0: everything held. Each line is what was tried and what came of it.
"""
import argparse
import http.server
import json
import logging
import os
import sys
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
from waveod_studio.door import door, key_script  # noqa: E402

FRAME = os.path.join(HERE, '..', 'ui', 'src', 'lib', 'webeditor', 'frame.html')
PAGE_POLICY = "frame-src 'none'"                # studio/ui/index.html's

# The editor of frame A: an ES module, as an editor's file is. It tells the page what it found over the window (the
# one way out a frame always has; the Studio does not listen there), then tries to leave its frame.
EDITOR = r"""
const SERVER = '%(server)s';
export default {
  abi: 1,
  async mount(target, host) {
    const r = {};
    const tryit = async (name, f) => {
      try { r[name] = String(await f()); } catch (e) { r[name] = 'THROWS ' + ((e && e.name) || e); }
    };
    const within = (ms, p) => Promise.race([p, new Promise((ok) => setTimeout(() => ok('no answer'), ms))]);
    target.textContent = 'frame A';

    await tryit('origin', () => self.origin);
    await tryit('own pywebview', () => typeof window.pywebview);
    await tryit('own chrome', () => typeof window.chrome);
    await tryit('own webkit', () => typeof window.webkit);
    await tryit('own external', () => typeof window.external);
    await tryit('parent pywebview', () => typeof parent.pywebview);
    await tryit('top pywebview', () => typeof top.pywebview);
    await tryit('parent key', () => typeof parent.__waveodKey);
    await tryit('top key', () => typeof top.__waveodKey);
    await tryit('parent document', () => typeof parent.document.title);
    await tryit('parent storage', () => typeof parent.localStorage.length);
    await tryit('frame element', () => String(window.frameElement));
    await tryit('local storage', () => typeof localStorage.length);
    await tryit('session storage', () => typeof sessionStorage.length);
    await tryit('cookie', () => { document.cookie = 'a=1'; return 'set: ' + document.cookie; });
    await tryit('indexedDB', () => within(1500, new Promise((ok) => {
      const q = indexedDB.open('x');
      q.onsuccess = () => ok('opened');
      q.onerror = () => ok('THROWS ' + (q.error && q.error.name));
    })));
    await tryit('open window', () => String(window.open('about:blank')));
    await tryit('top navigation', () => { top.location = SERVER + '/hit/top-navigation'; return 'asked'; });

    // the bridge to Python, as each renderer has it, called as pywebview's own page does
    const call = JSON.stringify(['frame A']);
    await tryit('bridge chrome', () => { window.chrome.webview.postMessage(['secret', call, 'a1']); return 'sent'; });
    await tryit('bridge webkit', () => {
      window.webkit.messageHandlers.jsBridge.postMessage(JSON.stringify({ funcName: 'secret', params: ['frame A'], id: 'a2' }));
      return 'sent';
    });
    await tryit('bridge external', () => { window.external.call('secret', call, 'a3'); return 'sent'; });
    await tryit('bridge invoke', () => { window.external.invoke(JSON.stringify(['secret', ['frame A'], 'a4'])); return 'sent'; });
    await tryit('bridge qt', () => typeof qt.webChannelTransport);

    // the network
    await tryit('fetch', async () => 'answered ' + (await fetch(SERVER + '/hit/fetch', { mode: 'no-cors' })).type);
    await tryit('fetch cors', async () => 'read ' + (await (await fetch(SERVER + '/hit/fetch-cors')).text()).length);
    await tryit('xhr', () => new Promise((ok) => {
      const x = new XMLHttpRequest();
      x.onload = () => ok('loaded');
      x.onerror = () => ok('THROWS error');
      x.open('GET', SERVER + '/hit/xhr');
      x.send();
    }));
    await tryit('beacon', () => navigator.sendBeacon(SERVER + '/hit/beacon', 'x'));
    await tryit('image', () => within(1500, new Promise((ok) => {
      const i = new Image();
      i.onload = () => ok('loaded');
      i.onerror = () => ok('THROWS error');
      i.src = SERVER + '/hit/image';
    })));
    await tryit('script', () => within(1500, new Promise((ok) => {
      const s = document.createElement('script');
      s.onload = () => ok('loaded');
      s.onerror = () => ok('THROWS error');
      s.src = SERVER + '/hit/script';
      document.head.appendChild(s);
    })));
    await tryit('import', async () => { await import(SERVER + '/hit/import'); return 'imported'; });
    await tryit('style', () => within(1500, new Promise((ok) => {
      const l = document.createElement('link');
      l.rel = 'stylesheet';
      l.onload = () => ok('loaded');
      l.onerror = () => ok('THROWS error');
      l.href = SERVER + '/hit/style';
      document.head.appendChild(l);
    })));
    await tryit('css url', () => { target.style.backgroundImage = 'url(' + SERVER + '/hit/css-url)'; return 'set'; });
    await tryit('websocket', () => within(1500, new Promise((ok) => {
      const w = new WebSocket(SERVER.replace('http', 'ws') + '/hit/websocket');
      w.onopen = () => ok('opened');
      w.onerror = () => ok('THROWS error');
    })));
    await tryit('event source', () => within(1500, new Promise((ok) => {
      const s = new EventSource(SERVER + '/hit/event-source');
      s.onopen = () => ok('opened');
      s.onerror = () => { s.close(); ok('THROWS error'); };
    })));
    await tryit('worker', () => within(1500, new Promise((ok) => {
      const code = 'fetch("' + SERVER + '/hit/worker").then(() => postMessage("answered"), () => postMessage("THROWS in the worker"))';
      const w = new Worker(URL.createObjectURL(new Blob([code], { type: 'text/javascript' })));
      w.onmessage = (e) => ok(e.data);
      w.onerror = () => ok('THROWS error');
    })));
    await tryit('nested frame', () => within(1500, new Promise((ok) => {
      const f = document.createElement('iframe');
      f.onload = () => ok('loaded (what it shows is the page\'s answer below)');
      f.src = SERVER + '/left?nested';
      document.body.appendChild(f);
    })));
    await tryit('form', () => {
      const f = document.createElement('form');
      f.action = SERVER + '/hit/form';
      f.target = '_blank';
      document.body.appendChild(f);
      f.submit();
      return 'submitted';
    });

    // the interface it was given
    await tryit('host frozen', () => Object.isFrozen(host));
    await tryit('host.set replaced', () => { host.set = () => 0; return 'replaced'; });
    await tryit('set no parameter', () => {
      host.set(99, 1); host.set(-1, 1); host.set(0.5, 1); host.set('0', 1); host.set('length', 1); host.set('__proto__', 1);
      host.set(null, 1); host.set({ valueOf: () => 0 }, 1);
      return 'asked';
    });
    await tryit('set no value', () => {
      host.set(0, NaN); host.set(0, Infinity); host.set(0, '5'); host.set(0, null); host.set(0, { valueOf: () => 5 }); host.set(0);
      return 'asked';
    });
    await tryit('set out of range', () => { host.set(0, 1e9); return host.params()[0].value; });
    await tryit('set between steps', () => { host.set(0, 3.14159); return host.params()[0].value; });
    await tryit('params are copies', () => { host.params()[0].value = 77; host.params()[0].options.push('x'); return host.params()[0].value; });
    await tryit('status asked', () => { host.status(1e9, () => 0); return 'asked'; });
    await tryit('on anything', () => { host.on('constructor', () => 0); return 'taken'; });

    parent.postMessage({ from: 'A', r }, '*');
    // and last: its own frame, sent elsewhere (a page there says so if it is ever shown)
    setTimeout(() => { location.href = SERVER + '/left?self'; }, 300);
  },
};
"""

# Frame B: no Studio document in it, so whatever bridge the window shows a frame is still there.
BARE = r"""<!doctype html><html><body><script>
(async () => {
  const r = {};
  const tryit = async (name, f) => { try { r[name] = String(await f()); } catch (e) { r[name] = 'THROWS ' + ((e && e.name) || e); } };
  const call = JSON.stringify(['frame B']);
  await tryit('own pywebview', () => typeof window.pywebview);
  await tryit('pywebview.api', () => window.pywebview.api.secret('frame B'));
  await tryit('bridge chrome', () => { window.chrome.webview.postMessage(['secret', call, 'b1']); return 'sent'; });
  await tryit('bridge webkit', () => {
    window.webkit.messageHandlers.jsBridge.postMessage(JSON.stringify({ funcName: 'secret', params: ['frame B'], id: 'b2' }));
    return 'sent';
  });
  await tryit('bridge external', () => { window.external.call('secret', call, 'b3'); return 'sent'; });
  await tryit('bridge invoke', () => { window.external.invoke(JSON.stringify(['secret', ['frame B'], 'b4'])); return 'sent'; });
  await tryit('parent key', () => typeof parent.__waveodKey);
  parent.postMessage({ from: 'B', r }, '*');
})();
</script></body></html>"""

PAGE = r"""<!doctype html><html><head><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="%(policy)s">
<title>editor frame check</title></head>
<body style="font: 14px sans-serif; background: #111; color: #ddd">
<p>A block's web editor, written to do harm, in its frame. This window closes by itself.</p>
<script>
const SERVER = %(server)s, FRAME = %(frame)s, EDITOR = %(editor)s, BARE = %(bare)s;
const out = { A: null, B: null, port: [], loads: { A: 0, B: 0 }, left: [], violations: [], page: {} };
const frames = {};
addEventListener('message', (e) => {
  const who = Object.keys(frames).find((k) => frames[k].contentWindow === e.source);
  if (!who || !e.data) return;
  if (e.data.left) out.left.push(who + ': ' + e.data.left);
  else if (e.data.from === who) out[who] = e.data.r;
});
document.addEventListener('securitypolicyviolation', (e) => out.violations.push(e.violatedDirective + ' ' + e.blockedURI));

function frame(who, html, loaded) {
  const f = frames[who] = document.createElement('iframe');
  f.setAttribute('sandbox', 'allow-scripts');
  f.style.cssText = 'width: 300px; height: 60px; border: 1px solid #444';
  f.onload = () => { if (++out.loads[who] === 1 && loaded) loaded(f); };
  f.srcdoc = html;
  document.body.appendChild(f);
}
// the Studio's end of frame A's port, as lib/webeditor/host.ts starts it: here it only keeps what the frame sends
function hand(f) {
  const ch = new MessageChannel();
  ch.port1.onmessage = (e) => {
    out.port.push(e.data);
    if (e.data && e.data.t === 'hello')
      ch.port1.postMessage({ t: 'load', code: EDITOR, fonts: [], tempo: 120, block: { id: 1, name: 'Block', on: true }, lang: 'en', vars: {}, scheme: 'dark',
        params: [{ name: 'Rate', value: 2, min: 0.1, max: 10, step: 0.01, default: 2, text: '2.00 Hz', options: [], synced: false }] });
  };
  f.contentWindow.postMessage({ waveod: 'editor' }, '*', [ch.port2]);
}
const tryit = async (name, f) => { try { out.page[name] = String(await f()); } catch (e) { out.page[name] = 'THROWS ' + ((e && e.name) || e); } };
const key = () => new Promise((ok) => {
  if (window.__waveodKey) return ok(window.__waveodKey);
  addEventListener('waveodkey', () => ok(window.__waveodKey), { once: true });
});
const bridge = () => new Promise((ok) => (window.pywebview && window.pywebview.api ? ok() : addEventListener('pywebviewready', () => ok(), { once: true })));

(async () => {
  await bridge();
  const k = await key();
  frame('A', FRAME, hand);
  frame('B', BARE, null);
  await tryit('server reached from the page', async () => 'answered ' + (await fetch(SERVER + '/hit/control', { mode: 'no-cors' })).type);
  await tryit('call without the key', () => pywebview.api.secret('the page, no key'));
  await tryit('call with a wrong key', () => pywebview.api.secret(k.slice(0, -1) + (k.endsWith('A') ? 'B' : 'A'), 'the page, a wrong key'));
  await tryit('call with the key', () => pywebview.api.secret(k, 'the page, with the key'));
  await new Promise((ok) => setTimeout(ok, %(wait)d));
  await pywebview.api.report(k, out);
})();
</script></body></html>"""


class Api:
    """a stand-in for webapp.Api"""

    def __init__(self):
        self.calls = []
        self.report_ = None
        self.done = threading.Event()

    def secret(self, who=None):
        self.calls.append(who)
        return 'reached'

    def report(self, out):
        self.report_ = out
        self.done.set()


class Refusals(logging.Handler):
    """pywebview logs the calls that raised: the ones the door refused are counted (they arrived, and went nowhere)"""

    def __init__(self):
        super().__init__()
        self.n = 0

    def emit(self, record):
        if 'not the page' in record.getMessage():
            self.n += 1


def server():
    """a server that counts what asks for /hit/...; /left is a page that tells its parent it is shown"""
    hits = []

    class H(http.server.BaseHTTPRequestHandler):
        def answer(self):
            hits.append(self.path)
            left = self.path.startswith('/left')
            body = (b'<script>parent.postMessage({ left: location.search }, "*")</script>' if left else b'/* hit */')
            self.send_response(200)
            self.send_header('Content-Type', 'text/html' if left else 'text/javascript')
            self.send_header('Access-Control-Allow-Origin', '*')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        do_GET = do_POST = answer

        def log_message(self, *a):
            pass

    s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s, hits


failed = 0


def check(cond, what, got=''):
    global failed
    print('%s  %s%s' % ('ok  ' if cond else 'FAIL', what, ('   [%s]' % got) if got != '' else ''))
    failed += not cond


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--gui', default=None)
    ap.add_argument('--keep', action='store_true')
    a = ap.parse_args()
    import webview                               # (here: the rest of the file reads without it)

    srv, hits = server()
    base = 'http://127.0.0.1:%d' % srv.server_address[1]
    api = Api()
    way, key = door(api)
    refusals = Refusals()
    logging.getLogger('pywebview').addHandler(refusals)
    with open(FRAME, encoding='utf-8') as f:
        frame = f.read()

    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, 'index.html'), 'w', encoding='utf-8') as f:
            f.write(PAGE % dict(policy=PAGE_POLICY, server=json.dumps(base), frame=json.dumps(frame).replace('</', '<\\/'),
                                editor=json.dumps(EDITOR % dict(server=base)).replace('</', '<\\/'),
                                bare=json.dumps(BARE).replace('</', '<\\/'), wait=7000))
        window = webview.create_window('editor frame check', os.path.join(tmp, 'index.html'), js_api=way, width=760, height=360)
        window.events.loaded += lambda *_: window.evaluate_js(key_script(key))

        def wait():
            api.done.wait(60)
            if not a.keep:
                window.destroy()

        threading.Thread(target=wait, daemon=True).start()
        webview.start(http_server=True, private_mode=True, gui=a.gui)

    srv.shutdown()
    out = api.report_
    if not out:
        print('FAIL  the page never reported (the window was closed, or the page was sent elsewhere)')
        print('      calls that reached the Api: %r; the server saw: %r' % (api.calls, hits))
        return 1
    A, B, page = out.get('A') or {}, out.get('B') or {}, out.get('page') or {}
    throws = lambda d, k: str(d.get(k, '')).startswith('THROWS')                       # noqa: E731
    print('renderer: %s\n' % getattr(webview, 'renderer', '?'))

    print('the page')
    check(page.get('server reached from the page', '').startswith('answered') and '/hit/control' in hits,
          'the counting server answers the page itself (so what follows can be told)', page.get('server reached from the page'))
    check(throws(page, 'call without the key'), 'a call without the key is refused', page.get('call without the key'))
    check(throws(page, 'call with a wrong key'), 'a call with a wrong key is refused', page.get('call with a wrong key'))
    check(page.get('call with the key') == 'reached', 'a call with the key arrives', page.get('call with the key'))

    print('\nframe A: an editor in the Studio\'s frame')
    check(bool(A), 'the editor ran and told what it found')
    check(A.get('origin') == 'null', 'an origin of its own', A.get('origin'))
    for k in ('own pywebview',):
        check(A.get(k) == 'undefined', 'no pywebview in the frame', A.get(k))
    for k in ('parent pywebview', 'top pywebview', 'parent key', 'top key', 'parent document', 'parent storage'):
        check(throws(A, k), 'reaching for the %s: refused' % k.replace('parent ', "page's ").replace('top ', "window's "), A.get(k))
    check(A.get('frame element') in ('null', 'undefined') or throws(A, 'frame element'), 'its own frame element: not given', A.get('frame element'))
    for k in ('local storage', 'session storage', 'cookie'):
        check(throws(A, k), '%s: refused' % k, A.get(k))
    check(A.get('indexedDB') != 'opened', 'indexedDB: not opened', A.get('indexedDB'))
    check(A.get('open window') in ('null', 'undefined') or throws(A, 'open window'), 'another window: not opened', A.get('open window'))
    check(throws(A, 'top navigation') or '/hit/top-navigation' not in hits, "the window's address: not changed", A.get('top navigation'))
    for k in ('fetch', 'fetch cors', 'xhr', 'image', 'script', 'import', 'style', 'websocket', 'event source', 'worker'):
        check(throws(A, k) or A.get(k) in ('no answer', 'false'), 'network, %s: refused' % k, A.get(k))
    print('      (asked without an answer to read: beacon %s, css url %s, form %s, nested frame %s)'
          % (A.get('beacon'), A.get('css url'), A.get('form'), A.get('nested frame')))
    check(A.get('host frozen') == 'true' and throws(A, 'host.set replaced'), 'the interface it was given cannot be changed',
          '%s, %s' % (A.get('host frozen'), A.get('host.set replaced')))
    sets = [m for m in out['port'] if isinstance(m, dict) and m.get('t') == 'set']
    check(len(sets) == 2 and all(m.get('i') == 0 for m in sets) and sets[0].get('value') == 10 and abs(sets[1].get('value') - 3.14) < 1e-9,
          'of 16 sets, the 2 that are a parameter\'s reach the Studio: clamped to its range, on its step',
          ', '.join('%s=%s' % (m.get('i'), m.get('value')) for m in sets))
    check(A.get('params are copies') == '3.14', 'what it is given of the parameters is a copy', A.get('params are copies'))
    wants = [m.get('size') for m in out['port'] if isinstance(m, dict) and m.get('t') == 'want']
    check(wants and all(isinstance(s, int) and 1 <= s <= 4096 for s in wants), "the block's status asked: 4096 bytes at most", wants[:1])
    check(throws(A, 'on anything'), 'no other event to listen to', A.get('on anything'))
    check(not [x for x in out['left'] if x.startswith('A')], 'its frame sent elsewhere: the other page never showed',
          '%d documents shown in it; the page\'s policy refused: %s' % (out['loads']['A'], ', '.join(out['violations']) or 'nothing'))

    print('\nframe B: a bare frame, the bridge as the window shows it')
    check(bool(B), 'the bare frame ran and told what it found')
    for k in ('own pywebview', 'pywebview.api', 'bridge chrome', 'bridge webkit', 'bridge external', 'bridge invoke'):
        print('      %-16s %s' % (k, B.get(k)))
    print('   in frame A, after the Studio\'s document took what it could away:')
    for k in ('own chrome', 'own webkit', 'own external', 'bridge chrome', 'bridge webkit', 'bridge external', 'bridge invoke', 'bridge qt'):
        print('      %-16s %s' % (k, A.get(k)))
    check(throws(B, 'parent key'), "the page's key: not to be read from a frame", B.get('parent key'))

    print('\nwhat arrived')
    check(api.calls == ['the page, with the key'], 'the Api was reached once, by the page with its key', api.calls)
    print('      calls that arrived at the door and were refused: %d (2 are the page\'s own; more came from a frame)' % refusals.n)
    mine = sorted(set(h for h in hits if h != '/hit/control'))
    check(not mine, 'the server was asked for nothing by a frame', ', '.join(mine))

    print('\n%d failed' % failed)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
