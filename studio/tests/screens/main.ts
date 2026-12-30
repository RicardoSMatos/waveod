// The page of tests/check_screens.py: the pedal's editors run by the Studio's own code (ui/src/lib), in the page and in
// a worker, and what each did told to Python.
import '../../ui/src/app.css';
import { PageEditor, type PageHost } from '../../ui/src/lib/wvuiPage';
import { ApartEditor, HUNG } from '../../ui/src/lib/wvuiApart';
import type { DockCell, EditorView, HostParam } from '../../ui/src/lib/wvui';

interface Case { name: string; file: string; ids: number[]; params: HostParam[]; kind: 'same' | 'hostile' }
const wait = (ms: number) => new Promise((ok) => setTimeout(ok, ms));
const here = document.getElementById('here')!;
const WIDTH = 600;

/** a block with these parameters, and an editor on a canvas of its own */
class Bench {
  canvas = document.createElement('canvas');
  params: HostParam[];
  cells: DockCell[] = [];
  sets = 0;
  odd = 0;                      // sets that are no value of a parameter of the block
  held: boolean[] = [];
  failed = '';
  ed: EditorView | null = null;
  constructor(private c: Case, private bytes: ArrayBuffer) {
    this.params = c.params.map((p) => ({ ...p }));
    this.canvas.style.cssText = `display:block;width:${WIDTH}px;font-variant-numeric:normal`;
    here.append(this.canvas);
  }
  host: PageHost = {
    param: (i) => this.params[i] ?? null,
    set: (i, v) => {
      this.sets++;
      const p = this.params[i];
      if (!p || !Number.isFinite(v)) this.odd++;
      if (!p) return;
      p.value = Math.min(p.max, Math.max(p.min, p.step > 0 ? p.min + Math.round((v - p.min) / p.step) * p.step : v));
      p.text = p.value.toFixed(2);
      this.ed?.refresh();
    },
    tempo: () => 96,
    status: (size) => Uint8Array.from({ length: Math.min(size, 64) }, (_, i) => (i * 7) & 63),
    block: () => ['#ff9f43', '#50300f'],
    held: (on) => this.held.push(on),
    docked: (c) => (this.cells = c),
    title: () => {},
    failed: (why) => (this.failed = why),
  };
  async open(apart: boolean) {
    const how = apart ? ApartEditor : PageEditor;
    this.ed = await how.load(this.bytes, this.canvas, this.host, this.c.ids);
    if (this.ed) this.canvas.style.aspectRatio = `480 / ${this.ed.height}`;
    return this.ed;
  }
  pointer(type: string, x: number, y: number) {
    const r = this.canvas.getBoundingClientRect(), k = r.width / 480;
    this.canvas.setPointerCapture = () => {};
    this.canvas.dispatchEvent(new PointerEvent(type, { pointerId: 5, pointerType: 'mouse', button: type === 'pointermove' ? -1 : 0,
                                                       clientX: r.left + x * k, clientY: r.top + y * k, bubbles: true }));
  }
  private copy() {
    const c = document.createElement('canvas');
    c.width = this.canvas.width;
    c.height = this.canvas.height;
    c.getContext('2d')!.drawImage(this.canvas, 0, 0);
    return c;
  }
  pixels = () => this.copy().getContext('2d')!.getImageData(0, 0, this.canvas.width, this.canvas.height).data;
  picture = () => this.copy().toDataURL();
  close() {
    this.ed?.destroy();
    this.canvas.remove();
  }
}

/** the share of pixels that differ by more than a rounding, the most one does (0..255), and whether the first picture has
 *  anything on it */
function compare(a: Uint8ClampedArray, b: Uint8ClampedArray): [number, number, boolean] {
  if (a.length !== b.length) return [1, 255, false];
  let off = 0, most = 0, drawn = 0;
  for (let i = 0; i < a.length; i += 4) {
    const d = Math.max(...[0, 1, 2, 3].map((k) => Math.abs(a[i + k] - b[i + k])));
    most = Math.max(most, d);
    if (d > 2) off++;
    if (a[i + 3]) drawn++;
  }
  return [(4 * off) / a.length, most, drawn > a.length / 40];
}

