/**
 * The blocks whose own editor the Studio shows: the pedal's editor (src/ui/editors), built as a WebAssembly module
 * (python tools/wvui_wasm.py studio) and run by lib/wvui.ts. A block has it by its id and its number of parameters,
 * as on the pedal (src/ui/block_ui.c); `name` is the word on the pedal's button that opens it.
 *
 * Only the editors that show what the block is set to: one that draws the block as it runs (a meter, a trace) has
 * nothing to draw here.
 */
import type { Block } from './types';
import delay from '../assets/editors/delay.wasm?url';
import room from '../assets/editors/spatial_reverb.wasm?url';
import synth from '../assets/editors/poly_synth.wasm?url';

export interface BlockEditor {
  ids: number[];
  params: number;
  name: string;
  url: string;
}

const id = (menu: number, n: number) => (0x57000000 | (menu << 16) | n) >>> 0;     // src/sdk/wvfx.h WVFX_ID
const FX = 1, DLY = 9, RVB = 10;

const EDITORS: BlockEditor[] = [
  { ids: [id(DLY, 1)], params: 10, name: 'Echoes', url: delay },
  { ids: [id(RVB, 4)], params: 15, name: 'Room', url: room },
  { ids: [id(FX, 12), 0x57017e02], params: 15, name: 'Synth', url: synth },
];

export function editorFor(blk: Block | null): BlockEditor | null {
  if (!blk || blk.kind === 'missing') return null;
  return EDITORS.find((e) => e.ids.includes(blk.id >>> 0) && e.params === blk.params) ?? null;
}

const loaded = new Map<string, Promise<ArrayBuffer>>();

/** an editor's module (kept: the same bytes for every block of its kind) */
export function editorBytes(e: BlockEditor): Promise<ArrayBuffer> {
  let p = loaded.get(e.url);
  if (!p) {
    p = fetch(e.url).then((r) => {
      if (!r.ok) throw new Error(`${e.url}: ${r.status}`);
      return r.arrayBuffer();
    });
    p.catch(() => loaded.delete(e.url));
    loaded.set(e.url, p);
  }
  return p;
}
