// The levels view (LevelsPanel.svelte): what each block of the chain does to the level, the pedal's own reading
// (its Levels screen, docs/levels.md; protocol 29, 0x1F00002E). The pedal measures for 1.5 s after each request,
// so the reading is asked for a few times a second while the view is open and not at all otherwise: closing the
// view, or the window, stops the measuring by itself. Read beside the other calls, like the meters (the backend
// answers null while the pedal is busy).

import { studio } from './store.svelte';
import type { Levels, LevelsCol, Param } from './types';

const POLL_MS = 250;
const STALE_MS = 2000;                   // no answer for this long: the reading shown is old
export const SMALL_DB = 0.5;             // a change under this is nothing to speak of (LEVELS_SMALL_DB)

/** a level or a change in tenths with the real minus, as the pedal writes it: "−12.3", "+4.1", "0.0" */
export function dbText(db: number, sign = false) {
  const t = Math.round(db * 10), a = Math.abs(t);
  return `${t < 0 ? '−' : sign && t > 0 ? '+' : ''}${Math.floor(a / 10)}.${a % 10}`;
}

/** under SMALL_DB as its number rounds: "+0.5" has a bar */
export const small = (db: number) => Math.abs(db) < SMALL_DB - 0.05;

/** the parameter that sets a block's level: the first one with one of these names, in this order (the pedal's
 *  Levels screen picks its knob 1 the same way) */
export function levelKnob(params: Param[]): Param | null {
  for (const name of ['volume', 'level', 'output', 'master']) {
    const p = params.find((x) => x.name.trim().toLowerCase() === name);
    if (p) return p;
  }
  return null;
}

/** the preset's volume in dB: 50 = as it is */
export const volumeDb = (vol: number) => (vol > 0 ? 20 * Math.log10(vol / 50) : null);

class LevelsState {
  open = $state(false);
  data = $state<Levels | null>(null);
  stale = $state(false);
  private timer: ReturnType<typeof setTimeout> | null = null;
  private answered = 0;

  show(on: boolean) {
    if (on === this.open) return;
    this.open = on;
    if (on) this.start();
    else this.stop();
  }

  private start() {
    if (this.timer) return;
    this.answered = Date.now();
    const tick = async () => {
      if (studio.screen !== 'grid') {
        this.answered = Date.now();     // another screen shows: nothing is asked, the pedal stops measuring
      } else if (studio.online && studio.canLevels) {
        try {
          const l = await studio.direct((b) => b.levels());
          if (l) {
            this.data = l;
            this.answered = Date.now();
          }
        } catch { /* the pedal away: the link's own status says so */ }
      }
      this.stale = Date.now() - this.answered > STALE_MS;
      if (this.timer) this.timer = setTimeout(tick, POLL_MS);
    };
    this.timer = setTimeout(tick, 0);
  }

  private stop() {
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
    this.data = null;
    this.stale = false;
  }

  /** the reading is of the preset on screen (another one loaded: the columns of before are not drawn over it) */
  get current(): Levels | null {
    const l = this.data, r = studio.rig;
    return l && r && l.loads === r.loads ? l : null;
  }

  /** 0 nothing played yet, 1 live, 2 held (also while the pedal does not answer) */
  get state(): number {
    const l = this.current;
    return !l ? 0 : l.state === 1 && this.stale ? 2 : l.state;
  }
}

export const levels = new LevelsState();
export type { LevelsCol };

// the browser demonstration's pictures: ?levels opens the view (lib/demo.ts levels() reads its value)
if (typeof location !== 'undefined' && new URLSearchParams(location.search).has('levels')) levels.show(true);
