// A block's screen on the pedal, built for the Studio (tools/wvui_wasm.py), opened with no page: tools/wvfx.py pack and
// check run this to see that it is the block's and that nothing in it stops it. What it draws is not looked at.
//
//     node tools/wvui_screen.mjs FILE.wasm '[{"value":..,"min":..,"max":..,"step":..}, ...]'
//
// Prints {id, name, things}. It fails when a call into the editor does.
import { readFileSync } from 'node:fs';

const params = JSON.parse(process.argv[3]);
const W = 480, H = 168, PILLS_H = 40, FLAG_PILLS = 1;
let x, things = 1, changed = false;
const boxes = new Map();                        // box: { w, h, draw, touch, tag }
const view = () => new DataView(x.memory.buffer);
const text = (at) => {
  const m = new Uint8Array(x.memory.buffer);
  let end = at;
  while (end < m.length && m[end]) end++;
  return new TextDecoder().decode(m.subarray(at, end));
};
const say = (what) => { console.error(what); process.exit(1); };
const thing = (id) => (id > 0 && id < things ? id : say(`it uses ${id}, which is not a thing it made`));

const page = {
  param(i, out) {
    const p = params[i];
    if (!p) return -1;
    const v = view(), range = p.max - p.min;
    [p.value, p.min, p.max, p.step, range > 0 ? (p.value - p.min) / range : 0].forEach((n, k) => v.setFloat32(out + 4 * k, n, true));
    new Uint8Array(x.memory.buffer, out + 20, 24).fill(0);
    new Uint8Array(x.memory.buffer).set(new TextEncoder().encode(String(p.value)).subarray(0, 23), out + 20);
    return 0;
  },
  set(i, v) {
    const p = params[i];
    if (!p) return;
    if (!Number.isFinite(v)) say(`it sets parameter ${i} to ${v}`);
    p.value = Math.min(p.max, Math.max(p.min, v));
    changed = true;
  },
  nudge(i, n) { if (params[i]) page.set(i, params[i].value + n * (params[i].step || 1)); },
  title() {}, changed() { changed = true; }, dock() {}, dock_param() {}, dock_param_as() {},
  box(parent, bx, by, w, h) {
    if (parent) thing(parent);
    boxes.set(things, { w, h });
    return things++;
  },
  label(parent) {
    if (parent) thing(parent);
    return things++;
  },
  text(o, s) { thing(o); text(s); },
  font: thing, colour: thing, show: thing, ring: thing, redraw: thing,
  place(o, px, py, w, h) {
    const b = boxes.get(thing(o));
    if (b && w !== -32767) b.w = w;
    if (b && h !== -32767) b.h = h;
  },
  on_draw(o, fn) { (boxes.get(thing(o)) ?? say('a draw function on a label')).draw = fn; },
  on_touch(o, fn, tag) { Object.assign(boxes.get(thing(o)) ?? say('a touch function on a label'), { touch: fn, tag }); },
  text_width: (s) => 7 * text(s).length,
  line_height: () => 18,
  disc() {}, line() {}, curve() {}, word() {}, fill() {}, columns() {},
  status: () => 0,
  tempo: () => 120,
};

const { instance } = await WebAssembly.instantiate(readFileSync(process.argv[2]), { wvui: page });
x = instance.exports;
const id = x.wv_id() >>> 0, name = text(x.wv_name());
if (!x.wv_start()) say('the editor does not start: its abi, its table or its state (src/sdk/wvui.h)');

function settle() {                             // the pedal shows the editor again after every change
  let n = 0;
  do {
    changed = false;
    x.wv_refresh();
  } while (changed && ++n < 20);
  if (changed) say('its refresh changes something every time');
  draw();
}
function draw() {
  for (const [o, b] of boxes) if (b.draw) x.wv_draw(b.draw, o, b.w, b.h);
}
const start = params.map((p) => p.value);
const h = H - (x.wv_flags() & FLAG_PILLS ? PILLS_H : 0);
x.wv_create(W, h);
x.wv_open(-1);
settle();
for (const f of [0, 1, 0.5]) {                  // every parameter at its ends and between
  params.forEach((p) => { p.value = p.min + f * (p.max - p.min); });
  settle();
}
params.forEach((p, i) => { p.value = start[i]; });
settle();
for (let i = 0; i < 5 && x.wv_live(); i++) draw();
for (let c = 0; c < 5; c++) for (const d of [1, -1]) { x.wv_input(0, c, d, d); settle(); }
for (const b of [...boxes.values()].filter((v) => v.touch)) {
  const at = [Math.round(b.w / 2), Math.round(b.h / 2)];
  x.wv_touch(b.touch, 2, 1, b.tag, at[0] + 9, at[1], 9, 0);
  x.wv_touch(b.touch, 3, 0, b.tag, at[0] + 9, at[1], 9, 0);
  x.wv_touch(b.touch, 0, 0, b.tag, at[0], at[1], 0, 0);
  settle();
}
console.log(JSON.stringify({ id, name, things: things - 1 }));
