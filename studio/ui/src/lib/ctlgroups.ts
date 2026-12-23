// A key's press groups and where they come from, as the pedal's model/control.c plays and edits them (layer,
// in_group, control_source, control_set_source, control_group_take, control_own_group, control_keep_out,
// control_moment_ok, control_holds) and its key screen sorts them into rows (ui/screens/scr_controls.c collect,
// in_row). No imports but types, so tests/ctlgroups_ts.mjs runs it under Node against the C tests' cases.
//
// A group: a key's links in a mode that play together, a FREE key's press (and while held) links or its long press
// ones; an ALTERNATE key's first or second function (press links only). A preset plays its own group when it has
// any link in it, else the global table's; a NOTHING link alone makes it play nothing (the source: 'preset',
// 'global', 'nothing').

import type { CtlLink, CtlTable } from './types';

// fw/preset_format.h (as lib/controls.ts)
const ALL = 7;
const PRESS = 0, HOLD = 1, MOMENT = 2;
const FN = 1, BLOCK = 2, PARAM = 3, MIDI = 5, NOTHING = 6, MOD_TRIG = 7;
const CF_PC = 2, CF_ALT = 4, CB_TOGGLE = 2;
const KEYS = 6, TOE = 11, EXP1A = 12, EXP2 = 14, MOD1 = 15, EXT1 = 19, EXT2 = 20, MIDI_KEY = 0x80;
const PRESET = 1, SCENE = 4;
const KM_SET = (mode: number) => mode << 4;
export const CONTROL_MAX = 48;

export type Source = 'global' | 'preset' | 'nothing';

const isPedal = (key: number) => key >= EXP1A && key <= EXP2;
const isMod = (key: number) => key >= MOD1 && key < MOD1 + 4;
const isExt = (key: number) => key === EXT1 || key === EXT2;
const isMidi = (key: number) => key >= MIDI_KEY;
/** a pedal, a MIDI CC or a modulator: a position, not a press (CK_SWEEPS) */
const sweeps = (key: number) => isPedal(key) || isMidi(key) || isMod(key);

/** the modes a key's links are edited in: one footswitch mode, or every mode (the toe switch and after) */
export const keyModes = (key: number, mode: number) => (key >= TOE ? ALL : mode);
/** a key with a long press (a Hold row): the footswitches, the pairs, the preset's key, the external footswitches */
export const hasHold = (key: number) => key < TOE || isExt(key);

function keymode(t: CtlTable, key: number, mode: number, isGlobal: boolean): number {
  if (key < 0 || key >= KEYS) return 0;
  const m = t.keymode?.[key] ?? 0;
  if (!isGlobal && !(m & KM_SET(mode))) return -1;
  return m & mode ? 1 : 0;
}

/** the key is ALTERNATE in `mode` as table t plays (glob: the global table; null when t is it) */
export function alternated(t: CtlTable, glob: CtlTable | null, key: number, mode: number): boolean {
  const v = keymode(t, key, mode, !glob);
  return (v < 0 ? (glob ? keymode(glob, key, mode, true) : 0) : v) === 1;
}

/** what a key's links play as: 0 a FREE key's, 1 / 2 an ALTERNATE key's first / second function, -1 none (a FREE
 *  key's second function) */
export function layer(t: CtlTable, glob: CtlTable | null, key: number, mode: number, alt: boolean): number {
  if (!alternated(t, glob, key, mode)) return alt ? -1 : 0;
  return alt ? 2 : 1;
}

export function inGroup(l: CtlLink, key: number, modes: number, hold: boolean, lay: number): boolean {
  if (lay < 0 || l.key !== key || !(l.modes & modes) || !!(l.flags & CF_ALT) !== (lay === 2)) return false;
  if (lay) return !hold && l.when === PRESS;
  return hold ? l.when === HOLD : l.when !== HOLD;
}

/** a group: key in `modes`, its press or long press links, its first or second function */
export interface Group { key: number; modes: number; hold: boolean; alt: boolean }

/** table indexes of a group's links in t (as the preset `p` plays the key: p + glob decide its layer) */
export function groupIn(t: CtlTable, p: CtlTable, glob: CtlTable | null, g: Group): number[] {
  const lay = layer(p, glob, g.key, g.modes, g.alt);
  const out: number[] = [];
  t.links.forEach((l, i) => { if (inGroup(l, g.key, g.modes, g.hold, lay)) out.push(i); });
  return out;
}

