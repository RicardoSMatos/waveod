// waveod Studio's control groups (studio/ui/src/lib/ctlgroups.ts) against the cases of tests/test_controls.c
// (test_source, test_own_group, test_moment_ok), which check the pedal's model/control.c: the same steps on tables
// built like the factory preset 01A's and the global table's, the same expectations.
//
//     node tests/ctlgroups_ts.mjs            (Node 23.6 or later: it runs the TypeScript as it is)

import * as G from '../studio/ui/src/lib/ctlgroups.ts';

const PRESET = 1, STOMP = 2, SCENE = 4, ALL = 7;
const PRESS = 0, HOLD = 1, MOMENT = 2;
const FN = 1, BLOCK = 2, SCENE_ACT = 4, MIDI = 5, NOTHING = 6, MOD_TRIG = 7, PARAM = 3;
const CF_PC = 2, CF_ALT = 4;
const A = 0, B = 1, C = 2, COMBO = 6, AGAIN = 10, TOE = 11, EXP1A = 12, EXP2 = 14, MOD1 = 15, EXT1 = 19, MIDI_KEY = 0x80;
const FSF_TAP = 8, FSF_TUNER = 7, FSF_PRESET_A = 13, FSF_PRESET_B = 14, FSF_PRESET_C = 15, FSF_EXP_AB = 20;

const L = (key, modes, when, action, arg = 0, extra = {}) =>
  ({ key, modes, when, action, slot: -1, arg, curve: 0, flags: 0, off: 0, on: 0, ...extra });
const table = (links) => ({ links, colour: [0, 0, 0, 0, 0, 0], label: ['', '', '', '', '', ''], keymode: [0, 0, 0, 0, 0, 0] });
const grp = (key, modes, hold = false, alt = false) => ({ key, modes, hold, alt });

let failed = 0, passed = 0;
function check(ok, what) {
  if (ok) passed++;
  else { failed++; console.log(`FAIL: ${what}`); }
}

// ------------------------------------------------------------ test_source
{
  const glob = table([
    L(A, PRESET, PRESS, FN, FSF_PRESET_A), L(A, PRESET, HOLD, FN, FSF_TUNER), L(B, PRESET, PRESS, FN, FSF_PRESET_B),
    L(C, PRESET, PRESS, FN, FSF_PRESET_C), L(TOE, ALL, PRESS, FN, FSF_EXP_AB),
  ]);
  const p = table([L(A, STOMP, PRESS, BLOCK, 0, { slot: 0 })]);
  const before = p.links.length;
  let kept = [];
  check(G.source(p, glob, grp(A, PRESET)) === 'global' && G.source(p, glob, grp(A, PRESET, true)) === 'global',
        "01A: preset mode's A from the global table, press and long press");
  check(G.source(p, glob, grp(A, STOMP)) === 'preset', "... stomp mode's A the preset's");

  let r = G.setSource(p, glob, grp(A, PRESET), 'preset', kept); kept = r.kept;
  check(r.r === 0 && p.links.length === before + 1 && p.links[before].action === FN && p.links[before].arg === FSF_PRESET_A &&
        p.links[before].modes === PRESET && G.source(p, glob, grp(A, PRESET)) === 'preset' &&
        G.source(p, glob, grp(A, PRESET, true)) === 'global', 'to the preset: the global press link copied, the long press still global');

  p.links.push(L(A, PRESET | SCENE, MOMENT, FN, FSF_TAP));
  r = G.setSource(p, glob, grp(A, PRESET), 'nothing', kept); kept = r.kept;
  check(r.r === 0 && kept.length === 2 && kept[0].arg === FSF_PRESET_A && kept[1].arg === FSF_TAP && kept[1].modes === PRESET &&
        p.links.length === before + 2 && p.links[before].arg === FSF_TAP && p.links[before].modes === SCENE &&
        p.links[before + 1].action === NOTHING && p.links[before + 1].when === PRESS &&
        G.source(p, glob, grp(A, PRESET)) === 'nothing', 'to nothing: its links kept aside, one NOTHING link');

  r = G.setSource(p, glob, grp(A, PRESET), 'preset', kept); kept = r.kept;
  check(r.r === 0 && kept.length === 0 && p.links.length === before + 3 && p.links[before + 1].arg === FSF_PRESET_A &&
        p.links[before + 2].arg === FSF_TAP && p.links[before + 2].when === MOMENT && G.source(p, glob, grp(A, PRESET)) === 'preset',
        'back to the preset: the kept links, not the global ones');
  r = G.setSource(p, glob, grp(A, PRESET), 'global', kept); kept = r.kept;
  check(r.r === 0 && kept.length === 2 && p.links.length === before + 1 && G.fromGlobal(p, glob, grp(A, PRESET)),
        'to the global table: kept aside again');
  kept = [];

  r = G.setSource(p, glob, grp(A, PRESET, true), 'nothing', kept); kept = r.kept;
  const last = p.links[p.links.length - 1];
  check(r.r === 0 && kept.length === 0 && last.action === NOTHING && last.when === HOLD &&
        G.source(p, glob, grp(A, PRESET, true)) === 'nothing' && G.source(p, glob, grp(A, PRESET)) === 'global',
        'the long press group to nothing: the press group stays global');
  r = G.setSource(p, glob, grp(A, PRESET, true), 'global', kept); kept = r.kept;
  check(r.r === 0 && p.links.length === before + 1, '... and back');

  check(G.source(p, glob, grp(COMBO + 1, PRESET)) === 'global' && G.setSource(p, glob, grp(COMBO + 1, PRESET), 'preset', kept).r === 1 &&
        p.links.length === before + 1, 'no global links and none kept: not the preset\'s');

  G.setSource(p, glob, grp(C, PRESET), 'preset', kept);
  p.links.pop();
  check(G.fromGlobal(p, glob, grp(C, PRESET)) && G.keepOut(p, glob, grp(C, PRESET)) &&
        G.source(p, glob, grp(C, PRESET)) === 'nothing' && !G.keepOut(p, glob, grp(C, PRESET)), "the group's last link removed: NOTHING, once");
  check(!G.keepOut(p, glob, grp(COMBO + 1, PRESET)) && G.source(p, glob, grp(COMBO + 1, PRESET)) === 'global',
        'no global links for the group: nothing to keep out');

  while (p.links.length < G.CONTROL_MAX) p.links.push(L(AGAIN, PRESET, PRESS, FN, FSF_TAP));
  check(G.setSource(p, glob, grp(B, PRESET), 'preset', []).r === -1 && G.setSource(p, glob, grp(B, PRESET), 'nothing', []).r === -1 &&
        p.links.length === G.CONTROL_MAX && G.source(p, glob, grp(B, PRESET)) === 'global', 'a full table: refused');
}

