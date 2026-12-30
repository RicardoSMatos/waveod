/**
 * A block's pedal editor running in the Studio's page (lib/wvui.ts has the editor itself): the ones the Studio carries.
 * What is here serves the ones that run apart too (lib/wvuiApart.ts): the pointer over the canvas, and the theme's
 * colours.
 */
import { Editor, FACES, ROLES, SLOP_MOUSE, SLOP_TOUCH, W, type Control, type EditorView, type Host } from './wvui';

/** what the page gives an editor: the table's Host, with the block's two colours in the place of the theme's */
export type PageHost = Omit<Host, 'colour' | 'painted'> & {
  /** the block's colour and its dim one (CSS colours) */
  block(): [string, string];
};

/** the theme's colour of a role, as a canvas takes it: a variable's value */
export function themeColour(css: CSSStyleDeclaration, role: number, block: [string, string]): string {
  const colour = role === 12 || role === 13 ? block[role - 12] : `var(${ROLES[role] ?? '--bg'})`;
  const m = /^var\((--[\w-]+)\)$/.exec(colour.trim());
  return m ? css.getPropertyValue(m[1]).trim() || '#000' : colour;
}

export interface Pointer {
  down(id: number, x: number, y: number, slop: number): boolean;
  move(id: number, x: number, y: number): void;
  up(id: number, x: number, y: number, tap: boolean): void;
  /** the canvas shows this many of the screen's own pixels wide */
  size(width: number): void;
}

/** the canvas watched: its size, and the pointer over it in the area's pixels. Returns what ends it. */
export function watchCanvas(canvas: HTMLCanvasElement, to: Pointer): () => void {
  const at = (e: PointerEvent): [number, number] => {
    const r = canvas.getBoundingClientRect(), k = r.width / W;
    return [(e.clientX - r.left) / k, (e.clientY - r.top) / k];
  };
  const down = (e: PointerEvent) => {
    if (e.button > 0 || !to.down(e.pointerId, ...at(e), e.pointerType === 'mouse' ? SLOP_MOUSE : SLOP_TOUCH)) return;
    e.preventDefault();
    canvas.setPointerCapture(e.pointerId);
  };
  const move = (e: PointerEvent) => to.move(e.pointerId, ...at(e));
  const up = (e: PointerEvent) => to.up(e.pointerId, ...at(e), e.type === 'pointerup');
  const fit = () => {
    if (canvas.clientWidth) to.size(canvas.clientWidth * (window.devicePixelRatio || 1));
  };
  canvas.style.touchAction = 'none';
  canvas.addEventListener('pointerdown', down);
  canvas.addEventListener('pointermove', move);
  canvas.addEventListener('pointerup', up);
  canvas.addEventListener('pointercancel', up);
  const seen = new ResizeObserver(fit);
  seen.observe(canvas);
  fit();
  return () => {
    seen.disconnect();
    canvas.removeEventListener('pointerdown', down);
    canvas.removeEventListener('pointermove', move);
    canvas.removeEventListener('pointerup', up);
    canvas.removeEventListener('pointercancel', up);
  };
}

export class PageEditor implements EditorView {
  readonly height: number;
  private stop: () => void;

  private constructor(private canvas: HTMLCanvasElement, private ed: Editor) {
    this.height = ed.height;
    this.stop = watchCanvas(canvas, {
      down: (...a) => ed.down(...a),
      move: (...a) => (canvas.style.cursor = ed.move(...a) ? 'pointer' : ''),
      up: (...a) => ed.up(...a),
      size: (w) => ed.size(w),
    });
  }

  /** the editor of a module on a canvas; null = this Studio does not run it */
  static async load(bytes: ArrayBuffer, canvas: HTMLCanvasElement, host: PageHost, ids: number[]): Promise<PageEditor | null> {
    await Promise.all(FACES.map((f) => document.fonts.load(f)));
    const ed = await Editor.load(bytes, canvas, { ...host, colour: (role) => themeColour(getComputedStyle(canvas), role, host.block()) }, ids);
    return ed && new PageEditor(canvas, ed);
  }

  refresh() { this.ed.refresh(); }
  recolour() { this.ed.recolour(); }
  turn(control: Control, delta: number) { this.ed.turn(control, delta); }
  pressed(control: Control) { this.ed.pressed(control); }
  set(i: number, value: number) { this.ed.t_set(i, value); }
  destroy() {
    this.stop();
    this.canvas.style.cursor = '';
    this.ed.destroy();
  }
}