/** where a preset's group comes from (control_source) */
export function source(p: CtlTable, glob: CtlTable | null, g: Group): Source {
  const own = groupIn(p, p, glob, g);
  if (!own.length) return 'global';
  return own.some((i) => p.links[i].action !== NOTHING) ? 'preset' : 'nothing';
}

/** the preset plays the global table's links for the group, and there are some (control_from_global) */
export const fromGlobal = (p: CtlTable, glob: CtlTable | null, g: Group) =>
  !!glob && !groupIn(p, p, glob, g).length && groupIn(glob, p, glob, g).length > 0;

const add = (t: CtlTable, l: CtlLink) => { t.links.push(l); };

/** the group's links out of the preset (control_group_take): a link of other modes too only loses these; the real
 *  ones taken (their modes cut to the group's), NOTHING links not; nothingOnly: only the NOTHING links */
export function takeGroup(p: CtlTable, glob: CtlTable | null, g: Group, nothingOnly = false): CtlLink[] {
  const lay = layer(p, glob, g.key, g.modes, g.alt);
  const out: CtlLink[] = [];
  for (let i = 0; i < p.links.length;) {
    const l = p.links[i];
    if (!inGroup(l, g.key, g.modes, g.hold, lay) || (nothingOnly && l.action !== NOTHING)) { i++; continue; }
    if (l.action !== NOTHING) out.push({ ...l, modes: l.modes & g.modes });
    if (l.modes & ~g.modes) { l.modes &= ~g.modes; i++; }
    else p.links.splice(i, 1);
  }
  return out;
}

const globalCount = (p: CtlTable, glob: CtlTable | null, g: Group) => (glob ? groupIn(glob, p, glob, g).length : 0);

/** the global links of the group copied into the preset as links of its modes alone (copy_global) */
function copyGlobal(p: CtlTable, glob: CtlTable | null, g: Group) {
  if (!glob) return;
  for (const i of groupIn(glob, p, glob, g)) add(p, { ...glob.links[i], modes: g.modes });
}

/** the preset made to have the group: the global links copied in when it plays the global ones (control_own_group);
 *  false: no room for them and one more */
export function ownGroup(p: CtlTable, glob: CtlTable | null, g: Group): boolean {
  if (groupIn(p, p, glob, g).length) return true;
  if (p.links.length + globalCount(p, glob, g) + 1 > CONTROL_MAX) return false;
  copyGlobal(p, glob, g);
  return true;
}

/** the group given another source (control_set_source). kept: the links the group had in the preset before it was
 *  turned away (brought back by 'preset' instead of the global ones), replaced by what it has now when it leaves
 *  'preset'. -1: no room (nothing changed); 1: 'preset' with nothing to make it of; 0: done */
export function setSource(p: CtlTable, glob: CtlTable | null, g: Group, to: Source, kept: CtlLink[]): { r: -1 | 0 | 1; kept: CtlLink[] } {
  const from = source(p, glob, g);
  if (from === to) return { r: 0, kept };
  const back = to === 'preset' ? kept.length : 0;
  const incoming = to === 'nothing' ? 1 : to !== 'preset' ? 0 : back || globalCount(p, glob, g);
  if (to === 'preset' && !incoming) return { r: 1, kept };
  const lay = layer(p, glob, g.key, g.modes, g.alt);
  const freed = p.links.filter((l) => inGroup(l, g.key, g.modes, g.hold, lay) && !(l.modes & ~g.modes)).length;
  if (p.links.length - freed + incoming > CONTROL_MAX) return { r: -1, kept };
  const taken = takeGroup(p, glob, g);
  let out = from === 'preset' ? taken : kept;
  if (to === 'nothing') {
    add(p, nothingLink(g, lay));
  } else if (to === 'preset' && back) {
    for (const l of kept) add(p, { ...l });
    out = [];
  } else if (to === 'preset') {
    copyGlobal(p, glob, g);
  }
  return { r: 0, kept: out };
}

const nothingLink = (g: Group, lay: number): CtlLink => ({
  key: g.key, modes: g.modes, when: g.hold ? HOLD : PRESS, action: NOTHING, slot: -1, arg: 0, curve: 0,
  flags: lay === 2 ? CF_ALT : 0, off: 0, on: 0,
});

/** a group that just lost its last link in the preset: a NOTHING link keeps the global ones out (control_keep_out);
 *  whether one was added */
export function keepOut(p: CtlTable, glob: CtlTable | null, g: Group): boolean {
  if (!fromGlobal(p, glob, g) || p.links.length >= CONTROL_MAX) return false;
  add(p, nothingLink(g, layer(p, glob, g.key, g.modes, g.alt)));
  return true;
}

