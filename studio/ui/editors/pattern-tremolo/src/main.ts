// Pattern Tremolo's editor for waveod Studio: what the Studio loads (editor-kit/template/src/kit/waveod-editor.d.ts).
import { mount } from 'svelte';
import Editor from './Editor.svelte';
import { withHost } from '../../../editor-kit/template/src/kit/block.svelte';
import type { Editor as WaveodEditor } from '../../../editor-kit/template/src/kit/waveod-editor';

const editor: WaveodEditor = {
  abi: 1,
  mount(target, host) {
    mount(Editor, { target, context: withHost(host) });
  },
};
export default editor;