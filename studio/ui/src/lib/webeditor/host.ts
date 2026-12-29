/**
 * A block's own editor that is a page's code (a manifest of kind "web": lib/editors.ts; docs/blocks.md, "Editors for
 * the Studio"), run by the Studio: the code goes into a frame of its own (frame.html: scripts only, an origin of its
 * own, no network) and this file is the Studio's end of the one thing that crosses, a message port.
 *
 * The editor may be anyone's, so nothing that comes over the port is trusted: a message is a kind and a few numbers,
 * each checked here, and what they can do is what the knobs of the block the editor belongs to can do.
 *
 * The interface the editor sees is the frame's (`host`, version 1); the messages between the frame and this file
 * are the Studio's own and may change with it. (Nothing is imported here and the types are only erased: Node runs
 * this file as it is, tests/webframe.mjs.)
 */
export const HOST_ABI = 1;
const ANSWER_MS = 8000;         // the frame has this long to show the editor
/** what a frame says went wrong: a text, cut short, or nothing (not everything a frame can send turns into a text) */
const said = (v: unknown) => (typeof v === 'string' ? v.slice(0, 400) : '');

/** a parameter as the editor gets it, at its place in the block's list */
export interface WebParam {
  name: string;
  value: number;
  min: number;
  max: number;
  step: number;
  default: number;
  text: string;
  options: string[];
  synced: boolean;
}
export interface WebBlock { id: number; name: string; on: boolean }
export interface WebFont { family: string; weight: string; style: string; data: ArrayBuffer }
/** what the frame is told about the block and the Studio's look */
export interface WebView {
  params: WebParam[];
  tempo: number;
  block: WebBlock;
  lang: string;
  vars: Record<string, string>;
  scheme: 'dark' | 'light';
}

/** what the Studio does for the frame */
export interface WebIo {
  set(i: number, value: number): void;
  held(on: boolean): void;
  /** the editor reads the block as it runs: up to `size` bytes, asked again a few times a second while it does */
  want(size: number): void;
  sized(height: number): void;
  ready(): void;
  /** the editor is for a later version of the interface */
  refused(): void;
  stopped(why: string): void;
  close(): void;
}

export class WebFrame {
  private port: MessagePort | null = null;
  private timer: ReturnType<typeof setTimeout> | null = null;
  private up = false;
  private acked = 0;            // the frame's last set that got here (the frame numbers them)
  private code: string;
  private view: () => WebView;
  private fonts: WebFont[];
  private io: WebIo;

  /** `frame`: an iframe showing frame.html, loaded */
  constructor(frame: { contentWindow: Pick<Window, 'postMessage'> | null }, code: string, view: () => WebView, fonts: WebFont[], io: WebIo) {
    this.code = code;
    this.view = view;
    this.fonts = fonts;
    this.io = io;
    const ch = new MessageChannel();
    this.port = ch.port1;
    ch.port1.onmessage = (e) => this.on(e.data);
    frame.contentWindow?.postMessage({ waveod: 'editor' }, '*', [ch.port2]);
    this.timer = setTimeout(() => this.io.stopped('no answer'), ANSWER_MS);
  }

  private post(m: unknown) { this.port?.postMessage(m); }
  private settled() {
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
  }

