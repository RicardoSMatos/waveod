/**
 * A block's pedal editor running apart from the page: one that came in an effect package, or from the data folder. Its
 * code reaches nothing but the table it is given (lib/wvui.ts), wherever it runs; what it can do is not come back. So it
 * runs in a worker (lib/wvui.worker.ts), and one that does not answer for a few seconds is ended there, as the pedal
 * ends one with a restart (src/ui/editor_image.c). A frame of its own would not do: where the frame shares the page's
 * thread (Linux, Qt WebEngine: measured) the whole Studio would stop with it.
 *
 * The worker has a copy of what the table answers at once (the parameters, the tempo, the colours, the block as it
 * runs), and gives back pictures of the canvas, the dock and the parameters set.
 */
import { themeFonts, type WebFont } from './webeditor/host';
import { ROLES, type Control, type DockCell, type EditorView, type HostParam } from './wvui';
import { themeColour, watchCanvas, type PageHost } from './wvuiPage';

export type ToApart =
  | { t: 'load'; bytes: ArrayBuffer; ids: number[]; fonts: WebFont[]; params: (HostParam | null)[]; tempo: number; colours: string[] }
  | { t: 'params'; params: (HostParam | null)[]; tempo: number; ack: number }
  | { t: 'colours'; colours: string[] }
  | { t: 'status'; bytes: Uint8Array | null }
  | { t: 'size'; width: number }
  | { t: 'down'; id: number; x: number; y: number; slop: number }
  | { t: 'move'; id: number; x: number; y: number }
  | { t: 'up'; id: number; x: number; y: number; tap: boolean }
  | { t: 'turn'; control: number; delta: number }
  | { t: 'pressed'; control: number }
  | { t: 'ping' };
export type FromApart =
  | { t: 'ready'; height: number }
  | { t: 'refused' }
  | { t: 'failed'; why: string }
  | { t: 'image'; image: ImageBitmap }
  | { t: 'docked'; cells: DockCell[] }
  | { t: 'title'; title: string; note: string | null }
  | { t: 'set'; sets: [number, number][]; n: number }
  | { t: 'held'; on: boolean }
  | { t: 'over'; on: boolean }
  | { t: 'want'; size: number }
  | { t: 'pong' };

/** why an editor ended that did not answer any more */
export const HUNG = 'hung';
const START_MS = 8000;          // the worker has this long to show the editor
const ASK_MS = 1000;            // it is asked whether it still answers
const MISSES = 3;               // ... and ended after this many times it did not
const STATUS_MS = 50;
const WANTED_MS = 700;          // the editor asked for the block's status this long ago: it still wants it
const PARAMS = 32;
const COLOURS = 1 + Math.max(...Object.keys(ROLES).map(Number));

export class ApartEditor implements EditorView {
  height = 0;
  private worker: Worker;
  private out: ImageBitmapRenderingContext;
  private stop: (() => void) | null = null;
  private timers: ReturnType<typeof setInterval>[] = [];
  private acked = 0;
  private asked = false;
  private missed = 0;
  private want = 0;
  private wantUntil = 0;
  private sent = false;         // the worker has a status

  private constructor(private canvas: HTMLCanvasElement, private host: PageHost) {
    this.out = canvas.getContext('bitmaprenderer')!;
    this.worker = new Worker(new URL('./wvui.worker.ts', import.meta.url), { type: 'module' });
  }

  /** the editor of a module on a canvas; null = this Studio does not run it. Rejects when it never showed (HUNG: it did
   *  not answer). */
  static async load(bytes: ArrayBuffer, canvas: HTMLCanvasElement, host: PageHost, ids: number[]): Promise<ApartEditor | null> {
    const fonts = await themeFonts(), me = new ApartEditor(canvas, host);
    return new Promise((resolve, reject) => {
      const lost = (why: string) => {
        clearTimeout(late);
        me.destroy();
        reject(new Error(why));
      };
      const late = setTimeout(() => lost(HUNG), START_MS);
      me.worker.onerror = (e) => lost(e.message || 'worker');
      me.worker.onmessage = (e: MessageEvent<FromApart>) => {
        const m = e.data;
        if (m.t === 'failed') return lost(m.why);
        if (m.t !== 'ready' && m.t !== 'refused') return me.on(m);
        clearTimeout(late);
        if (m.t === 'refused') {
          me.destroy();
          return resolve(null);
        }
        me.height = m.height;
        me.begin();
        resolve(me);
      };
      me.post({ t: 'load', bytes, ids, fonts, params: me.params(), tempo: host.tempo(), colours: me.colours() });
    });
  }