// ------------------------------------------------------------ test_own_group
{
  const glob = table([L(A, SCENE, PRESS, SCENE_ACT, 0), L(TOE, ALL, PRESS, FN, FSF_EXP_AB), L(B, SCENE, PRESS, SCENE_ACT, 1)]);
  const p = table([]);
  let before = p.links.length;
  check(G.fromGlobal(p, glob, grp(A, SCENE)), "01A: key A's scene comes from the global table");
  check(G.ownGroup(p, glob, grp(A, SCENE)) && p.links.length === before + 1 && p.links[before].action === SCENE_ACT &&
        p.links[before].modes === SCENE && !G.fromGlobal(p, glob, grp(A, SCENE)), 'the group copied into the preset, scene mode only');
  p.links.push(L(A, SCENE, MOMENT, MOD_TRIG, 0));
  check(G.ownGroup(p, glob, grp(A, SCENE)) && p.links.length === before + 2, "the preset's own group: nothing copied");
  before = p.links.length;
  check(G.fromGlobal(p, glob, grp(TOE, ALL)) && G.ownGroup(p, glob, grp(TOE, ALL)) && p.links.length === before + 1 &&
        p.links[before].modes === ALL && p.links[before].arg === FSF_EXP_AB, "the toe switch's EXP A/B copied for every mode");
  while (p.links.length < G.CONTROL_MAX - 1) p.links.push(L(AGAIN, PRESET, PRESS, FN, FSF_TAP));
  check(G.fromGlobal(p, glob, grp(B, SCENE)) && !G.ownGroup(p, glob, grp(B, SCENE)) && p.links.length === G.CONTROL_MAX - 1,
        'a full table: refused');
}

