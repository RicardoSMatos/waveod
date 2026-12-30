/**
 * A block's own editor as the pedal has it (src/sdk/wvui.h), shown by the Studio: the editor's code is the pedal's,
 * built as a WebAssembly module (tools/wvui_wasm.py, src/sdk/wvui_wasm.c), and this file stands where the firmware
 * does (src/ui/block_ui.c): it is the table of functions the editor calls. The editor's things and drawings go to a
 * canvas, in the pedal's pixels scaled to the canvas's width (lines and letters drawn at that size, not a picture
 * stretched); what the dock shows is handed to the page, which draws it its own way.
 *
 * Nothing here is the page's: the same class runs in the page (lib/wvuiPage.ts: the editors the Studio carries) and in
 * a worker of its own (lib/wvuiApart.ts: anyone else's, which may stop answering). An editor's code reaches what it
 * imports, this table, and no more; how much it may ask for is bounded here.
 *
 * The block as it runs (the table's `status`) is what the page last read from the pedal (Host.status; protocol 32):
 * the editor asks for it at every `live`, twenty times a second, as on the pedal, and the page answers with the
 * bytes it has. What is not here: what moves a parameter (a pedal, a scene) on the dock's cards.
 */

/** a parameter of the block, by its place in the block's list */
export interface HostParam {
  name: string;
  value: number;
  min: number;
  max: number;
  step: number;
  text: string;
  options: string[];
}

/** what the page gives the editor */
export interface Host {
  param(i: number): HostParam | null;
  set(i: number, value: number): void;
  tempo(): number;
  /** what the block shows of itself as it runs, as last read from the pedal: up to `size` bytes are wanted; null =
   *  none (a block without one, no pedal, nothing read yet). Called at every `live` of an editor that draws it. */
  status(size: number): Uint8Array | null;
  /** a colour of the theme by its role (sdk/wvui.h; 12 and 13: the block's two), as a canvas takes it */
  colour(role: number): string;
  /** a finger came down on the editor, or left it: while it is there the page does not read the block again */
  held(on: boolean): void;
  /** the dock changed */
  docked(cells: DockCell[]): void;
  /** the top bar's title (an editor without the edit screen's buttons) */
  title(title: string, note: string | null): void;
  /** the editor stopped (its code trapped): the page goes back to the knobs */
  failed(why: string): void;
  /** the canvas was drawn */
  painted?(): void;
}

/** an editor on the page, wherever its code runs (PageEditor, ApartEditor) */
export interface EditorView {
  /** the editor's area, in the pedal's pixels */
  readonly height: number;
  /** something of the block changed (a parameter, the tempo) */
  refresh(): void;
  /** the theme's colours, or the block's, changed */
  recolour(): void;
  /** a knob of the dock, MENU or EFX turned by `delta` detents */
  turn(control: Control, delta: number): void;
  /** MENU or EFX pressed */
  pressed(control: Control): void;
  /** a parameter set from the dock */
  set(i: number, value: number): void;
  destroy(): void;
}

/** a card of the dock, as the editor asked for it */
export interface DockCell {
  kind: 'empty' | 'own' | 'param';
  param: number;        // the block's parameter the card turns (kind 'param')
  label: string;
  note: string;
  value: string;
  frac: number;         // the bar, 0..1; < 0: none
  steps: number;        // a bar of this many parts (0: whole)
  at: number;           // ... with this one lit
  dead: boolean;
  options: string[];    // named values side by side (none: the value and its bar)
  chosen: number;
}

