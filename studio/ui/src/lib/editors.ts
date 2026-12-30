/**
 * The blocks whose own editor the Studio shows (docs/blocks.md, "Editors for the Studio"). An editor is of one of two
 * kinds, and a block may have both:
 *
 *   "wvui"   the pedal's editor (src/ui/editors, sdk/wvui.h) built as a WebAssembly module (python
 *            tools/wvui_wasm.py studio, or tools/wvfx.py pack) and run by lib/wvui.ts: the pedal's screen, in the
 *            Studio. The ones the Studio carries run in its page, any other in a worker (lib/wvuiApart.ts)
 *   "web"    a page's code made for the Studio (editor-kit/), run in a frame of its own by lib/webeditor/host.ts
 *
 * A block has an editor by its id and its number of parameters, as on the pedal (src/ui/block_ui.c). Where they come
 * from: the pedal's editors this Studio carries (the list below; `name` is the word on the pedal's button, the
 * catalog's studio.blocked.*); the web editors built with it (editors/, served beside the page: editors/index.json);
 * and the folders of the Studio's data folder (waveod_studio/editors.py), each with its manifest, which win over the
 * Studio's own for the same block: an editor being written is tried there. An effect package's editor is there too
 * (docs/wvfx_package.md), with the package's uid: it comes after the others of the folder, and a block whose module is
 * known to be of another uid does not get it.
 *
 * An editor that draws its block as it runs reads that from the pedal (lib/status.ts; protocol 32): with an older
 * firmware, or none, it shows the block's settings alone.
 */
import type { Backend } from './api';
import type { Block } from './types';
import { i18n, t, type MsgKey } from './i18n.svelte';
import { HOST_ABI } from './webeditor/host';
import delay from '../assets/editors/delay.wasm?url';
import room from '../assets/editors/spatial_reverb.wasm?url';
import synth from '../assets/editors/poly_synth.wasm?url';
import comp from '../assets/editors/studio_comp.wasm?url';
import gate from '../assets/editors/gate_sc.wasm?url';
import steps from '../assets/editors/pattern_tremolo.wasm?url';
import sliders from '../assets/editors/graphic_eq.wasm?url';

interface Common {
  ids: number[];
  params: number;
  /** the word on the button: the catalog's key, or the manifest's word per language */
  name: MsgKey | Record<string, string>;
  /** from the data folder, put there by hand: neither the Studio's own nor a package's */
  local: boolean;
  /** the package it came in */
  uid?: string;
}
export interface PedalEditor extends Common {
  kind: 'wvui';
  /** not one of the Studio's own: it runs apart from the page */
  apart: boolean;
  bytes(): Promise<ArrayBuffer>;
}
export interface WebEditor extends Common { kind: 'web'; abi: number; code(): Promise<string> }
export type OwnEditor = PedalEditor | WebEditor;
/** a block's editors: the Studio's own view and the pedal's */
export interface OwnEditors { web: WebEditor | null; pedal: PedalEditor | null }

/** an editor's manifest as the backend and editors/index.json give it (waveod_studio/editors.py: manifest()) */
export interface EditorInfo {
  dir: string;
  problem: string;
  kind?: 'web' | 'wvui';
  abi?: number;
  blocks?: number[];
  params?: number;
  name?: Record<string, string>;
  entry?: string;
  uid?: string;
  release?: string;
}
export type EditorFile = { kind: 'web'; text: string } | { kind: 'wvui'; data: string };

const id = (menu: number, n: number) => (0x57000000 | (menu << 16) | n) >>> 0;     // src/sdk/wvfx.h WVFX_ID
const DYN = 0, FX = 1, EQ = 7, MOD = 8, DLY = 9, RVB = 10;
/** the version of the pedal's table lib/wvui.ts has (waveod_studio/wvfxpkg.py SCREEN_ABI) */
const SCREEN_ABI = 1;
/** whether this Studio runs one of a package's editors: `kinds` is {kind: the version it was made for} */
export const runsOne = (kinds: Partial<Record<'web' | 'wvui', number>>) =>
  (kinds.web ?? Infinity) <= HOST_ABI || (kinds.wvui ?? Infinity) <= SCREEN_ABI;
const FILE = /^[A-Za-z0-9][A-Za-z0-9._-]*$/;

