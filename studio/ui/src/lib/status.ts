/**
 * What a block shows of itself as it runs (protocol 32, 0x1F00002F: src/editor/wv_status_msgs.c), read from the pedal
 * for the block's own editor (lib/wvui.ts: the table's `status`, which on the pedal asks the block itself).
 *
 * Nothing is asked of the pedal until the editor asks, and only while it keeps asking: an editor that draws its
 * block's settings alone never does, and one that draws the block on one of its views only (Poly Synth's Play) stops
 * when another shows. While it asks, the pedal is asked at the editor's own pace (its `live`, 20 times a second),
 * beside the other calls like the meters: the backend answers null while the pedal is busy with another, and the
 * bytes of before stay (a block that keeps a history, Studio Comp and Gate SC, gives the last 371 ms each time, so
 * a missed turn loses nothing). The bytes are the block's only when the answer says so: the same block in the slot
 * and the same preset loaded as the page shows.
 */
import { studio } from './store.svelte';
import type { Block } from './types';

const POLL_MS = 50;
const ASKING_MS = 500;        // the editor has not asked for this long: the pedal is no longer asked
const STALE_MS = 1000;        // no answer for this long: the bytes are old, the editor is told there are none

export class BlockStatusReader {
  private data: Uint8Array | null = null;
  private at = 0;             // when the pedal last answered
  private want = 0;           // the most bytes the editor asked for
  private asked = 0;          // when it last asked
  private timer: ReturnType<typeof setTimeout> | null = null;

  /** `block`: the block the editor shows, as the page has it now */
  constructor(private block: () => Block | null) {}

  /** the editor asks (Host.status): what was last read, null = none */
  read = (size: number): Uint8Array | null => {
    const now = Date.now();
    this.want = Math.max(this.want, size);
    this.asked = now;
    return this.data && now - this.at <= STALE_MS ? this.data : null;
  };

  start() {
    if (this.timer) return;
    const tick = async () => {
      const blk = this.block();
      if (blk && this.want > 0 && Date.now() - this.asked < ASKING_MS && studio.online && studio.canStatus) {
        try {
          const s = await studio.direct((b) => b.blockStatus(blk.slot, this.want));
          if (s) {
            const mine = s.slot === blk.slot && s.id >>> 0 === blk.id >>> 0 && s.loads === studio.rig?.loads;
            this.data = mine && s.data.length ? Uint8Array.from(s.data) : null;
            this.at = Date.now();
          }
        } catch { /* the pedal away: the link's own status says so */ }
      }
      if (this.timer) this.timer = setTimeout(tick, POLL_MS);
    };
    this.timer = setTimeout(tick, 0);
  }

  stop() {
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
    this.data = null;
  }
}
