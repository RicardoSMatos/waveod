import { copyFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';

// One editor: src/main.ts -> dist/editor.js, a single ES module with everything it needs (Svelte's runtime and the
// components' styles inside), and editor.json beside it. The two files are what waveod Studio takes.
function manifest() {
  let config;
  return {
    name: 'waveod-editor-manifest',
    configResolved(c) { config = c; },
    closeBundle() {
      copyFileSync(resolve(config.root, 'editor.json'), resolve(config.root, config.build.outDir, 'editor.json'));
    },
  };
}

export default defineConfig({
  plugins: [svelte({ compilerOptions: { css: 'injected' } }), manifest()],
  build: {
    lib: { entry: 'src/main.ts', formats: ['es'], fileName: () => 'editor.js' },
    outDir: 'dist',
    emptyOutDir: true,
    target: 'es2022',
    copyPublicDir: false,
  },
});