// ------------------------------------------------------------ test_moment_ok
{
  const c = table([]), g = table([]);
  const l = L(B, STOMP, PRESS, FN, FSF_TAP);
  check(G.momentOk(c, g, l), "a FREE footswitch's press link may be momentary");
  l.when = MOMENT;
  check(G.momentOk(c, g, l), '... and back (a momentary one is a press link too)');
  l.when = HOLD;
  check(!G.momentOk(c, g, l), 'a long press link may not');
  l.when = PRESS;
  check([COMBO, COMBO + 3, AGAIN, EXT1, EXT1 + 1, B + 4].every((k) => G.momentOk(c, g, { ...l, key: k })),
        "a pair, the preset's key, the external footswitches, BANK +: yes");
  check([TOE, EXP1A, EXP1A + 1, EXP2, MOD1, MIDI_KEY + 20].every((k) => !G.momentOk(c, g, { ...l, key: k })),
        'the toe switch, the pedals, a modulator, a MIDI CC: no');
  check(!G.momentOk(c, g, { ...l, flags: CF_ALT }), "a second function's link: no");
  check(!G.momentOk(c, g, { ...l, action: 2, arg: 2 }) && G.momentOk(c, g, { ...l, action: 2, arg: 0 }),
        'a block toggle: no, a block on / off: yes');
  c.keymode[B] = (STOMP << 4) | STOMP;                          // control_set_keymode(c, B, STOMP, 1)
  check(!G.momentOk(c, g, l), "an ALTERNATE key's first function: no");
  check(G.momentOk(c, g, { ...l, modes: STOMP | SCENE }), '... unless the link is also in a mode where the key is FREE');
  c.keymode[B] = 0;                                             // -1: as every preset
  g.keymode[B] = (STOMP << 4) | STOMP;
  check(!G.momentOk(c, g, l) && G.momentOk(c, g, l) === G.momentOk(g, null, l), 'ALTERNATE in the global table, the preset as every preset: no (either table)');
  c.keymode[B] = STOMP << 4;                                    // 0: FREE
  check(G.momentOk(c, g, l) && !G.momentOk(g, null, l), 'the preset FREE: yes there, not globally');

  const h = L(A, STOMP, MOMENT, BLOCK, 0, { slot: 0 });
  check([BLOCK, PARAM, MOD_TRIG].every((a) => G.holds({ ...h, action: a })) && G.holds({ ...h, action: MIDI }),
        'a block, a parameter, a MIDI CC out, a modulator\'s gate: held while down');
  check([FN, SCENE_ACT, NOTHING, 0].every((a) => !G.holds({ ...h, action: a })) && !G.holds({ ...h, action: MIDI, flags: CF_PC }),
        'a function, a scene, a program change: once, on the way down');
}

// ------------------------------------------------------------ rows (scr_controls.c collect / in_row)
{
  const glob = table([L(A, PRESET, PRESS, FN, FSF_PRESET_A), L(A, PRESET, HOLD, FN, FSF_TUNER)]);
  const p = table([L(A, STOMP, PRESS, BLOCK, 0, { slot: 0 }), L(A, STOMP, MOMENT, FN, FSF_TAP), L(A, STOMP, HOLD, FN, FSF_TUNER),
                   L(A, PRESET, HOLD, NOTHING, 0)]);
  let rows = G.rowsOf(p, glob, A, STOMP);
  check(rows.map((w) => w.kind).join() === 'press,hold', 'a FREE footswitch: Press and Hold');
  check(G.rowItems(p, glob, rows[0], false, false).map((x) => x.idx).join() === '0,1' &&
        G.rowItems(p, glob, rows[1], false, false).map((x) => x.idx).join() === '2', 'Press: press and while held; Hold: the long press');
  rows = G.rowsOf(p, glob, A, PRESET);
  const press = G.rowItems(p, glob, rows[0], false, false), hold = G.rowItems(p, glob, rows[1], false, false);
  check(press.length === 1 && press[0].global && press[0].idx === 0 && hold.length === 0,
        "preset mode: Press the global table's, Hold silenced (its NOTHING is no chip)");
  p.keymode[A] = (STOMP << 4) | STOMP;
  rows = G.rowsOf(p, glob, A, STOMP);
  const first = G.rowItems(p, glob, rows[0], true, false);
  check(rows.map((w) => w.kind).join() === 'press,second' && first.map((x) => x.off).join() === ',second,second',
        'ALTERNATE: Press and Second; the long press and while held links off');
  check(G.rowsOf(p, glob, EXP1A + 1, STOMP).map((w) => `${w.kind}:${w.key}`).join() === `side_a:${EXP1A},side_b:${EXP1A + 1}` &&
        G.rowsOf(p, glob, EXP2, STOMP)[0].kind === 'moves' && G.rowsOf(p, glob, TOE, STOMP).map((w) => w.kind).join() === 'press',
        'EXP 1: Side A and Side B; EXP 2: Moves; the toe switch: Press');
}

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
