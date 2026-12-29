/**
 * The blocks whose own editor the Studio shows: the pedal's editor (src/ui/editors), built as a WebAssembly module
 * (python tools/wvui_wasm.py studio) and run by lib/wvui.ts. A block has it by its id and its number of parameters,
 * as on the pedal (src/ui/block_ui.c); `name` is the word on the pedal's button that opens it, in the Studio's
 * language (the catalog's studio.blocked.*, the pedal's fw.edit.* word for word).
 *
 * An editor that draws its block as it runs (Studio Comp's and Gate SC's traces, Poly Synth's Play, the step of
 * Pattern Tremolo that plays) reads that from the pedal (lib/status.ts; protocol 32): with an older firmware, or
 * none, it shows the block's settings alone.
 */
import type { Block } from './types';
import type { MsgKey } from './i18n.svelte';
import delay from '../assets/editors/delay.wasm?url';
import room from '../assets/editors/spatial_reverb.wasm?url';
import synth from '../assets/editors/poly_synth.wasm?url';
import comp from '../assets/editors/studio_comp.wasm?url';
import gate from '../assets/editors/gate_sc.wasm?url';
import steps from '../assets/editors/pattern_tremolo.wasm?url';
import sliders from '../assets/editors/graphic_eq.wasm?url';

export interface BlockEditor {
  ids: number[];
  params: number;
  name: MsgKey;
  url: string;
}

const id = (menu: number, n: number) => (0x57000000 | (menu << 16) | n) >>> 0;     // src/sdk/wvfx.h WVFX_ID
const DYN = 0, FX = 1, EQ = 7, MOD = 8, DLY = 9, RVB = 10;

const EDITORS: BlockEditor[] = [
  { ids: [id(DLY, 1)], params: 10, name: 'blocked.echoes', url: delay },
  { ids: [id(RVB, 4)], params: 15, name: 'blocked.room', url: room },
  { ids: [id(FX, 12), 0x57017e02], params: 15, name: 'blocked.synth', url: synth },
  { ids: [id(DYN, 4)], params: 12, name: 'blocked.comp', url: comp },
  { ids: [id(DYN, 1)], params: 6, name: 'blocked.gate', url: gate },
  { ids: [id(MOD, 7)], params: 27, name: 'blocked.steps', url: steps },
  { ids: [id(EQ, 2)], params: 8, name: 'blocked.sliders', url: sliders },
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