/** a link that may act only while held (CW_MOMENT; "Right away" for a function, a scene, a program change):
 *  control_moment_ok. t: the table it is in (glob null when t is the global table) */
export function momentOk(t: CtlTable, glob: CtlTable | null, l: CtlLink): boolean {
  const key = l.key;
  if (l.when === HOLD || sweeps(key) || key === TOE) return false;
  if (l.action === BLOCK && l.arg === CB_TOGGLE) return false;    // it flips on the press
  if (key >= KEYS) return true;                       // a pair, the preset's key, an external footswitch
  if (l.flags & CF_ALT) return false;
  for (let m = PRESET; m <= SCENE; m <<= 1)
    if (l.modes & m && !alternated(t, glob, key, m)) return true;
  return false;
}

/** a momentary link holds something while the key is down (a block, a parameter, a MIDI CC, a modulator's gate);
 *  a function, a scene or a program change acts once on the way down (control_holds) */
export const holds = (l: CtlLink) =>
  l.action === BLOCK || l.action === PARAM || (l.action === MIDI && !(l.flags & CF_PC)) || l.action === MOD_TRIG;

// ---------------------------------------------------------------------- the key screen's rows (scr_controls.c)
export type RowKind = 'press' | 'hold' | 'second' | 'side_a' | 'side_b' | 'moves';
export interface Row extends Group { kind: RowKind }

/** the rows of key's screen in `mode` (t: the table edited, glob null when it is the global table) */
export function rowsOf(t: CtlTable, glob: CtlTable | null, key: number, mode: number): Row[] {
  const row = (k: number, kind: RowKind, hold = false, alt = false): Row => ({ key: k, modes: keyModes(k, mode), hold, alt, kind });
  if (isPedal(key) && key !== EXP2) return [row(EXP1A, 'side_a'), row(EXP1A + 1, 'side_b')];
  if (key === EXP2 || isMidi(key) || isMod(key)) return [row(key, 'moves')];
  if (key === TOE) return [row(key, 'press')];
  const alt = key < KEYS && alternated(t, glob, key, mode);
  return [row(key, 'press'), alt ? row(key, 'second', false, true) : row(key, 'hold', true)];
}

/** link l is shown in row w (in_row): its key, mode and function; a FREE key's press row has its press and while
 *  held links, its hold row the long press ones; an ALTERNATE key's rows every link of the function */
export function inRow(w: Row, l: CtlLink, alternate: boolean): boolean {
  if (l.key !== w.key || !(l.modes & w.modes)) return false;
  if (!!(l.flags & CF_ALT) !== w.alt) return false;
  if (alternate || !hasHold(w.key)) return true;
  return w.hold ? l.when === HOLD : l.when !== HOLD;
}

/** the reason a chip does nothing: '' none, 'second' (an ALTERNATE key's long press or while held link), 'gate' (a
 *  long press while Press holds an ADSR open) */
export type Off = '' | 'second' | 'gate';
export interface Item { idx: number; global: boolean; off: Off }

/** a row's chips: the edited table's links (a preset's NOTHING is no chip: the scope pill says it), then on a
 *  preset the global ones of a group it has no links in (collect). alternate: the screen's key is ALTERNATE; gate:
 *  its Press holds an ADSR's gate */
export function rowItems(t: CtlTable, glob: CtlTable | null, w: Row, alternate: boolean, gate: boolean): Item[] {
  const alt = alternate && w.key < KEYS;
  const out: Item[] = [];
  t.links.forEach((l, i) => {
    if (!inRow(w, l, alt) || (l.action === NOTHING && glob)) return;
    out.push({ idx: i, global: false, off: alt && l.when !== PRESS ? 'second' : gate && l.when === HOLD && !alt ? 'gate' : '' });
  });
  if (!glob || source(t, glob, w) !== 'global') return out;
  for (const i of groupIn(glob, t, glob, w)) out.push({ idx: i, global: true, off: gate && w.hold ? 'gate' : '' });
  return out;
}

/** a new link of row w that does nothing yet (the destination gives it one) */
export const newLinkOf = (w: Row): CtlLink => ({
  key: w.key, modes: w.modes, when: w.hold ? HOLD : PRESS, action: FN, slot: -1, arg: 0, curve: 0,
  flags: w.alt ? CF_ALT : 0, off: 0, on: 0,
});

export { MOMENT };
