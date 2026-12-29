// The editor the Studio loads: its default export (kit/waveod-editor.d.ts).
import { mount } from 'svelte';
import Editor from './Editor.svelte';
import { withHost } from './kit/block.svelte';
import type { Editor as WaveodEditor } from './kit/waveod-editor';

const editor: WaveodEditor = {
  abi: 1,
  mount(target, host) {
    mount(Editor, { target, context: withHost(host) });
  },
};
export default editor;
