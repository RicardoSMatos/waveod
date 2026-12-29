<!--
  A block's own editor made for the Studio (a manifest of kind "web": lib/editors.ts), in the block editor's sheet
  (BlockEditor.svelte). The editor's code is a page's, maybe anyone's: it runs in a frame of its own (lib/webeditor)
  that has nothing of this page, and gets from here the block's parameters, the tempo, the Studio's look and, while it
  asks, the block as it runs (lib/status.ts). What comes back is a parameter set, checked: the block's own, in range.
-->
<script lang="ts">
  import { untrack } from 'svelte';
  import { i18n, t } from '../lib/i18n.svelte';
  import { studio } from '../lib/store.svelte';
  import { menuInfo } from '../lib/menus';
  import { look } from '../lib/theme.svelte';
  import { editorWord, type WebEditor } from '../lib/editors';
  import FRAME_HTML from '../lib/webeditor/frame.html?raw';
  import { WebFrame, themeFonts, themeVars, type WebIo, type WebParam, type WebView } from '../lib/webeditor/host';
  import { BlockStatusReader } from '../lib/status';

  let { editor, onclose }: { editor: WebEditor; onclose: () => void } = $props();

  const ASKED_MS = 700;                                  // the editor asked for the block's status this long ago: it still wants it
  const blk = $derived(studio.selectedBlock);
  const m = $derived(blk ? menuInfo(blk.menu) : null);
  const ready = $derived(!!blk && studio.params.length >= editor.params);
  let frame = $state<HTMLIFrameElement>();
  let loaded = $state(false);                            // the frame's own document is there
  const written = new WeakSet<EventTarget>();            // the frames that showed the Studio's own document
  /** A frame showed a document. Its first is the Studio's own; another means the editor's code sent its frame
   *  elsewhere (the page's policy refuses that, index.html, and what shows then is not the editor): it ends here. */
  function shown(e: Event) {
    const f = e.currentTarget;
    if (!f) return;
    if (written.has(f)) return void (problem = t('blocked.failed', { error: 'it left its frame' }));
    written.add(f);
    loaded = true;
  }
  let web = $state.raw<WebFrame | null>(null);
  let up = $state(false);                                // the editor shows
  let height = $state(0);
  let problem = $state('');

  const status = new BlockStatusReader(() => studio.selectedBlock);
  let want = 0, wantUntil = 0, sent = false;
  $effect(() => {
    status.start();
    const pump = setInterval(() => {
      if (!web || !up) return;
      if (performance.now() < wantUntil) {
        web.status(status.read(want));
        sent = true;
      } else if (sent) {                                 // it stopped asking: what it has is no longer the block's
        web.status(null);
        sent = false;
      }
    }, 50);
    return () => {
      clearInterval(pump);
      status.stop();
    };
  });

  /** the block's parameters, each at its place in the block's list (plain values: they cross to the frame) */
  function params(): WebParam[] {
    const out: WebParam[] = [];
    for (let i = 0; i < editor.params; i++) {
      const p = studio.params.find((x) => x.k === i);
      out.push(p
        ? { name: p.name, value: p.value, min: p.min, max: p.max, step: p.step, default: p.default, text: p.text, options: [...p.options], synced: p.synced }
        : { name: '', value: 0, min: 0, max: 0, step: 0, default: 0, text: '', options: [], synced: false });
    }
    return out;
  }
  function view(): WebView {
    return {
      params: params(),
      tempo: studio.rig?.tempo ?? 120,
      block: { id: (blk?.id ?? 0) >>> 0, name: blk?.name ?? '', on: blk?.on ?? false },
      lang: i18n.lang,
      vars: { ...themeVars(), '--block': m?.color ?? 'var(--accent)', '--block-dim': m?.dark ?? 'var(--accent-bg)' },
      scheme: look.light ? 'light' : 'dark',
    };
  }

  const io: WebIo = {
    set: (i, v) => {
      if (i >= 0 && i < editor.params) studio.setParam(i, v);
      web?.params(params());                             // the answer, whether the value moved or not
    },
    held: (on) => (studio.dragging = on),
    want: (size) => {
      want = size;
      wantUntil = performance.now() + ASKED_MS;
    },
    sized: (h) => (height = h),
    ready: () => (up = true),
    refused: () => (problem = t('blocked.unsupported')),
    stopped: (why) => (problem = t('blocked.failed', { error: why })),
    close: () => onclose(),
  };

  // the editor, once the block's parameters are here and the frame's document is. A frame's document takes one
  // editor, once: this runs again only for another frame (another editor is another of these: BlockEditor.svelte)
  $effect(() => {
    if (!frame || !loaded) return;
    const f = frame;
    let mine: WebFrame | null = null, gone = false;
    Promise.all([untrack(() => editor.code()), themeFonts()])
      .then(([code, fonts]) => {
        if (gone) return;
        mine = web = new WebFrame(f, code, () => untrack(view), fonts, io);
      })
      .catch((e) => (problem = t('blocked.failed', { error: e instanceof Error ? e.message : String(e) })));
    return () => {
      gone = true;
      mine?.destroy();
      if (web === mine) web = null;
      up = loaded = false;
      studio.dragging = false;
    };
  });

  // what the editor shows changed: a parameter (from here, a knob, the pedal), the tempo, the block, the look
  $effect(() => {
    const p = params();
    if (up) untrack(() => web?.params(p));
  });
  $effect(() => {
    const bpm = studio.rig?.tempo ?? 120;
    if (up) untrack(() => web?.tempo(bpm));
  });
  $effect(() => {
    void look.theme;
    const v = { ...view(), params: [] };
    if (up) untrack(() => web?.look(v));
  });
</script>

{#if problem}
  <p class="problem">{problem}</p>
{:else if ready}
  <div class="web" class:off={blk && !blk.on} class:wait={!up}>
    <iframe bind:this={frame} title={editorWord(editor)} sandbox="allow-scripts" srcdoc={FRAME_HTML}
            onload={shown} style:height="{height}px"></iframe>
  </div>
{/if}

<style>
  .problem { margin: 0; padding: 18px; border-radius: 12px; background: var(--problem-bg); color: var(--problem); }
  .web { transition: opacity 0.15s; }
  .web.off { opacity: 0.55; }
  .web.wait { min-height: 160px; }
  iframe { display: block; width: 100%; border: 0; background: transparent; color-scheme: inherit; }
</style>
