// @ts-check
/**
 * Pattern Tremolo's pattern as the block computes it: src/blocks/pattern_tremolo.h in JavaScript, sum for sum, for
 * the editor's drawing (the bars' places with Swing, the line of the gain over one time around) and the block's
 * status. tools/check_pattern_tremolo_web.py holds the two together: the header's own gains against gainAt().
 *
 * Depends on nothing.
 */

export const MAX_STEPS = 8;
/** the block's parameters, in its descriptor's order */
export const P = Object.freeze({
  RATE: 0, SYNC: 1, SWING: 2, DEPTH: 3, SMOOTH: 4, OUTPUT: 5, STEPS: 6, PINGPONG: 7, RETRIGGER: 8, DUTY: 9, ORDER: 10,
  LEVEL1: 11, PATTERN1: 19, COUNT: 27,
});
/** the pulses of a step's pattern (0: Hold) */
export const PULSES = Object.freeze([0, 1, 2, 3, 4, 6, 8, 12, 16]);

const BEATS = [4, 2, 3, 4 / 3, 1, 1.5, 2 / 3, 0.5, 0.75, 1 / 3, 0.25];     // a step in beats, by the Rate's division
const RATE = 44100, DECLICK = 64, SWING_MAX = 0.5, STATUS = 2;

/** @param {number} x @param {number} lo @param {number} hi */
const clamp = (x, lo, hi) => (!(x >= lo) ? lo : x > hi ? hi : x);
/** a knob that counts, 0..n-1 @param {number} v @param {number} n */
const option = (v, n) => Math.trunc(clamp(v, 0, n - 1) + 0.5);

/** the steps played, 1..8 @param {number} knob */
export const stepsOf = (knob) => 1 + option(knob - 1, MAX_STEPS);
/** the pulses of a step, for its Pattern knob @param {number} knob */
export const pulsesOf = (knob) => PULSES[option(knob, PULSES.length)];
/** what a pattern is called @param {number} pulses */
export const patternName = (pulses) => (pulses ? `${pulses}x` : 'Hold');

/** @param {number} rate @param {boolean} sync @param {number} beatMs */
function stepSeconds(rate, sync, beatMs) {
  if (!sync) return 1 / clamp(rate, 0.1, 10);
  const s = 0.001 * (beatMs & 0xffff) * BEATS[option(rate, BEATS.length)];
  return s > 0.001 ? s : 0.001;
}
/** a step's top, for its level (%) and the Depth (0..1) @param {number} level @param {number} depth */
export function gainOf(level, depth) {
  const l = clamp(level, 0, 100);
  return l >= 100 ? 1 : 1 - depth * (1 - 0.01 * l);
}
/** where slot i starts, in steps @param {number} i @param {number} slots @param {number} swing */
const start = (i, slots, swing) => i + ((i & 1) && i < slots ? swing : 0);
/** the slot that plays at t @param {number} t @param {number} slots @param {number} swing */
export function stepAt(t, slots, swing) {
  let k = Math.trunc(t);
  if (k >= slots) k = slots - 1;
  return (k & 1) && t - k < swing ? k - 1 : k;
}
/** @param {number} pulses @param {number} duty @param {number} len @param {number} slots @param {number} swing @param {number} frame */
function stretch(pulses, duty, len, slots, swing, frame) {
  if (pulses <= 0) return slots >= 2 ? 1 - swing : 1;
  const s = (len * (duty < 0.5 ? duty : 1 - duty)) / pulses;
  return s > 2 * frame ? s - frame : s;
}
/** @param {number} smooth @param {number} stretched @param {number} declick */
function fade(smooth, stretched, declick) {
  const f = clamp(smooth, 0, 100) * 0.01 * stretched;
  return f < declick ? (declick < stretched ? declick : stretched) : f;
}
/** @param {number} u */
const shape = (u) => u * u * (3 - 2 * u);
/** @param {number} count @param {number} side @param {boolean} pingpong */
const own = (count, side, pingpong) => !pingpong || (count & 1) === side;
/** @param {number} top @param {number} floor @param {number} step @param {number} pulses @param {number} side @param {boolean} pingpong */
function stepEnd(top, floor, step, pulses, side, pingpong) {
  if (pulses <= 0) return own(step, side, pingpong) ? top : 1;
  return own(pulses - 1, side, pingpong) ? floor : 1;
}
/** one side's gain at x (0..1) of a step that plays in a slot
 * @param {number} top @param {number} floor @param {number} step @param {number} pulses @param {number} duty
 * @param {number} fd @param {number} before @param {number} x @param {number} side @param {boolean} pingpong */
