// The Studio's end of a web editor's frame (studio/ui/src/lib/webeditor/host.ts, WebFrame) against a frame that
// sends anything: what an editor's code can make the Studio do is a parameter set, each number of it checked.
// node tests/webframe.mjs            (Node 22.6 or later: it runs the TypeScript file as it is)
import { fileURLToPath, pathToFileURL } from 'node:url';
import { dirname, join } from 'node:path';

const here = dirname(fileURLToPath(import.meta.url));
const { WebFrame, HOST_ABI } = await import(pathToFileURL(process.argv[2] ?? join(here, '..', 'studio', 'ui', 'src', 'lib', 'webeditor', 'host.ts')).href);

let fail = 0;
const check = (ok, what) => {
  if (!ok) fail++;
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`);
};
const tick = () => new Promise((r) => setTimeout(r, 15));

/** a WebFrame and the frame's end of its port */
async function pair(code = 'export default {}') {
  const calls = [], got = [];
  const io = {};
  for (const n of ['set', 'held', 'want', 'sized', 'ready', 'refused', 'stopped', 'close']) io[n] = (...a) => calls.push([n, ...a]);
  let port = null, hand = null;
  const frame = { contentWindow: { postMessage: (m, origin, ports) => { hand = [m, origin]; port = ports[0]; } } };
  const view = () => ({ params: [{ name: 'Rate', value: 2 }], tempo: 120, block: { id: 7, name: 'B', on: true }, lang: 'en', vars: { '--bg': '#000' }, scheme: 'dark' });
  const web = new WebFrame(frame, code, view, [], io);
  port.onmessage = (e) => got.push(e.data);
  const send = async (...ms) => {
    for (const m of ms) port.postMessage(m);
    await tick();
  };
  return { web, calls, got, send, hand, end: () => { web.destroy(); port.close(); } };
}
const names = (calls) => calls.map((c) => c[0]).join(' ');

check(HOST_ABI === 1, 'the interface is version 1');

// ---------------------------------------------------------------- the hand over
{
  const p = await pair('THE CODE');
  check(p.hand[0].waveod === 'editor' && p.hand[1] === '*', 'the frame is handed a port, and nothing else, over its window');
  await p.send({ t: 'set', i: 0, value: 1 }, { t: 'held', on: true }, { t: 'want', size: 8 });
  check(!p.calls.length, 'before the editor shows: a set, a hold, a status asked do nothing');
  await p.send({ t: 'hello', abi: 1 });
  const load = p.got.find((m) => m.t === 'load');
  check(load?.code === 'THE CODE' && load.params[0].name === 'Rate' && load.tempo === 120 && load.lang === 'en' && load.vars['--bg'] === '#000',
        'hello: the code, the parameters, the tempo, the look');
  p.web.params([{ name: 'x' }]);
  p.web.tempo(90);
  p.web.status(new Uint8Array(4));
  await tick();
  check(p.got.length === 1, 'nothing more is sent until the editor shows');
  await p.send({ t: 'ready', abi: 1, height: 480.2 });
  check(names(p.calls) === 'sized ready' && p.calls[0][1] === 481, 'ready: its height (a whole number of pixels), then shown');
  p.end();
}

// ---------------------------------------------------------------- what a frame may ask
{
  const p = await pair();
  await p.send({ t: 'hello' }, { t: 'ready' });
  p.calls.length = 0;

  await p.send({ t: 'set', i: 3, value: 0.5, n: 1 }, { t: 'set', i: 0, value: -24, n: 2 });
  check(JSON.stringify(p.calls) === '[["set",3,0.5],["set",0,-24]]', 'a set: the parameter and the value');
  p.calls.length = 0;
  await p.send({ t: 'set', i: '3', value: 1 }, { t: 'set', i: 1.5, value: 1 }, { t: 'set', i: NaN, value: 1 }, { t: 'set', i: null, value: 1 },
               { t: 'set', i: '__proto__', value: 1 }, { t: 'set', i: [1], value: 1 }, { t: 'set', i: { valueOf: 1 }, value: 1 }, { t: 'set', value: 1 },
               { t: 'set', i: 1, value: '1' }, { t: 'set', i: 1, value: NaN }, { t: 'set', i: 1, value: Infinity }, { t: 'set', i: 1, value: -Infinity },
               { t: 'set', i: 1, value: null }, { t: 'set', i: 1, value: [1] }, { t: 'set', i: 1, value: { a: 1 } }, { t: 'set', i: 1 }, { t: 'set', i: 1, value: true },
               { t: 'set', i: 1, value: 10n });
  check(!p.calls.length, 'a set whose parameter is no whole number, or whose value is no finite number: nothing (18 of them)');
  await p.send({ t: 'set', i: -1, value: 1 }, { t: 'set', i: 1e9, value: 1e300 });
  check(JSON.stringify(p.calls) === '[["set",-1,1],["set",1000000000,1e+300]]',
        'a parameter the block has not, a value out of range: passed on as numbers (the block editor and the store refuse and clamp them)');
  p.calls.length = 0;

  await p.send({ t: 'held', on: true }, { t: 'held', on: 1 }, { t: 'held', on: 'true' }, { t: 'held' });
  check(JSON.stringify(p.calls) === '[["held",true],["held",false],["held",false],["held",false]]', 'a hold: true or not');
  p.calls.length = 0;

  await p.send({ t: 'want', size: 12 }, { t: 'want', size: 4096 }, { t: 'want', size: 0 }, { t: 'want', size: -4 }, { t: 'want', size: 4097 },
               { t: 'want', size: 1e9 }, { t: 'want', size: 12.5 }, { t: 'want', size: '12' }, { t: 'want', size: NaN }, { t: 'want' });
  check(JSON.stringify(p.calls) === '[["want",12],["want",4096]]', "the block's status: 1 to 4096 bytes, a whole number, or nothing");
  p.calls.length = 0;

  await p.send({ t: 'size', height: 300 }, { t: 'size', height: 0 }, { t: 'size', height: 20000 }, { t: 'size', height: 20001 }, { t: 'size', height: -1 },
               { t: 'size', height: NaN }, { t: 'size', height: Infinity }, { t: 'size', height: '300' }, { t: 'size' });
  check(JSON.stringify(p.calls) === '[["sized",300],["sized",0],["sized",20000]]', 'a height: 0 to 20000 pixels, or nothing');
  p.calls.length = 0;

  await p.send({ t: 'key', key: 'Enter' }, { t: 'key', key: 'F5' }, { t: 'key' }, { t: 'key', key: ['Escape'] });
  check(!p.calls.length, 'a key that is not Escape: nothing');
  await p.send({ t: 'key', key: 'Escape' });
  check(names(p.calls) === 'close', 'Escape: the sheet closes');
  p.calls.length = 0;

  const warn = console.warn;
  let warned = 0;
  console.warn = () => warned++;
  await p.send(null, undefined, 0, 'set', [], [1, 2], { t: 'nothing' }, { t: 'load', code: 'x' }, { t: 'params', params: [] }, { t: 'status' },
               { t: 'constructor' }, { t: '__proto__' }, { t: 'toString' }, { t: ['set'], i: 1, value: 1 }, {}, { set: 1 }, new Uint8Array(4),
               { t: 'error', why: 'x'.repeat(5000) });
  console.warn = warn;
  check(!p.calls.length && warned === 1, 'anything else (no kind, a kind of the Studio\'s own, a kind that is no text): nothing; an error is a line in the console');

  await p.send({ t: 'failed', why: 'y'.repeat(5000) });
  check(names(p.calls) === 'stopped' && p.calls[0][1].length === 400, 'failed: the editor stops, with 400 characters of why at most');
  p.calls.length = 0;
  await p.send({ t: 'failed', why: { toString: 1 } }, { t: 'failed' });
  check(names(p.calls) === 'stopped stopped' && typeof p.calls[0][1] === 'string' && p.calls[1][1] === '', '    whatever the why is, a text');
  p.calls.length = 0;
  await p.send({ t: 'refused', abi: 9 });
  check(names(p.calls) === 'refused', 'refused: an editor for a later version of the interface');
  p.end();
}

// ---------------------------------------------------------------- the answer to a set
{
  const p = await pair();
  await p.send({ t: 'hello' }, { t: 'ready' });
  p.got.length = 0;
  p.web.params([{ name: 'a' }]);
  await tick();
  check(p.got[0]?.t === 'params' && p.got[0].ack === 0, 'the parameters, before any set: none acknowledged');
  await p.send({ t: 'set', i: 0, value: 1, n: 5 }, { t: 'set', i: 0, value: 2, n: 3 }, { t: 'set', i: 0, value: 3, n: 'x' }, { t: 'set', i: 0, value: 4, n: 6.5 });
  p.web.params([]);
  await tick();
  check(p.got.at(-1).ack === 5, "the last set that got here is acknowledged: the highest whole number, a set's own");
  await p.send({ t: 'set', i: 'bad', value: 1, n: 99 });
  p.web.params([]);
  await tick();
  check(p.got.at(-1).ack === 5, 'a set that was refused acknowledges nothing');

  const bytes = new Uint8Array([1, 2, 3]);
  p.web.status(bytes);
  p.web.status(null);
  p.web.tempo(97);
  p.web.look({ block: { id: 1, name: 'n', on: false }, vars: { '--a': 'b' }, scheme: 'light', params: [{ secret: 1 }], tempo: 1, lang: 'x' });
  await tick();
  const [st, none, tempo, look] = p.got.slice(-4);
  check(st.t === 'status' && st.bytes.length === 3 && st.bytes[1] === 2 && none.bytes === null && tempo.tempo === 97,
        "the block's status (a copy), no status, the tempo");
  check(look.t === 'block' && look.block.name === 'n' && look.scheme === 'light' && !('params' in look) && !('tempo' in look), 'the look: the block, the colours, the scheme and no more');

  p.web.destroy();
  p.calls.length = 0;
  const n = p.got.length;
  await p.send({ t: 'set', i: 0, value: 1 }, { t: 'key', key: 'Escape' }, { t: 'hello' });
  p.web.params([]);
  await tick();
  check(!p.calls.length && p.got.length === n, 'after the sheet closed: the frame is not heard and not told');
  p.end();
}

console.log(fail ? `${fail} failed` : 'all as it should');
process.exit(fail ? 1 : 0);