  private post(m: ToApart) { this.worker.postMessage(m); }
  private params(): (HostParam | null)[] {
    return Array.from({ length: PARAMS }, (_, i) => {
      const p = this.host.param(i);
      return p && { name: p.name, value: p.value, min: p.min, max: p.max, step: p.step, text: p.text, options: [...p.options] };
    });
  }
  private colours(): string[] {
    const css = getComputedStyle(this.canvas), block = this.host.block();
    return Array.from({ length: COLOURS }, (_, role) => themeColour(css, role, block));
  }

  private begin() {
    this.worker.onmessage = (e: MessageEvent<FromApart>) => this.on(e.data);
    this.worker.onerror = (e) => this.fail(e.message || 'worker');
    this.stop = watchCanvas(this.canvas, {
      down: (id, x, y, slop) => {
        this.post({ t: 'down', id, x, y, slop });
        return true;                                     // (whether something takes it is known over there)
      },
      move: (id, x, y) => this.post({ t: 'move', id, x, y }),
      up: (id, x, y, tap) => this.post({ t: 'up', id, x, y, tap }),
      size: (width) => this.post({ t: 'size', width }),
    });
    this.timers = [
      setInterval(() => {
        if (this.asked && ++this.missed >= MISSES) return this.fail(HUNG);
        if (!this.asked) this.post({ t: 'ping' });
        this.asked = true;
      }, ASK_MS),
      setInterval(() => {
        if (performance.now() < this.wantUntil) {
          this.post({ t: 'status', bytes: this.host.status(this.want)?.slice() ?? null });
          this.sent = true;
        } else if (this.sent) {                          // it stopped asking: what it has is no longer the block's
          this.post({ t: 'status', bytes: null });
          this.sent = false;
        }
      }, STATUS_MS),
    ];
  }

  private on(m: FromApart) {
    switch (m.t) {
      case 'image':
        if (this.canvas.width !== m.image.width || this.canvas.height !== m.image.height) {
          this.canvas.width = m.image.width;             // (the context does not size its canvas)
          this.canvas.height = m.image.height;
        }
        this.out.transferFromImageBitmap(m.image);
        break;
      case 'docked':
        this.host.docked(m.cells);
        break;
      case 'title':
        this.host.title(m.title, m.note);
        break;
      case 'set':
        this.acked = m.n;
        for (const [i, v] of m.sets) this.host.set(i, v);
        this.refresh();                                  // the answer, whether the values moved or not
        break;
      case 'held':
        this.host.held(m.on);
        break;
      case 'over':
        this.canvas.style.cursor = m.on ? 'pointer' : '';
        break;
      case 'want':
        this.want = m.size;
        this.wantUntil = performance.now() + WANTED_MS;
        break;
      case 'pong':
        this.asked = false;
        this.missed = 0;
        break;
      case 'failed':
        this.fail(m.why);
        break;
    }
  }

  private fail(why: string) {
    this.destroy();
    this.host.failed(why);
  }

  refresh() { this.post({ t: 'params', params: this.params(), tempo: this.host.tempo(), ack: this.acked }); }
  recolour() { this.post({ t: 'colours', colours: this.colours() }); }
  turn(control: Control, delta: number) { this.post({ t: 'turn', control, delta }); }
  pressed(control: Control) { this.post({ t: 'pressed', control }); }
  set(i: number, value: number) {
    this.host.set(i, value);
    this.refresh();
  }
  destroy() {
    this.worker.onmessage = this.worker.onerror = null;
    this.worker.terminate();
    this.timers.forEach(clearInterval);
    this.timers = [];
    if (!this.stop) return;
    this.stop();
    this.stop = null;
    this.canvas.style.cursor = '';
    this.host.held(false);
  }
}
