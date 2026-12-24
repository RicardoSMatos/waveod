// How far a knob goes under the mouse. A parameter whose range spans several decades (a reverb's Time, 0.1 to 100 s; a
// filter's 200 to 20000 Hz) moves in proportion to where it is, or a notch at the low end would be a whole second.
// No imports but types, so tests/knobmove_ts.mjs runs it under Node.

import type { Param } from './types';

/** pixels of a drag over the whole range (Shift: five times as many) */
const TRAVEL = 180;

const unitOf = (p: Param) => (p.step > 0 ? p.step : (p.max - p.min) / 100);

/** the range spans decades and has steps enough for them */
export function wide(p: Param): boolean {
  return !p.options.length && p.min > 0 && p.max / p.min >= 50 && (p.max - p.min) / unitOf(p) > 200;
}

/** where a drag of `dy` pixels up takes it from `start` */
export function dragged(p: Param, start: number, dy: number, fine: boolean): number {
  if (p.options.length) return start + Math.round(dy / 14);
  const turn = dy / (fine ? TRAVEL * 5 : TRAVEL);
  return wide(p) ? start * Math.pow(p.max / p.min, turn) : start + turn * (p.max - p.min);
}

/** 1, 2 or 5 times a power of ten, the nearest to x */
function round125(x: number): number {
  const mag = Math.pow(10, Math.floor(Math.log10(x))), m = x / mag;
  return (m < 1.5 ? 1 : m < 3.5 ? 2 : m < 7.5 ? 5 : 10) * mag;
}

/** one notch of the wheel up (dir 1) or down (-1): a step, or a hundredth of the range when the steps are tiny; over
 *  decades about 4 % of the value, onto round numbers. fine (Shift): always a step */
export function notched(p: Param, v: number, dir: number, fine: boolean): number {
  const unit = p.options.length ? 1 : unitOf(p);
  if (fine || p.options.length) return v + dir * unit;
  if (!wide(p)) return v + dir * ((p.max - p.min) / unit > 200 ? (p.max - p.min) / 100 : unit);
  const s = Math.max(1, Math.round(round125(Math.max(v, p.min) * 0.04) / unit)) * unit;
  const next = dir > 0 ? (Math.floor(v / s + 1e-6) + 1) * s : (Math.ceil(v / s - 1e-6) - 1) * s;
  return Math.abs(next - v) < unit * 0.75 ? v + dir * s : next;      // never less than a step
}