function stepGain(top, floor, step, pulses, duty, fd, before, x, side, pingpong) {
  if (pulses <= 0) {
    const to = own(step, side, pingpong) ? top : 1, u = x / fd;
    return u >= 1 ? to : before + (to - before) * shape(u < 0 ? 0 : u);
  }
  const f = (x < 0 ? 0 : x) * pulses;
  let p = Math.trunc(f);
  if (p >= pulses) p = pulses - 1;
  const inside = f - p, fp = fd * pulses;
  const mine = own(p, side, pingpong);
  const a = mine ? top : 1, b = mine ? floor : 1;
  if (inside < duty) {
    const from = p ? (own(p - 1, side, pingpong) ? floor : 1) : before, u = inside / fp;
    return u >= 1 ? a : from + (a - from) * shape(u);
  }
  const u = (inside - duty) / fp;
  return u >= 1 ? b : a + (b - a) * shape(u);
}

/**
 * The pattern for the block's knobs (`k`, by P) at a tempo: the steps played in their order, as the pedal's editor
 * draws them (src/ui/editors/pattern_tremolo_editor.c: compute()).
 * @param {ArrayLike<number>} k @param {number} bpm
 */
export function model(k, bpm) {
  const steps = stepsOf(k[P.STEPS]), swing = clamp(k[P.SWING], 0, 100) * (0.01 * SWING_MAX);
  const duty = clamp(k[P.DUTY], 10, 90) * 0.01, depth = clamp(k[P.DEPTH], 0, 100) * 0.01, floor = 1 - depth;
  const frames = stepSeconds(k[P.RATE], k[P.SYNC] >= 0.5, Math.trunc(60000 / (bpm > 0 ? bpm : 120))) * RATE;
  /** @type {number[]} */ const n = [], top = [], len = [], fd = [], at = [];
  for (let i = 0; i < steps; i++) {
    n[i] = pulsesOf(k[P.PATTERN1 + i]);
    top[i] = gainOf(k[P.LEVEL1 + i], depth);
    at[i] = start(i, steps, swing);
    len[i] = start(i + 1, steps, swing) - at[i];
    fd[i] = fade(k[P.SMOOTH], stretch(n[i], duty, len[i], steps, swing, 1 / frames), DECLICK / frames);
  }
  at[steps] = steps;
  return { steps, swing, duty, depth, floor, n, top, len, fade: fd, at };
}

/** the gain (0..1) at t steps into the pattern, 0 <= t < steps @param {ReturnType<typeof model>} m @param {number} t */
export function gainAt(m, t) {
  const i = stepAt(t, m.steps, m.swing), b = i ? i - 1 : m.steps - 1;
  return stepGain(m.top[i], m.floor, i, m.n[i], m.duty, m.fade[i] / m.len[i],
                  stepEnd(m.top[b], m.floor, b, m.n[b], 0, false), (t - m.at[i]) / m.len[i], 0, false);
}

/** The block's status (struct pattern_tremolo_status): where the pattern is, null when the bytes are not it.
 * @param {Uint8Array | null} b */
export function readStatus(b) {
  if (!b || b.length < 10 || b[0] !== STATUS) return null;
  return {
    step: b[1], steps: b[2], running: b[3] !== 0,
    restarts: (b[4] | (b[5] << 8) | (b[6] << 16) | (b[7] << 24)) >>> 0,
    pulse: b[8], pulses: b[9],
  };
}