export const W = 480;
export const H = 168;
export const PILLS_H = 40;
export const KNOBS = 3;
export const FLAG_PILLS = 1;
export const enum Control { KNOB1, KNOB2, KNOB3, MENU, EFX }
const TURN = 0, PRESS = 1;
const TAP = 0, HOLD = 1, DRAG = 2, DRAG_END = 3;
const ROLE = 0x80000000;
const CENTER = -32768, KEEP = -32767;
const LOOK_OPTIONS = 1;
const OPTIONS_MAX = 5;
const HOLD_MS = 400;            // the pedal's long press
export const SLOP_TOUCH = 8;    // the pedal's: pixels of its screen before a press is a drag
export const SLOP_MOUSE = 4;
const LIVE_MS = 50;
// what an editor may ask for: more than any has
const THINGS_MAX = 512;
const POINTS_MAX = 4096;        // of a curve, of columns
const TEXT_MAX = 512;           // bytes
const STATUS_MAX = 4096;

/** the pedal's fonts (src/ui/fonts): the weight and size, the line's height and its baseline from the bottom */
const FONTS = [
  { css: '600 14px', line: 16, base: 3 },
  { css: '700 15px', line: 18, base: 3 },
  { css: '500 16px', line: 18, base: 3 },
];
const FAMILY = "'Barlow Semi Condensed', 'Segoe UI', sans-serif";
/** the faces the letters are drawn in, for who loads them */
export const FACES = FONTS.map((f) => `${f.css} ${FAMILY}`);
const fontOf = (f: number) => FONTS[f] ?? FONTS[2];
const RADIUS = [0, 8, 12];

/** a colour's role -> the theme's variable (app.css has the pedal's roles) */
export const ROLES: Record<number, string> = {
  1: '--bg', 2: '--surface', 3: '--sunk', 4: '--raised', 5: '--primary', 6: '--second', 7: '--quiet', 8: '--accent',
  9: '--edge', 10: '--picked', 11: '--deep', 14: '--mid', 15: '--faint', 16: '--ok',
};

const enum Align { TOP_LEFT, TOP_MID, LEFT_MID, CENTER }

interface Thing {
  label: boolean;
  parent: number;
  kids: number[];
  align: Align;
  x: number; y: number; w: number; h: number;
  colour: number;
  radius: number;
  ringW: number; ringC: number;
  draw: number;         // the editor's functions, as the module's table has them (0: none)
  touch: number;
  tag: number;
  hidden: boolean;
  text: string;
  font: number;
  wide: boolean;        // a label one line of w, cut with dots
  centred: boolean;
}

interface Exports {
  memory: WebAssembly.Memory;
  wv_start(): number;
  wv_id?(): number;
  wv_flags(): number;
  wv_create(w: number, h: number): void;
  wv_open(param: number): void;
  wv_refresh(): void;
  wv_input(kind: number, control: number, delta: number, fast: number): number;
  wv_live(): number;
  wv_draw(fn: number, g: number, w: number, h: number): void;
  wv_touch(fn: number, kind: number, first: number, tag: number, x: number, y: number, dx: number, dy: number): void;
}

const emptyCell = (): DockCell =>
  ({ kind: 'empty', param: -1, label: '', note: '', value: '', frac: -1, steps: 0, at: 0, dead: false, options: [], chosen: 0 });

export class Editor {
  /** the editor's area, in the pedal's pixels */
  readonly height: number;
  readonly pills: boolean;
  private x!: Exports;
  private ctx: CanvasRenderingContext2D;
  private things: Thing[] = [];
  private cells: DockCell[] = [];
  private scale = 1;            // canvas pixels a pedal pixel
  private sized = false;
  private gx = 0;               // the box being drawn, in the area
  private gy = 0;
  private colours = new Map<number, string>();
  private stale = false;
  private dirty = false;
  private dead = false;
  private live: ReturnType<typeof setInterval> | undefined;
  private press: { thing: number; x: number; y: number; dragging: boolean; held: boolean; timer: ReturnType<typeof setTimeout>; slop: number; id: number } | null = null;

  private constructor(private canvas: HTMLCanvasElement | OffscreenCanvas, private host: Host, x: Exports) {
    this.x = x;
    this.ctx = canvas.getContext('2d') as CanvasRenderingContext2D;
    this.pills = (x.wv_flags() & FLAG_PILLS) !== 0;
    this.height = H - (this.pills ? PILLS_H : 0);
  }

