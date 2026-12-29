// The Studio's Pattern Tremolo editor (studio/ui/editors/pattern-tremolo/src/pattern.js) against the block's header
// (ref.json from pattern_tremolo_ref.c): the same knobs, where the steps are, the gain over one time around, the
// header's numbers and a status.
// node tests/pattern_tremolo_web.mjs .../pattern.js REF.json (tools/check_pattern_tremolo_web.py does both)
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const [, , jsPath, refPath] = process.argv;
const W = await import(pathToFileURL(jsPath).href);
const ref = JSON.parse(readFileSync(refPath, 'utf8').replace(/^\uFEFF/, ''));

let fail = 0;
const check = (ok, what) => {
  if (!ok) fail++;
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`);
};

// the header's numbers
const mine = { MAX_STEPS: W.MAX_STEPS, ...W.P };
const off = Object.keys(ref.numbers).filter((n) => mine[n] !== ref.numbers[n]);
check(!off.length && Object.keys(W.P).length + 1 === Object.keys(ref.numbers).length,
      `the parameters' places and the steps (${Object.keys(ref.numbers).length} numbers)${off.length ? ': ' + off.join(', ') : ''}`);
check(JSON.stringify([...W.PULSES]) === JSON.stringify(ref.pulses), `the patterns' pulses: ${ref.pulses.join(' ')}`);
check(ref.pulses.every((n, i) => W.pulsesOf(i) === n) && W.pulsesOf(-3) === ref.pulses[0] && W.pulsesOf(99) === ref.pulses.at(-1),
      'a Pattern knob to its pulses, also out of its range');

// a status
const st = W.readStatus(new Uint8Array(ref.status.bytes)), s = ref.status;
check(!!st && st.step === s.step && st.steps === s.steps && st.running === (s.running !== 0) && st.restarts === s.restarts
      && st.pulse === s.pulse && st.pulses === s.pulses, `a status of ${s.bytes.length} bytes read as the pedal wrote it`);
check(W.readStatus(null) === null && W.readStatus(new Uint8Array(s.bytes.slice(0, 9))) === null
      && W.readStatus(new Uint8Array([s.bytes[0] + 1, ...s.bytes.slice(1)])) === null, 'no status, a short one, another version: none');

// the pattern
const LIMIT = 2e-4;                 // the header sums in 32 bits, this in 64: a fade of 64 frames is steep
let worst = 0, where = '', places = 0, slots = 0, tops = 0, points = 0;
ref.cases.forEach((c, n) => {
  const m = W.model(c.k, c.bpm);
  if (m.steps !== c.steps || c.n.some((x, i) => m.n[i] !== x)) return void (places += 1);
  for (let i = 0; i < c.steps; i++) {
    if (Math.abs(m.at[i] - c.at[i]) > 1e-6) places++;
    if (Math.abs(m.top[i] - c.top[i]) > 1e-6) tops++;
  }
  c.t.forEach((t, j) => {
    points++;
    if (W.stepAt(t, m.steps, m.swing) !== c.slot[j]) slots++;
    const d = Math.abs(W.gainAt(m, t) - c.gain[j]);
    if (d > worst) {
      worst = d;
      where = `case ${n}, t ${t} (steps ${c.steps}, pulses ${c.n.join(' ')})`;
    }
  });
});
check(!places && !tops, `${ref.cases.length} sets of knobs: the steps played, their pulses, their places with Swing, their tops`);
check(!slots, `the step that plays at each of ${points} points`);
check(worst < LIMIT, `the gain at those points: worst difference ${worst.toExponential(2)} (limit ${LIMIT})${worst < LIMIT ? '' : ' at ' + where}`);

console.log(fail ? `${fail} failed` : 'all match');
process.exit(fail ? 1 : 0);
