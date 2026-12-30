/**
 * The worker a pedal editor runs in when it is not the Studio's own (lib/wvuiApart.ts has the page's end and says why).
 * The editor's calls are answered from a copy of what the page last sent. What it does goes back together, once its call
 * and all that follows from it are over: one that never comes back, or changes something at every refresh, sends nothing
 * and does not flood the page.
 */
import { Editor, type Host, type HostParam } from './wvui';
import type { FromApart, ToApart } from './wvuiApart';

const scope = self as unknown as {
  fonts: FontFaceSet;
  onmessage: ((e: MessageEvent<ToApart>) => void) | null;
  postMessage(m: FromApart, move: Transferable[]): void;
};
const post = (m: FromApart, move: Transferable[] = []) => scope.postMessage(m, move);
const WANT_MS = 200;

let params: (HostParam | null)[] = [], tempo = 120, colours: string[] = [], status: Uint8Array | null = null;
let ed: Editor | null = null, over = false, asked = 0;
const canvas = new OffscreenCanvas(1, 1);
const sets = new Map<number, number>();                  // set here, not sent yet
const pending = new Map<number, number>();               // parameter -> the number of its last set, until the page has it
let sent = 0, waiting = false, painted = false;
const news = new Map<string, FromApart>();               // the last of each kind

function later() {
  if (waiting) return;
  waiting = true;
  setTimeout(flush, 0);
}
function tell(m: FromApart) {
  news.set(m.t, m);
  later();
}
function flush() {
  waiting = false;
  for (const m of news.values()) post(m);
  news.clear();
  if (sets.size) {
    sent++;
    for (const i of sets.keys()) pending.set(i, sent);
    post({ t: 'set', sets: [...sets], n: sent });
    sets.clear();
  }
  if (painted) {
    painted = false;
    const image = canvas.transferToImageBitmap();
    post({ t: 'image', image }, [image]);
  }
}

const host: Host = {
  param: (i) => params[i] ?? null,
  set(i, value) {
    const p = params[i];
    if (!p) return;
    let v = Math.min(p.max, Math.max(p.min, value));
    if (p.step > 0) v = Math.min(p.max, p.min + Math.round((v - p.min) / p.step) * p.step);
    if (v === p.value) return;
    p.value = v;                                         // shown at once; the page's answer brings its text
    sets.set(i, v);
    later();
  },
  tempo: () => tempo,
  status(size) {
    const now = performance.now();
    if (!asked || now - asked > WANT_MS) {
      asked = now;
      post({ t: 'want', size });
    }
    return status;
  },
  colour: (role) => colours[role] ?? colours[0],
  held: (on) => tell({ t: 'held', on }),
  docked: (cells) => tell({ t: 'docked', cells }),
  title: (title, note) => tell({ t: 'title', title, note }),
  failed: (why) => post({ t: 'failed', why }),
  painted() {
    painted = true;
    later();
  },
};

async function load(m: ToApart & { t: 'load' }) {
  ({ params, tempo, colours } = m);
  try {
    await Promise.all(m.fonts.map(async (f) => {
      const face = new FontFace(f.family, f.data, { weight: f.weight, style: f.style });
      scope.fonts.add(face);
      await face.load().catch(() => {});                 // the system's letters then
    }));
    let stopped = '';
    const e = await Editor.load(m.bytes, canvas, { ...host, failed: (why) => (ed ? host.failed(why) : (stopped = why)) }, m.ids);
    if (stopped) return post({ t: 'failed', why: stopped });
    if (!e) return post({ t: 'refused' });
    ed = e;
    post({ t: 'ready', height: e.height });
  } catch (e) {
    post({ t: 'failed', why: e instanceof Error ? e.message : String(e) });
  }
}

scope.onmessage = ({ data: m }) => {
  switch (m.t) {
    case 'load': void load(m); break;
    case 'ping': post({ t: 'pong' }); break;
    case 'params':
      // a parameter set here that the page had not got to when it sent this keeps the value it has here
      params = m.params.map((p, i) => {
        const n = pending.get(i), was = params[i];
        if (sets.has(i) || (n !== undefined && n > m.ack)) return p && was ? { ...p, value: was.value } : p;
        pending.delete(i);
        return p;
      });
      tempo = m.tempo;
      ed?.refresh();
      break;
    case 'colours':
      colours = m.colours;
      ed?.recolour();
      break;
    case 'status': status = m.bytes; break;
    case 'size': ed?.size(m.width); break;
    case 'down': ed?.down(m.id, m.x, m.y, m.slop); break;
    case 'move': {
      const on = ed?.move(m.id, m.x, m.y) ?? false;
      if (on !== over) post({ t: 'over', on: (over = on) });
      break;
    }
    case 'up': ed?.up(m.id, m.x, m.y, m.tap); break;
    case 'turn': ed?.turn(m.control, m.delta); break;
    case 'pressed': ed?.pressed(m.control); break;
  }
};