  /** the editor of a module, on a canvas (its letters' faces loaded already); null = this Studio does not run it: an
   *  editor of a later table, or of a block that is not one of `ids` */
  static async load(bytes: BufferSource, canvas: HTMLCanvasElement | OffscreenCanvas, host: Host, ids: number[], param = -1): Promise<Editor | null> {
    let ed: Editor | null = null;
    const page: Record<string, (...a: number[]) => number | void> = {};
    for (const name of TABLE)
      page[name] = (...a: number[]) => {
        if (!ed) throw new Error(`wvui: ${name} before the editor is there`);
        return (ed as unknown as Record<string, (...a: number[]) => number | void>)[`t_${name}`](...a);
      };
    const module = await WebAssembly.compile(bytes);
    if (WebAssembly.Module.imports(module).some((i) => i.module === 'wvui' && !(i.name in page))) return null;
    const { exports } = await WebAssembly.instantiate(module, { wvui: page });
    const x = exports as unknown as Exports;
    const id = (x.wv_id?.() ?? 0) >>> 0;                  // (0: it does not say)
    if ((id && !ids.some((b) => b >>> 0 === id)) || !x.wv_start()) return null;
    ed = new Editor(canvas, host, x);
    ed.start(param);
    return ed;
  }

  private start(param: number) {
    this.cells = Array.from({ length: KNOBS }, emptyCell);
    this.things = [this.thing(false, -1, 0, 0, W, this.height, ROLE, 0)];
    this.call(() => {
      this.x.wv_create(W, this.height);
      this.x.wv_open(param);
      this.x.wv_refresh();
    });
    this.host.docked(this.cells.map((c) => ({ ...c })));
    this.live = setInterval(() => {
      if (this.dead || !this.call(() => this.x.wv_live())) clearInterval(this.live);
      else if (this.dirty) this.paint();
    }, LIVE_MS);
  }

  destroy() {
    this.dead = true;
    clearInterval(this.live);
    if (this.press) {
      clearTimeout(this.press.timer);
      this.host.held(false);
    }
  }

  /** something of the block changed (a parameter, the tempo, the theme): the editor shows it */
  refresh() {
    if (this.stale || this.dead) return;
    this.stale = true;
    queueMicrotask(() => {
      this.stale = false;
      if (this.dead) return;
      this.call(() => this.x.wv_refresh());
      this.host.docked(this.cells.map((c) => ({ ...c })));
      this.paint();
    });
  }

  /** a knob of the dock, MENU or EFX turned by `delta` detents: the editor's, else the card's parameter */
  turn(control: Control, delta: number) {
    if (!delta || this.dead) return;
    if (this.call(() => this.x.wv_input(TURN, control, delta, delta))) return this.refresh();
    const cell = this.cells[control];
    if (control < KNOBS && cell?.kind === 'param') this.t_nudge(cell.param, delta);
  }

  /** MENU or EFX pressed; false = the editor left it to the page */
  pressed(control: Control): boolean {
    if (this.dead) return false;
    const used = !!this.call(() => this.x.wv_input(PRESS, control, 0, 0));
    if (used) this.refresh();
    return used;
  }

  /** a wasm call; one that traps ends the editor */
  private call<T>(fn: () => T): T | undefined {
    if (this.dead) return undefined;
    try {
      return fn();
    } catch (e) {
      this.dead = true;
      this.host.failed(e instanceof Error ? e.message : String(e));
      return undefined;
    }
  }

  // ---------------------------------------------------------------- the module's memory

  private text(at: number): string {
    if (!at) return '';
    const m = new Uint8Array(this.x.memory.buffer);
    const most = Math.min(m.length, at + TEXT_MAX);
    let end = at;
    while (end < most && m[end]) end++;
    return new TextDecoder().decode(m.subarray(at, end));
  }

  private textOr(at: number): string | null {
    return at ? this.text(at) : null;
  }

