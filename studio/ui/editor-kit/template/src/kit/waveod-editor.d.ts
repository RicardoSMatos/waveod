/**
 * waveod Studio's interface for a block's own web editor, version 1 (docs/blocks.md, "Editors for the Studio").
 *
 * An editor is one file, an ES module that needs nothing else, whose default export is an `Editor`. The Studio runs
 * it in a frame of its own: the frame's document is the editor's to fill (`target`), and `host` is all it has of the
 * Studio. There is no network, no storage and no other page in that frame.
 *
 * The Studio's look comes as CSS custom properties on the document's root, the same names the Studio's own pages
 * use, kept up as the theme changes: the grounds `--bg --sunk --surface --deep --raised --picked`, the lines and
 * texts `--edge --faint --quiet --mid --second --primary`, `--accent --accent-bg --ok --error --problem`, the
 * typeface `--f-display`; and the block's own two colours, `--block` and `--block-dim`.
 */

/** a parameter of the block, at its place in the block's list (the order of its descriptor) */
export interface Param {
  name: string;
  value: number;
  min: number;
  max: number;
  /** 0: any value between the two */
  step: number;
  default: number;
  /** the value as the pedal writes it ("2.50 Hz", "1/4", "Loop") */
  text: string;
  /** a parameter that is a list: its names, the value counts them from `min` */
  options: string[];
  /** the value is a division of the beat now (the block's Sync is on) */
  synced: boolean;
}

export interface Block {
  /** the block's id (sdk/wvfx.h WVFX_ID) */
  id: number;
  name: string;
  /** false: bypassed */
  on: boolean;
}

export interface Host {
  /** the version of this interface the Studio has: an editor made for a later one is not run */
  readonly abi: number;
  /** the Studio's language: "en", "pt-BR", "es", "de", "it" */
  language(): string;
  block(): Block;
  /** the block's parameters now (a copy) */
  params(): Param[];
  /** beats a minute */
  tempo(): number;
  /** Set parameter `i`. The value is brought into the parameter's range and step, shown at once (the `params`
   *  listeners are told) and sent to the pedal; the parameter's `text` follows a moment later. */
  set(i: number, value: number): void;
  /** a gesture holds a control (true) or let it go (false): while it does the Studio does not read the block again */
  hold(on: boolean): void;
  /** told when the parameters change (from here, a knob of the pedal, a scene, another preset), the tempo, the
   *  block's name or state. Returns what stops it. */
  on(what: 'params', fn: (params: Param[]) => void): () => void;
  on(what: 'tempo', fn: (bpm: number) => void): () => void;
  on(what: 'block', fn: (block: Block) => void): () => void;
  /** The block as it runs (sdk/wvfx.h WVFX_STATUS): its first `size` bytes, about 20 times a second while this is
   *  asked; null when there is nothing to show (a block without one, no pedal, an older firmware, the block gone).
   *  Returns what stops it: the pedal is asked only while someone listens. */
  status(size: number, fn: (bytes: Uint8Array | null) => void): () => void;
}

export interface Editor {
  /** the version of this interface the editor was made for: 1 */
  abi: number;
  /** show the editor in `target`; the frame grows to its height */
  mount(target: HTMLElement, host: Host): void | Promise<void>;
}
