// waveod Studio's knobs under the mouse (studio/ui/src/lib/knobmove.ts).
//
//     node tests/knobmove_ts.mjs            (Node 23.6 or later: it runs the TypeScript as it is)

import { dragged, notched, wide } from '../studio/ui/src/lib/knobmove.ts';
import { stepped } from '../studio/ui/src/lib/format.ts';

let failed = 0, passed = 0;
function check(ok, what) {
  if (ok) passed++;
  else { failed++; console.log(`FAIL: ${what}`); }
}
const P = (min, max, step, options = []) => ({ min, max, step, options });
const near = (a, b) => Math.abs(a - b) < 1e-6;
const notch = (p, v, dir, fine = false) => stepped(p, notched(p, v, dir, fine));

const TIME = P(0.1, 100, 0.01), HICUT = P(200, 20000, 10), LOWCUT = P(20, 2000, 1), DELAY = P(1, 4000, 1);
const PERCENT = P(0, 100, 1), PREDELAY = P(0, 1000, 1), LEVEL = P(-60, 20, 0.5), LIST = P(0, 49, 1, ['a', 'b']);

// a reverb's Time (issue #38): fine at the low end, still quick at the top
check(near(notch(TIME, 3.2, 1), 3.3) && near(notch(TIME, 3.2, -1), 3.1), 'Time 3.2 s: a notch is 0.1 s');
check(near(notch(TIME, 3.25, 1), 3.3) && near(notch(TIME, 3.25, -1), 3.2), 'Time 3.25 s: onto the tenths');
check(near(notch(TIME, 0.5, 1), 0.52) && near(notch(TIME, 0.1, 1), 0.11), 'Time below a second: hundredths');
check(near(notch(TIME, 50, 1), 52), 'Time 50 s: 2 s');
check(near(notch(TIME, 3.2, 1, true), 3.21), 'Shift: a step');
check(near(notch(HICUT, 1000, 1), 1050) && near(notch(HICUT, 200, 1), 210), 'High Cut: 50 Hz at 1 kHz, 10 at 200');

// every notch moves it, up to the top and back to the bottom
for (const [name, p] of Object.entries({ TIME, HICUT, LOWCUT, DELAY })) {
  check(wide(p), `${name}: over decades`);
  let v = p.min, n = 0;
  for (; v < p.max && n < 1000; n++) { const w = notch(p, v, 1); if (!(w > v)) break; v = w; }
  check(v === p.max && n < 250, `${name}: up to the top in ${n} notches (${v})`);
  for (n = 0; v > p.min && n < 1000; n++) { const w = notch(p, v, -1); if (!(w < v)) break; v = w; }
  check(v === p.min && n < 250, `${name}: down to the bottom in ${n} notches (${v})`);
  check(near(dragged(p, p.min, 180, false), p.max) && near(dragged(p, p.max, -180, false), p.min),
        `${name}: a drag covers the range`);
}
const px = dragged(TIME, 3, 1, false) - 3;
check(px > 0.05 && px < 0.2, `Time 3 s: a pixel is ${px.toFixed(2)} s`);

// the others as they were
check(!wide(PERCENT) && !wide(PREDELAY) && !wide(LEVEL) && !wide(LIST), 'percentages, levels, lists: even steps');
check(notch(PERCENT, 50, 1) === 51 && notch(PREDELAY, 100, 1) === 110 && notch(LEVEL, 0, -1) === -0.5, 'their notches');
check(dragged(PERCENT, 50, 18, false) === 60 && dragged(PERCENT, 50, 90, true) === 60, 'their drags');
check(dragged(LIST, 3, 28, false) === 5 && notch(LIST, 3, 1) === 4, 'a list: one option at a time');

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