  // ---------------------------------------------------------------- the table: what an editor calls

  t_param(i: number, out: number): number {
    const p = this.host.param(i);
    if (!p) return -1;
    const v = new DataView(this.x.memory.buffer);
    const range = p.max - p.min;
    v.setFloat32(out, p.value, true);
    v.setFloat32(out + 4, p.min, true);
    v.setFloat32(out + 8, p.max, true);
    v.setFloat32(out + 12, p.step, true);
    v.setFloat32(out + 16, range > 0 ? Math.min(1, Math.max(0, (p.value - p.min) / range)) : 0, true);
    const bytes = new TextEncoder().encode(p.text).subarray(0, 23);
    const m = new Uint8Array(this.x.memory.buffer, out + 20, 24);
    m.fill(0);
    m.set(bytes);
    return 0;
  }

  t_set(i: number, value: number) {
    if (!this.host.param(i) || !Number.isFinite(value)) return;
    this.host.set(i, value);
    this.refresh();
  }

  t_nudge(i: number, steps: number) {
    const p = this.host.param(i);
    if (!p || !steps) return;
    this.host.set(i, p.value + steps * (p.step > 0 ? p.step : 1));
    this.refresh();
  }

  t_title(title: number, note: number) {
    this.host.title(this.text(title), this.textOr(note));
  }

  t_changed() {
    this.refresh();
  }

  t_dock(cell: number, label: number, value: number, frac: number) {
    if (cell < 0 || cell >= KNOBS) return;
    this.cells[cell] = { ...emptyCell(), kind: 'own', label: this.text(label), value: this.text(value), frac };
  }

  t_dock_param(cell: number, i: number, look: number, note: number) {
    if (cell < 0 || cell >= KNOBS) return;
    const p = i >= 0 ? this.host.param(i) : null;
    if (!p) {
      this.cells[cell] = emptyCell();
      return;
    }
    const c: DockCell = { ...emptyCell(), kind: 'param', param: i, label: p.name, note: this.text(note), value: p.text,
                          frac: fracOf(p), dead: note !== 0 };
    if (look === LOOK_OPTIONS && p.options.length >= 2 && p.options.length <= OPTIONS_MAX) {
      c.options = p.options.slice();
      c.chosen = Math.round((p.value - p.min) / (p.step > 0 ? p.step : 1));
    }
    this.cells[cell] = c;
  }

  t_dock_param_as(cell: number, i: number, label: number, value: number, note: number, steps: number, at: number,
                  dead: number) {
    if (cell < 0 || cell >= KNOBS) return;
    const p = i >= 0 ? this.host.param(i) : null;
    if (!p) {
      this.cells[cell] = emptyCell();
      return;
    }
    this.cells[cell] = {
      ...emptyCell(), kind: 'param', param: i, label: this.textOr(label) ?? p.name, value: this.textOr(value) ?? p.text,
      note: this.text(note), frac: fracOf(p), steps: dead || steps < 2 ? 0 : steps, at, dead: !!dead,
    };
  }

  private thing(label: boolean, parent: number, x: number, y: number, w: number, h: number, colour: number,
                radius: number): Thing {
    return { label, parent, kids: [], align: Align.TOP_LEFT, x, y, w, h, colour: colour >>> 0, radius, ringW: 0, ringC: 0,
             draw: 0, touch: 0, tag: 0, hidden: false, text: '', font: 2, wide: false, centred: false };
  }

  private add(t: Thing): number {
    const id = this.things.length;
    if (!this.things[t.parent]) throw new Error(`wvui: a thing on ${t.parent}, which is not one`);
    if (id >= THINGS_MAX) throw new Error(`wvui: more than ${THINGS_MAX} things`);
    this.things.push(t);
    this.things[t.parent].kids.push(id);
    this.dirty = true;
    return id;
  }

  private of(id: number): Thing {
    const t = id > 0 ? this.things[id] : undefined;
    if (!t) throw new Error(`wvui: ${id} is not a thing`);
    return t;
  }