  private on(m: unknown) {
    if (!this.port || typeof m !== 'object' || m === null) return;
    const d = m as Record<string, unknown>;
    switch (d.t) {
      case 'hello':
        this.post({ t: 'load', code: this.code, fonts: this.fonts, ...this.view() });
        break;
      case 'ready':
        this.settled();
        this.up = true;
        if (typeof d.height === 'number') this.size(d.height);
        this.io.ready();
        break;
      case 'refused':
        this.settled();
        this.io.refused();
        break;
      case 'failed':
        this.settled();
        this.io.stopped(said(d.why));
        break;
      case 'set':
        if (this.up && Number.isInteger(d.i) && typeof d.value === 'number' && Number.isFinite(d.value)) {
          if (Number.isInteger(d.n) && (d.n as number) > this.acked) this.acked = d.n as number;
          this.io.set(d.i as number, d.value);
        }
        break;
      case 'held':
        if (this.up) this.io.held(d.on === true);
        break;
      case 'want':
        if (this.up && Number.isInteger(d.size) && (d.size as number) > 0 && (d.size as number) <= 4096) this.io.want(d.size as number);
        break;
      case 'size':
        if (typeof d.height === 'number') this.size(d.height);
        break;
      case 'key':
        if (d.key === 'Escape') this.io.close();
        break;
      case 'error':
        console.warn('[block editor]', said(d.why));
        break;
    }
  }
  private size(h: number) {
    if (Number.isFinite(h) && h >= 0 && h <= 20000) this.io.sized(Math.ceil(h));
  }

  /** the block's parameters changed (from here, a knob, the pedal) */
  params(p: WebParam[]) { if (this.up) this.post({ t: 'params', params: p, ack: this.acked }); }
  tempo(bpm: number) { if (this.up) this.post({ t: 'tempo', tempo: bpm }); }
  /** the block's name or state, or the Studio's look */
  look(v: WebView) { if (this.up) this.post({ t: 'block', block: v.block, vars: v.vars, scheme: v.scheme }); }
  /** the block as it runs, as last read from the pedal (null: nothing to show) */
  status(bytes: Uint8Array | null) { if (this.up) this.post({ t: 'status', bytes: bytes ? bytes.slice() : null }); }

  destroy() {
    this.settled();
    this.port?.close();
    this.port = null;
    this.up = false;
  }
}

// ---------------------------------------------------------------- the Studio's look, for the frame

let names: string[] | null = null;

/** the theme's roles (app.css: the custom properties of the page's root), as the page has them now */
export function themeVars(): Record<string, string> {
  if (!names) {
    const found = new Set<string>();
    for (const sheet of Array.from(document.styleSheets)) {
      let rules: CSSRuleList;
      try { rules = sheet.cssRules; } catch { continue; }
      for (const r of Array.from(rules)) {
        if (!(r instanceof CSSStyleRule) || !/^(:root|html)\b/.test(r.selectorText)) continue;
        for (const n of Array.from(r.style)) if (n.startsWith('--')) found.add(n);
      }
    }
    names = [...found];
  }
  const cs = getComputedStyle(document.documentElement), vars: Record<string, string> = {};
  for (const n of names) {
    const v = cs.getPropertyValue(n).trim();
    if (v) vars[n] = v;
  }
  return vars;
}

let fonts: Promise<WebFont[]> | null = null;

/** the Studio's typeface (app.css's @font-face rules), its files read once: the frame loads nothing itself */
export function themeFonts(): Promise<WebFont[]> {
  fonts ??= (async () => {
    const out: WebFont[] = [];
    for (const sheet of Array.from(document.styleSheets)) {
      let rules: CSSRuleList;
      try { rules = sheet.cssRules; } catch { continue; }
      for (const r of Array.from(rules)) {
        if (!(r instanceof CSSFontFaceRule)) continue;
        const url = /url\(\s*["']?([^"')]+)["']?\s*\)/.exec(r.style.getPropertyValue('src'))?.[1];
        const family = r.style.getPropertyValue('font-family').trim().replace(/^["']|["']$/g, '');
        if (!url || !family) continue;
        try {
          const res = await fetch(new URL(url, sheet.href ?? document.baseURI));
          if (!res.ok) continue;
          out.push({ family, weight: r.style.getPropertyValue('font-weight').trim() || 'normal',
                     style: r.style.getPropertyValue('font-style').trim() || 'normal', data: await res.arrayBuffer() });
        } catch { /* the frame falls back to the system's letters */ }
      }
    }
    return out;
  })();
  return fonts;
}
