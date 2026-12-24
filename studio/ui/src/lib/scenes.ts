// What changes from scene to scene in the edited preset (protocol 24: rig.scenes, src/editor/wv_rig_msgs.c):
// the blocks switched on in some scenes and off in others, and the scene parameters whose values are not the same
// in all four. Only while the scenes are in use (rig.scene.editing): otherwise the four are alike by definition.

import type { Rig } from './types';

export interface SceneDiff {
  /** slot -> on (true) / off per scene, for the blocks that are not alike in every scene */
  blocks: Map<number, boolean[]>;
  /** `${slot}:${knob}` -> the value per scene, for the scene parameters that are not alike */
  params: Map<string, number[]>;
  /** the slots with anything that changes: their switch or a parameter */
  slots: Set<number>;
}

const EMPTY: SceneDiff = { blocks: new Map(), params: new Map(), slots: new Set() };

export const paramKey = (slot: number, knob: number) => `${slot}:${knob}`;

export function sceneDiff(rig: Rig | null): SceneDiff {
  const sc = rig?.scenes;
  if (!rig || !sc || !rig.scene.editing) return EMPTY;
  const out: SceneDiff = { blocks: new Map(), params: new Map(), slots: new Set() };
  for (const b of rig.blocks) {
    const on = sc.on.map((mask) => ((mask >> b.slot) & 1) === 1);
    if (on.some((x) => x !== on[0])) {
      out.blocks.set(b.slot, on);
      out.slots.add(b.slot);
    }
  }
  for (const p of sc.params) {
    if (p.values.some((v) => Math.abs(v - p.values[0]) > 1e-6)) {
      out.params.set(paramKey(p.slot, p.knob), p.values);
      out.slots.add(p.slot);
    }
  }
  return out;
}

/** where labels go so that neighbours do not overlap: each angle as near its own as `apart` degrees between them
 *  allows, inside lo..hi, in the order given */
export function spread(angles: number[], apart: number, lo: number, hi: number): number[] {
  const order = angles.map((_, i) => i).sort((a, b) => angles[a] - angles[b] || a - b);
  const at = order.map((i) => angles[i]);
  for (let pass = 0; pass < 40; pass++)
    for (let i = 1; i < at.length; i++) {
      const short = apart - (at[i] - at[i - 1]);
      if (short > 0) { at[i - 1] -= short / 2; at[i] += short / 2; }
    }
  const out: number[] = [];
  order.forEach((i, n) => {
    out[i] = Math.min(hi - (at.length - 1 - n) * apart, Math.max(lo + n * apart, at[n]));
  });
  return out;
}