  t_box(parent: number, x: number, y: number, w: number, h: number, colour: number, radius: number): number {
    return this.add(this.thing(false, parent, x, y, w, h, colour, radius));
  }

  t_label(parent: number, x: number, y: number, w: number, font: number, colour: number): number {
    const t = this.thing(true, parent, 0, 0, 0, fontOf(font).line, colour, 0);
    t.font = font;
    if (w > 0) {
      t.wide = true;
      t.w = w;
      t.centred = x === CENTER;
    }
    if (x === CENTER && y === CENTER) t.align = Align.CENTER;
    else if (x === CENTER) (t.align = Align.TOP_MID), (t.y = y);
    else if (y === CENTER) (t.align = Align.LEFT_MID), (t.x = x);
    else (t.x = x), (t.y = y);
    return this.add(t);
  }

  t_text(label: number, text: number) {
    const t = this.of(label), s = this.text(text);
    if (s === t.text) return;
    t.text = s;
    this.dirty = true;
  }

  t_font(label: number, font: number) {
    const t = this.of(label);
    if (t.font === font) return;
    t.font = font;
    t.h = fontOf(font).line;
    this.dirty = true;
  }

  t_colour(o: number, colour: number) {
    const t = this.of(o);
    if (t.colour === colour >>> 0) return;
    t.colour = colour >>> 0;
    this.dirty = true;
  }

  t_place(o: number, x: number, y: number, w: number, h: number) {
    const t = this.of(o);
    if (x !== KEEP) t.x = x;
    if (y !== KEEP) t.y = y;
    if (w !== KEEP) (t.w = w), (t.wide = t.wide || t.label);
    if (h !== KEEP) t.h = h;
    this.dirty = true;
  }

  t_show(o: number, on: number) {
    const t = this.of(o);
    if (t.hidden === !on) return;
    t.hidden = !on;
    this.dirty = true;
  }

  t_ring(box: number, width: number, colour: number) {
    const t = this.of(box);
    t.ringW = width;
    t.ringC = colour >>> 0;
    this.dirty = true;
  }

  t_on_draw(box: number, fn: number) {
    this.of(box).draw = fn;
  }

  t_on_touch(box: number, fn: number, tag: number) {
    const t = this.of(box);
    t.touch = fn;
    t.tag = tag;
  }

  t_redraw(box: number) {
    this.of(box);
    this.dirty = true;
  }

  t_text_width(text: number, font: number): number {
    return this.width(this.text(text), font);
  }

  t_line_height(font: number): number {
    return fontOf(font).line;
  }

  t_status(out: number, size: number): number {
    if (size <= 0) return 0;
    const s = this.host.status(Math.min(size, STATUS_MAX));
    if (!s || !s.length) return 0;
    const n = Math.min(size, s.length);
    new Uint8Array(this.x.memory.buffer, out, n).set(s.subarray(0, n));
    return n;
  }

  t_tempo(): number {
    return this.host.tempo();
  }

  // ---------------------------------------------------------------- drawing (inside a draw function)

  t_disc(_g: number, cx: number, cy: number, r: number, fill: number, edge: number, edgeW: number) {
    const c = this.ctx, x = this.gx + cx + 0.5, y = this.gy + cy + 0.5;
    if (fill >>> 0 !== ROLE) {
      c.fillStyle = this.colour(fill);
      c.beginPath();
      c.arc(x, y, r + 0.5, 0, 2 * Math.PI);
      c.fill();
    }
    if (edge >>> 0 !== ROLE && edgeW > 0) {
      c.strokeStyle = this.colour(edge);
      c.lineWidth = edgeW;
      c.beginPath();
      c.arc(x, y, Math.max(0, r + 0.5 - edgeW / 2), 0, 2 * Math.PI);
      c.stroke();
    }
  }