/** the same editor in the page and apart, the same things done to both */
async function same(c: Case, bytes: ArrayBuffer) {
  const two = [new Bench(c, bytes), new Bench(c, bytes)];
  const r: Record<string, unknown> = { name: c.name, steps: [] as unknown[] };
  await Promise.all(two.map((b, i) => b.open(i === 1)));
  if (!two[0].ed || !two[1].ed) return { ...r, error: `not run: ${two.map((b) => !!b.ed)}` };
  const step = async (what: string, act: (b: Bench) => void | Promise<void>) => {
    for (const b of two) await act(b);
    await wait(260);
    const [off, most, drawn] = compare(two[0].pixels(), two[1].pixels());
    if (off > 0.005 && !r.pictures) r.pictures = two.map((b) => b.picture());
    (r.steps as unknown[]).push({ what, off, most, drawn, cells: JSON.stringify(two[0].cells) === JSON.stringify(two[1].cells),
                                  values: JSON.stringify(two[0].params) === JSON.stringify(two[1].params) });
  };
  await step('opened', () => {});
  const drag = (x: number, y: number, dx: number, dy: number) => async (b: Bench) => {
    b.pointer('pointerdown', x, y);
    for (let i = 1; i <= 8; i++) {
      b.pointer('pointermove', x + (dx * i) / 8, y + (dy * i) / 8);
      await wait(12);
    }
    b.pointer('pointerup', x + dx, y + dy);
  };
  await step('dragged', drag(200, 60, 60, -25));
  await step('dragged elsewhere', drag(330, 90, -50, 20));
  await step('touched', (b) => {
    b.pointer('pointerdown', 120, 70);
    b.pointer('pointerup', 120, 70);
  });
  await step('a knob turned', (b) => b.ed!.turn(0, 3));
  await step('MENU turned', (b) => b.ed!.turn(3 as never, 1));
  await step('a parameter changed elsewhere', (b) => {
    b.params.forEach((p) => {
      p.value = p.max;
      p.text = p.value.toFixed(2);
    });
    b.ed!.refresh();
  });
  await step('another theme', (b) => {
    document.documentElement.style.setProperty('--accent', '#12ab34');
    b.ed!.recolour();
  });
  document.documentElement.style.removeProperty('--accent');
  await step('another width', (b) => void (b.canvas.style.width = '480px'));
  r.sets = two.map((b) => b.sets > 0);
  r.odd = two[0].odd + two[1].odd;
  r.failed = two.map((b) => b.failed).join('');
  r.held = two.map((b) => b.held.length > 0 && b.held[b.held.length - 1]);      // the finger is up
  two.forEach((b) => b.close());
  return r;
}

/** an editor that misbehaves, apart: the page goes on, and it is ended when it does not */
async function hostile(c: Case, bytes: ArrayBuffer) {
  const b = new Bench(c, bytes), t0 = performance.now();
  let last = t0, gap = 0, ended = 0, error = '';
  const beat = setInterval(() => {
    const now = performance.now();
    gap = Math.max(gap, now - last);
    last = now;
    if (!ended && b.failed) ended = now - t0;
  }, 10);
  let shown = false;
  try {
    shown = !!(await b.open(true));
  } catch (e) {
    error = e instanceof Error ? e.message : String(e);
    ended = performance.now() - t0;
  }
  for (const until = performance.now() + (error || !shown ? 100 : 5000); performance.now() < until && !b.failed; ) await wait(50);
  await wait(100);
  clearInterval(beat);
  const r = { name: c.name, shown, error: (error || b.failed) === HUNG ? 'HUNG' : error || b.failed, gap: Math.round(gap), ended: Math.round(ended),
              sets: b.sets, odd: b.odd, holding: b.held.length ? b.held[b.held.length - 1] : false };
  b.close();
  return r;
}

(async () => {
  const cases = (await (await fetch('cases.json')).json()) as Case[], out: unknown[] = [];
  const files = new Map<string, ArrayBuffer>();
  for (const c of cases) files.set(c.name, await (await fetch(c.file)).arrayBuffer());
  for (const c of cases.filter((x) => x.kind === 'same')) out.push(await same(c, files.get(c.name)!).catch((e) => ({ name: c.name, error: String(e) })));
  out.push(...(await Promise.all(cases.filter((x) => x.kind === 'hostile').map((c) => hostile(c, files.get(c.name)!)))));
  document.title = 'done';
  await (window as unknown as { pywebview: { api: { done(s: string): Promise<void> } } }).pywebview.api.done(JSON.stringify(out));
})();
