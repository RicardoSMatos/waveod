// A preview (docs/wvfx_package.md, "Interface, version 1") in Node, for tools/wvfx_preview.py.
//     node wvfx_preview.mjs FILE.wasm                         its descriptor, as JSON
//     node wvfx_preview.mjs FILE.wasm IN.f32 OUT.f32 PLAN     and a sound through it; PLAN (JSON): {knobs: [32],
//                                                             moves: {block: [[word, value]]}, bypass: [from, to], beat}
import fs from 'node:fs';

const [, , file, input, output, plan] = process.argv;
const x = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(file)), {}).exports;
const mem = new DataView(x.memory.buffer), d = x.fx_desc(), u8 = (a) => mem.getUint8(a), u32 = (a) => mem.getUint32(a, true);
const f32 = (a) => mem.getFloat32(a, true);
function text(a, ends = 1) {                    // Latin-1, as waveod_studio/wvlib.py reads the module's
  if (!a) return null;
  let s = '';
  while (u8(a) || (ends === 2 && s && !s.endsWith('\0') && u8(a + 1))) s += String.fromCharCode(u8(a++));
  return s;
}
const params = Array.from({ length: u8(d + 13) }, (_, i) => {
  const p = u32(d + 24) + 32 * i;
  return { name: text(u32(p)), min: f32(p + 4), max: f32(p + 8), step: f32(p + 12), default: f32(p + 16), knob: u8(p + 20),
           format: u8(p + 21), sync: u8(p + 22), options: text(u32(p + 24), 2)?.split('\0') ?? null, unit: text(u32(p + 28)) };
});
console.log(JSON.stringify({ preview: x.fx_abi(), magic: u32(d), abi: u32(d + 4), id: u32(d + 8), menu: u8(d + 12), flags: u8(d + 14),
                             name: text(u32(d + 16)), category: text(u32(d + 20)) ?? '', params }));

if (input) {
  const { knobs, moves, bypass, beat } = JSON.parse(plan), b = fs.readFileSync(input);
  const src = new Float32Array(b.buffer.slice(b.byteOffset, b.byteOffset + b.length)), out = new Float32Array(src.length);
  new Float32Array(x.memory.buffer, x.fx_knobs(), 32).set(knobs);
  const rc = x.fx_start(44100);
  if (rc) {
    console.error(`fx_start: ${rc}`);
    process.exit(1);
  }
  const words = new Float32Array(x.memory.buffer, x.fx_knobs(), 32), io = new Float32Array(x.memory.buffer, x.fx_io(), 128);
  for (let n = 0; n * 128 < src.length; n++) {
    for (const [w, v] of moves[n] ?? []) words[w] = v;
    io.set(src.subarray(128 * n, 128 * n + 128));
    x.fx_block(beat, n >= bypass[0] && n < bypass[1] ? 0 : 1);
    out.set(io, 128 * n);
  }
  fs.writeFileSync(output, Buffer.from(out.buffer));
}