  t_line(_g: number, x1: number, y1: number, x2: number, y2: number, w: number, colour: number) {
    const c = this.ctx;
    c.strokeStyle = this.colour(colour);
    c.lineWidth = w;
    c.lineCap = 'round';
    c.beginPath();
    c.moveTo(this.gx + x1 + 0.5, this.gy + y1 + 0.5);
    c.lineTo(this.gx + x2 + 0.5, this.gy + y2 + 0.5);
    c.stroke();
  }

  t_curve(_g: number, x: number, y: number, n: number, width: number, w: number, colour: number) {
    if (n < 2) return;
    if (n > POINTS_MAX) throw new Error(`wvui: a curve of ${n} points`);
    const c = this.ctx, ys = new Int16Array(this.x.memory.buffer.slice(y, y + 2 * n));
    c.strokeStyle = this.colour(colour);
    c.lineWidth = w;
    c.lineCap = c.lineJoin = 'round';
    c.beginPath();
    for (let i = 0; i < n; i++) {
      const px = this.gx + x + ((width - 1) * i) / (n - 1) + 0.5, py = this.gy + ys[i] + 0.5;
      if (i) c.lineTo(px, py);
      else c.moveTo(px, py);
    }
    c.stroke();
  }

  t_word(_g: number, x: number, y: number, w: number, text: number, font: number, colour: number) {
    this.write(this.text(text), font, colour, this.gx + x + w / 2, this.gy + y, 'center');
  }

  t_fill(_g: number, x: number, y: number, w: number, h: number, radius: number, colour: number) {
    this.rect(this.gx + x, this.gy + y, w, h, radius, this.colour(colour));
  }

  /** a trace: one outline for the whole of it, so that columns side by side leave no seam between them */
  t_columns(_g: number, x: number, y: number, v: number, n: number, w: number, down: number, colour: number) {
    if (n > POINTS_MAX) throw new Error(`wvui: ${n} columns`);
    const c = this.ctx, m = new Uint8Array(this.x.memory.buffer, v, n);
    const x0 = this.gx + x, y0 = this.gy + y, dir = down ? 1 : -1;
    c.fillStyle = this.colour(colour);
    c.beginPath();
    for (let i = 0; i < n; ) {
      if (!m[i]) {
        i++;
        continue;
      }
      c.moveTo(x0 + i * w, y0);
      for (; i < n && m[i]; i++) {
        c.lineTo(x0 + i * w, y0 + dir * m[i]);
        c.lineTo(x0 + (i + 1) * w, y0 + dir * m[i]);
      }
      c.lineTo(x0 + i * w, y0);
      c.closePath();
    }
    c.fill();
  }

  // ---------------------------------------------------------------- the canvas

  private colour(c: number): string {
    c >>>= 0;
    if (!(c & ROLE)) return `#${c.toString(16).padStart(6, '0')}`;
    const role = c & 0xffff;
    let v = this.colours.get(role);
    if (v === undefined) this.colours.set(role, (v = this.host.colour(role)));
    return v;
  }

  /** a text's width, by the canvas that draws it: what the page's style gives its letters (the figures' width) is
   *  then the same in both */
  private width(text: string, font: number): number {
    this.ctx.font = `${fontOf(font).css} ${FAMILY}`;
    return Math.ceil(this.ctx.measureText(text).width - 0.01);
  }

  private write(text: string, font: number, colour: number, x: number, top: number, align: CanvasTextAlign) {
    const c = this.ctx, f = fontOf(font);
    c.font = `${f.css} ${FAMILY}`;
    c.fillStyle = this.colour(colour);
    c.textAlign = align;
    c.textBaseline = 'alphabetic';
    c.fillText(text, x, top + f.line - f.base);
  }

