// The web editors waveod Studio is built with: each folder of ../editors (an editor project like template/, without
// its own packages: it uses the Studio's) is built into ../public/editors/<folder>/ (editor.js, editor.json), and
// ../public/editors/index.json lists them as the page reads them (src/lib/editors.ts). Run by `npm run editors`,
// which `npm run build` and `npm run dev` do first.
//
//     node editor-kit/build.mjs
import { existsSync, mkdirSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { build } from 'vite';

const UI = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const SOURCES = join(UI, 'editors'), OUT = join(UI, 'public', 'editors');
const NAME = /^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$/;

/** a manifest as the page takes it (the same rules as waveod_studio/editors.py: manifest()) */
function manifest(d) {
  const fail = (why) => { throw new Error(why); };
  if (typeof d !== 'object' || d === null || d['waveod-editor'] !== 1) fail('"waveod-editor" is not 1');
  if (d.kind !== 'web') fail('kind: "web" (the pedal\'s editors are built by tools/wvui_wasm.py)');
  if (!Number.isInteger(d.abi) || d.abi < 1) fail('abi: a number from 1');
  const blocks = (d.blocks ?? (d.block !== undefined ? [d.block] : [])).map((b) => {
    const n = typeof b === 'string' ? Number(b) : b;
    if (!Number.isInteger(n) || n <= 0 || n > 0xffffffff) fail(`block: ${JSON.stringify(b)} is not an id`);
    return n;
  });
  if (!blocks.length) fail('block: the id of the block the editor is for');
  if (!Number.isInteger(d.params) || d.params < 0 || d.params > 32) fail('params: the number of parameters of the block');
  const name = typeof d.name === 'string' ? { en: d.name } : d.name;
  if (typeof name !== 'object' || name === null || typeof name.en !== 'string' || !name.en.trim()) fail('name: the word on the button');
  const entry = d.entry ?? 'editor.js';
  if (!NAME.test(entry)) fail('entry: a file name');
  return { kind: 'web', abi: d.abi, blocks, params: d.params, name, entry };
}

rmSync(OUT, { recursive: true, force: true });
mkdirSync(OUT, { recursive: true });
const index = [];
for (const dir of existsSync(SOURCES) ? readdirSync(SOURCES).sort() : []) {
  const root = join(SOURCES, dir);
  if (!NAME.test(dir) || !statSync(root).isDirectory() || !existsSync(join(root, 'editor.json'))) continue;
  const m = manifest(JSON.parse(readFileSync(join(root, 'editor.json'), 'utf8')));
  await build({ root, configFile: join(root, 'vite.config.js'), logLevel: 'warn', build: { outDir: join(OUT, dir), emptyOutDir: true } });
  const size = statSync(join(OUT, dir, m.entry)).size;
  index.push({ dir, problem: '', ...m });
  console.log(`editors/${dir}: ${m.entry}, ${size} bytes`);
}
writeFileSync(join(OUT, 'index.json'), JSON.stringify(index, null, 1) + '\n');