/** kept: the same bytes for every block of its kind (a failed read is tried again) */
function once<T>(read: () => Promise<T>): () => Promise<T> {
  let p: Promise<T> | null = null;
  return () => {
    if (!p) {
      p = read();
      p.catch(() => (p = null));
    }
    return p;
  };
}
async function got(url: string): Promise<Response> {
  const r = await fetch(url, { cache: 'no-store' });
  if (!r.ok) throw new Error(`${url}: ${r.status}`);
  return r;
}
const carried = (ids: number[], params: number, name: MsgKey, url: string): PedalEditor =>
  ({ kind: 'wvui', ids, params, name, local: false, apart: false, bytes: once(async () => (await got(url)).arrayBuffer()) });

const PEDAL: PedalEditor[] = [
  carried([id(DLY, 1)], 10, 'blocked.echoes', delay),
  carried([id(RVB, 4)], 15, 'blocked.room', room),
  carried([id(FX, 12), 0x57017e02], 15, 'blocked.synth', synth),
  carried([id(DYN, 4)], 12, 'blocked.comp', comp),
  carried([id(DYN, 1)], 6, 'blocked.gate', gate),
  carried([id(MOD, 7)], 27, 'blocked.steps', steps),
  carried([id(EQ, 2)], 8, 'blocked.sliders', sliders),
];

/** the word on an editor's button, in the Studio's language */
export function editorWord(e: OwnEditor): string {
  if (typeof e.name === 'string') return t(e.name);
  return e.name[i18n.lang] ?? e.name.en ?? '';
}

function fromInfo(m: EditorInfo, local: boolean, read: () => Promise<EditorFile>): OwnEditor | null {
  if (m.problem || !m.blocks?.length || typeof m.params !== 'number' || !m.name || typeof m.abi !== 'number') return null;
  const common = { ids: m.blocks.map((b) => b >>> 0), params: m.params, name: m.name, local: local && !m.uid, uid: m.uid };
  if (m.kind === 'web') {
    // made for a later version of the interface than this Studio's: not this Studio's to run (the block keeps its
    // other editor, or its knobs)
    if (m.abi > HOST_ABI) {
      console.warn(`[block editor] ${m.dir}: made for interface ${m.abi}, this Studio has ${HOST_ABI}`);
      return null;
    }
    return { ...common, kind: 'web', abi: m.abi, code: once(async () => {
      const f = await read();
      if (f.kind !== 'web') throw new Error('not a web editor');
      return f.text;
    }) };
  }
  if (m.kind === 'wvui') {
    if (m.abi > SCREEN_ABI) {
      console.warn(`[block editor] ${m.dir}: made for the pedal's table ${m.abi}, this Studio has ${SCREEN_ABI}`);
      return null;
    }
    return { ...common, kind: 'wvui', apart: true, bytes: once(async () => {
      const f = await read();
      if (f.kind !== 'wvui') throw new Error('not a wvui editor');
      const s = atob(f.data), b = new Uint8Array(s.length);
      for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i);
      return b.buffer;
    }) };
  }
  return null;
}

/** the editors that are not in the list above: the data folder's first (they win), then the Studio's own web ones */
export async function loadEditors(backend: Backend): Promise<OwnEditor[]> {
  const out: OwnEditor[] = [];
  try {
    const list = (await backend.editors()).list;
    for (const m of [...list.filter((x) => !x.uid), ...list.filter((x) => x.uid)]) {
      if (m.problem) console.warn(`[block editor] ${m.dir}: ${m.problem}`);
      const e = fromInfo(m, true, () => backend.editorFile(m.dir));
      if (e) out.push(e);
    }
  } catch (e) {
    console.warn('[block editor] the data folder was not read', e);
  }
  try {
    const list = (await (await got('./editors/index.json')).json()) as EditorInfo[];
    for (const m of Array.isArray(list) ? list : []) {
      if (m.kind !== 'web' || !FILE.test(m.dir) || !FILE.test(m.entry ?? '')) continue;
      const e = fromInfo(m, false, async () => ({ kind: 'web', text: await (await got(`./editors/${m.dir}/${m.entry}`)).text() }));
      if (e) out.push(e);
    }
  } catch { /* a Studio built without them */ }
  return out;
}

/** the editors of a block: `more` is loadEditors()'s list, `uid` whose module it is ('' or undefined: not known) */
export function editorsFor(blk: Block | null, more: OwnEditor[], uid?: string): OwnEditors {
  if (!blk || blk.kind === 'missing') return { web: null, pedal: null };
  const fits = (e: OwnEditor) => e.ids.includes(blk.id >>> 0) && e.params === blk.params && (!e.uid || !uid || e.uid === uid);
  return {
    web: (more.find((e) => e.kind === 'web' && fits(e)) as WebEditor | undefined) ?? null,
    pedal: (more.find((e) => e.kind === 'wvui' && fits(e)) as PedalEditor | undefined) ?? PEDAL.find(fits) ?? null,
  };
}