  /** a filled box: a square one's edges fall on the canvas's own pixels, so a thin one stays sharp at any size */
  private rect(x: number, y: number, w: number, h: number, radius: number, colour: string) {
    const c = this.ctx;
    if (w <= 0 || h <= 0) return;
    c.fillStyle = colour;
    const r = Math.min(radius, w / 2, h / 2);
    if (r > 0) {
      c.beginPath();
      c.roundRect(x, y, w, h, r);
      c.fill();
      return;
    }
    const k = this.scale, x0 = Math.round(x * k), y0 = Math.round(y * k);
    c.save();
    c.setTransform(1, 0, 0, 1, 0, 0);
    c.fillRect(x0, y0, Math.max(1, Math.round((x + w) * k) - x0), Math.max(1, Math.round((y + h) * k) - y0));
    c.restore();
  }

  /** the canvas this many pixels wide, as the page shows it */
  size(width: number) {
    if (!(width >= 1)) return;
    const w = Math.round(width), h = Math.round((this.height * width) / W);
    if (this.canvas.width !== w || this.canvas.height !== h) {
      this.canvas.width = w;
      this.canvas.height = h;
    }
    this.scale = w / W;
    this.sized = true;
    this.paint();
  }

  /** the theme's colours changed */
  recolour() {
    this.paint();
  }

  private paint() {
    this.dirty = false;
    if (this.dead || !this.sized) return;
    const c = this.ctx;
    this.colours.clear();
    c.setTransform(1, 0, 0, 1, 0, 0);
    c.clearRect(0, 0, this.canvas.width, this.canvas.height);
    c.setTransform(this.scale, 0, 0, this.scale, 0, 0);
    this.call(() => {
      for (const id of this.things[0].kids) this.paintThing(id, 0, 0, W, this.height);
    });
    if (!this.dead) this.host.painted?.();
  }

  /** a label's text as it shows, and how wide: one line of its width is cut with dots */
  private shown(t: Thing): [string, number] {
    let s = t.text, w = this.width(s, t.font);
    if (!t.wide || w <= t.w) return [s, w];
    while (s.length && (w = this.width(`${s}...`, t.font)) > t.w) s = s.slice(0, -1);
    return [`${s}...`, w];
  }

  /** where a thing is in its parent (at px, py and pw x ph) */
  private where(t: Thing, px: number, py: number, pw: number, ph: number): [number, number, number] {
    const w = t.label && !t.wide ? this.shown(t)[1] : t.w;
    const mid = t.align === Align.TOP_MID || t.align === Align.CENTER;
    const low = t.align === Align.LEFT_MID || t.align === Align.CENTER;
    return [px + t.x + (mid ? Math.floor((pw - w) / 2) : 0), py + t.y + (low ? Math.floor((ph - t.h) / 2) : 0), w];
  }

  private paintThing(id: number, px: number, py: number, pw: number, ph: number) {
    const t = this.things[id], c = this.ctx;
    if (t.hidden) return;
    const [x, y, w] = this.where(t, px, py, pw, ph);
    if (t.label) {
      const [s] = this.shown(t);
      if (t.centred) this.write(s, t.font, t.colour, x + w / 2, y, 'center');
      else this.write(s, t.font, t.colour, x, y, 'left');
      return;
    }
    const r = Math.min(RADIUS[t.radius] ?? RADIUS[2], w / 2, t.h / 2);
    this.rect(x, y, w, t.h, r, this.colour(t.colour === ROLE ? ROLE | 1 : t.colour));
    if (t.ringW > 0) {
      c.strokeStyle = this.colour(t.ringC);
      c.lineWidth = t.ringW;
      c.beginPath();
      c.roundRect(x + t.ringW / 2, y + t.ringW / 2, w - t.ringW, t.h - t.ringW, Math.max(0, r - t.ringW / 2));
      c.stroke();
    }
    if (!t.draw && !t.kids.length) return;
    c.save();
    c.beginPath();
    c.rect(x, y, w, t.h);
    c.clip();
    if (t.draw) {
      this.gx = x;
      this.gy = y;
      this.x.wv_draw(t.draw, id, w, t.h);
    }
    for (const kid of t.kids) this.paintThing(kid, x, y, w, t.h);
    c.restore();
  }

