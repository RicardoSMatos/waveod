// the labels round a knob: apart, in order, near their own angle (studio/ui/src/lib/scenes.ts spread)
//
//     node tests/scenelabels_ts.mjs         (Node 23.6 or later: it runs the TypeScript as it is)

import { spread } from '../studio/ui/src/lib/scenes.ts';

let failed = 0, passed = 0;
function check(ok, what) {
  if (ok) passed++;
  else { failed++; console.log(`FAIL: ${what}`); }
}
const put = (a) => spread(a, 15, -135, 135);
const near = (a, b) => a.length === b.length && a.every((v, i) => Math.abs(v - b[i]) < 0.1);

check(near(put([]), []) && near(put([20]), [20]), 'none, one: as they are');
check(near(put([-100, 0, 90]), [-100, 0, 90]), 'far from each other: as they are');
check(near(put([0, 100, 0]), [-7.5, 100, 7.5]), 'two alike: either side of their tick, the third untouched');
check(near(put([-135, -135, -135]), [-135, -120, -105]), 'all at the bottom of the range: from its end on');
check(near(put([135, 130, 132]), [135, 105, 120]), 'near the top: back from its end');

// every set of three values: inside the range, apart, and in the order of the values
let ok = true;
for (let a = -135; a <= 135; a += 9) for (let b = -135; b <= 135; b += 9) for (let c = -135; c <= 135; c += 9) {
  const from = [a, b, c], to = put(from);
  for (let i = 0; i < 3; i++) {
    if (to[i] < -135.001 || to[i] > 135.001 || Math.abs(to[i] - from[i]) > 30.1) ok = false;
    for (let k = i + 1; k < 3; k++)
      if (Math.abs(to[i] - to[k]) < 14.9 || (from[i] !== from[k] && (from[i] < from[k]) !== (to[i] < to[k]))) ok = false;
  }
}
check(ok, 'any three values: in range, 15 degrees apart, in order, at most 30 from their own');

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
