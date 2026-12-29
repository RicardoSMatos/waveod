"""The page's way in to Api (webapp.py), behind a key that only the page has.

A block's own editor may be a web page's code written by anyone (docs/blocks.md, "Editors for the Studio"). The Studio
runs it in a frame of its own that reaches nothing of the page; on Windows a call from such a frame does not arrive
here at all (measured: studio/tests/check_editor_frame.py). Other systems show their window's bridge to every frame,
so nothing here counts on the window: each call must bring the key of this run, which webapp.main() hands to the page
itself (the top frame) and to nothing else.

pywebview calls whatever a dotted name reaches from the object it was given, private names too. So the object made
here keeps nothing in itself: the Api and the key live in its methods' closures, which no name reaches, and this
module keeps no value of its own.
"""
import hmac
import json
import secrets


def door(api):
    """-> (the object for pywebview's js_api, the key): every public method of `api`, each taking the key first"""
    key = secrets.token_urlsafe(32)
    wanted = key.encode()
    same = hmac.compare_digest
    refuse = PermissionError

    def behind(method):
        def call(self, given=None, *args):
            ok = False
            try:
                ok = same(given.encode(), wanted)
            except Exception:                           # no key, not a text: refused like a wrong one
                ok = False
            if ok is not True:
                raise refuse('not the page')
            return method(*args)
        return call

    members = {'__slots__': ()}
    for name in dir(api):
        if not name.startswith('_'):
            method = getattr(api, name)
            if callable(method):
                members[name] = behind(method)
    return type('Door', (), members)(), key


def key_script(key):
    """the JavaScript that gives the page its key (window.evaluate_js: the top frame's alone)"""
    return ('window.__waveodKey = %s; window.dispatchEvent(new Event("waveodkey"));' % json.dumps(key))