  // ---------------------------------------------------------------- the finger

  /** the thing that takes a finger at (x, y) of the area: the one on top, a child before what it is on */
  private hit(id: number, px: number, py: number, pw: number, ph: number, fx: number, fy: number): [number, number, number] | null {
    const t = this.things[id];
    if (t.hidden) return null;
    const [x, y, w] = id ? this.where(t, px, py, pw, ph) : [0, 0, W];
    if (fx < x || fy < y || fx >= x + w || fy >= y + t.h) return null;
    for (let i = t.kids.length - 1; i >= 0; i--) {
      const h = this.hit(t.kids[i], x, y, w, t.h, fx, fy);
      if (h) return h;
    }
    return t.touch ? [id, x, y] : null;
  }

  private touch(kind: number, first: boolean, e: { x: number; y: number }) {
    const p = this.press;
    if (!p) return;
    const t = this.things[p.thing];
    const h = this.hitOrigin(p.thing);
    this.call(() => this.x.wv_touch(t.touch, kind, first ? 1 : 0, t.tag, Math.round(e.x - h[0]), Math.round(e.y - h[1]),
                                    Math.round(e.x - p.x), Math.round(e.y - p.y)));
    if (this.dirty) this.paint();
  }

  /** a thing's top left in the area */
  private hitOrigin(id: number): [number, number] {
    const chain: number[] = [];
    for (let i = id; i > 0; i = this.things[i].parent) chain.unshift(i);
    let x = 0, y = 0, w = W, h = this.height;
    for (const i of chain) {
      const t = this.things[i];
      [x, y, w] = this.where(t, x, y, w, h);
      h = t.h;
    }
    return [x, y];
  }

  /** a finger (`id`) down at (x, y) of the area: whether something there takes it */
  down(id: number, x: number, y: number, slop: number): boolean {
    if (this.dead || this.press) return false;
    const h = this.hit(0, 0, 0, W, this.height, x, y);
    if (!h) return false;
    const press = {
      thing: h[0], x, y, dragging: false, held: false, id, slop,
      timer: setTimeout(() => {
        if (this.press !== press || press.dragging) return;
        press.held = true;
        this.touch(HOLD, false, press);
      }, HOLD_MS),
    };
    this.press = press;
    this.host.held(true);
    return true;
  }

  /** ... moved: whether something takes one there */
  move(id: number, x: number, y: number): boolean {
    const p = this.press;
    if (!p) return !this.dead && !!this.hit(0, 0, 0, W, this.height, x, y);
    if (id !== p.id) return true;
    const first = !p.dragging;
    if (first && (p.held || (Math.abs(x - p.x) <= p.slop && Math.abs(y - p.y) <= p.slop))) return true;
    p.dragging = true;
    this.touch(DRAG, first, { x, y });
    return true;
  }

  /** ... lifted (`tap` false: taken away by the system) */
  up(id: number, x: number, y: number, tap: boolean) {
    const p = this.press;
    if (!p || id !== p.id) return;
    clearTimeout(p.timer);
    if (p.dragging) this.touch(DRAG_END, false, { x, y });
    else if (!p.held && tap) this.touch(TAP, false, { x, y });
    this.press = null;
    this.host.held(false);
  }
}

const fracOf = (p: HostParam) => (p.max > p.min ? Math.min(1, Math.max(0, (p.value - p.min) / (p.max - p.min))) : 0);

/** the table's functions that are the page's (src/sdk/wvui_wasm.c: its imports; `format` is the module's own) */
const TABLE = [
  'param', 'set', 'nudge', 'title', 'changed', 'dock', 'dock_param', 'dock_param_as', 'box', 'label', 'text', 'font',
  'colour', 'place', 'show', 'ring', 'on_draw', 'on_touch', 'redraw', 'text_width', 'line_height', 'disc', 'line',
  'curve', 'word', 'fill', 'columns', 'status', 'tempo',
] as const;
