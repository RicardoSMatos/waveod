<!--
  A block's own editor, as the pedal shows it: the pedal's editor code (a WebAssembly module, lib/editors.ts) drawn on
  a canvas by lib/wvui.ts, at the sheet's width. Under it the dock: the three cards the editor put on the pedal's
  knobs, turned here with the wheel or a drag; MENU's turn (the editor's next three, its next view) is the two
  arrows, its press the word between them. An editor that draws its block as it runs (Studio Comp's and Gate SC's
  traces) gets that from the pedal (lib/status.ts).

  The sheet's own words are the catalog's (studio.blocked.*). What the editor writes (its cards' names, the words
  in its drawing) is the pedal's editor's own, English as on the pedal.
-->
<script lang="ts">
  import Icon from './Icon.svelte';
  import { t } from '../lib/i18n.svelte';
  import { EDITOR_SIZES, studio } from '../lib/store.svelte';
  import { menuInfo } from '../lib/menus';
  import { look } from '../lib/theme.svelte';
  import { editorBytes, type BlockEditor } from '../lib/editors';
  import { Control, Editor, H, KNOBS, W, type DockCell, type Host } from '../lib/wvui';
  import { BlockStatusReader } from '../lib/status';

  let { editor, onclose }: { editor: BlockEditor; onclose: () => void } = $props();

  const blk = $derived(studio.selectedBlock);
  const m = $derived(blk ? menuInfo(blk.menu) : null);
  const ready = $derived(!!blk && studio.params.length >= editor.params);
  let canvas = $state<HTMLCanvasElement>();
  let ed = $state.raw<Editor | null>(null);
  let cells = $state<DockCell[]>([]);
  let height = $state(H);
  let title = $state<[string, string | null] | null>(null);
  let problem = $state('');

  const param = (i: number) => (i >= 0 && i < editor.params ? studio.params.find((p) => p.k === i) ?? null : null);
  // the block as it runs, read from the pedal while the editor asks for it (a trace, a meter)
  const status = new BlockStatusReader(() => studio.selectedBlock);
  $effect(() => {
    status.start();
    return () => status.stop();
  });

  const host: Host = {
    param,
    set: (i, v) => studio.setParam(i, v),
    tempo: () => studio.rig?.tempo ?? 120,
    status: status.read,
    block: () => [m?.color ?? 'var(--accent)', m?.dark ?? 'var(--accent-bg)'],
    held: (on) => (studio.dragging = on),
    docked: (c) => (cells = c),
    title: (word, note) => (title = [word, note]),
    failed: (why) => (problem = t('blocked.failed', { error: why })),
  };

  // the editor, once the block's parameters are here and the canvas is
  $effect(() => {
    if (!ready || !canvas) return;
    const c = canvas;
    let mine: Editor | null = null, gone = false;
    editorBytes(editor)
      .then((bytes) => Editor.load(bytes, c, host))
      .then((e) => {
        if (gone) return e?.destroy();
        if (!e) return void (problem = t('blocked.unsupported'));
        mine = ed = e;
        height = e.height;
      })
      .catch((e) => (problem = t('blocked.failed', { error: e instanceof Error ? e.message : String(e) })));
    return () => {
      gone = true;
      mine?.destroy();
      if (ed === mine) ed = null;
    };
  });

  // what the editor shows changed: a parameter (from here, a knob, the pedal), the tempo
  $effect(() => {
    for (const p of studio.params) void (p.value, p.text);
    void studio.rig?.tempo;
    ed?.refresh();
  });
  $effect(() => {
    void look.theme;
    void blk?.on;
    ed?.recolour();
  });

  // ---------------------------------------------------------------- the dock's cards
  const DRAG_PX = 280;                                   // a card's drag over this far: the parameter's whole range
  let drag: { cell: number; x: number; from: number; id: number; turned: number } | null = null;

  function wheel(e: WheelEvent, n: number) {
    if (!ed || cells[n]?.kind === 'empty') return;
    e.preventDefault();
    ed.turn(n as Control, (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? 10 : 1));
  }
  function cardDown(e: PointerEvent, n: number) {
    const c = cells[n];
    if (!ed || !c || c.kind === 'empty' || c.options.length || e.button > 0) return;
    (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
    drag = { cell: n, x: e.clientX, from: c.kind === 'param' ? param(c.param)?.value ?? 0 : 0, id: e.pointerId, turned: 0 };
    studio.dragging = true;
  }
  function cardMove(e: PointerEvent) {
    if (!ed || !drag || e.pointerId !== drag.id) return;
    const c = cells[drag.cell], dx = e.clientX - drag.x;
    const p = c?.kind === 'param' ? param(c.param) : null;
    if (p) {
      ed.t_set(c.param, drag.from + ((p.max - p.min) * dx) / DRAG_PX);
    } else {                                             // the editor's own: a detent every few pixels
      const to = Math.trunc(dx / 14);
      ed.turn(drag.cell as Control, to - drag.turned);
      drag.turned = to;
    }
  }
  function cardUp(e: PointerEvent) {
    if (!drag || e.pointerId !== drag.id) return;
    drag = null;
    studio.dragging = false;
  }
  function choose(c: DockCell, i: number) {
    const p = param(c.param);
    if (ed && p && !c.dead) ed.t_set(c.param, p.min + i * (p.step > 0 ? p.step : 1));
  }

  function key(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.stopPropagation();
      onclose();
    } else if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
      e.preventDefault();
      ed?.turn(Control.MENU, e.key === 'ArrowRight' ? 1 : -1);
    }
  }
  function take(node: HTMLElement) { node.focus(); }

  // the sheet's size: the pedal's screen this many times, the next one at each click
  const size = $derived(studio.editorSize);
  function resize() {
    studio.setEditorSize(EDITOR_SIZES[(EDITOR_SIZES.indexOf(size) + 1) % EDITOR_SIZES.length]);
  }
</script>

<div class="veil" role="presentation" onclick={onclose}></div>
<div class="sheet" role="dialog" aria-modal="true" aria-labelledby="blocked-title" tabindex="-1" onkeydown={key} use:take
     style:--c={m?.color} style:--dark={m?.dark} style:--w="{W * size + 48}px" class:small={size < 1.5}>
  <header>
    <h3 id="blocked-title"><span class="kicker">{title?.[0] ?? t(editor.name)}</span>{title?.[1] ?? blk?.name ?? ''}</h3>
    <button class="ghost size" onclick={resize} title={t('blocked.size_title')}>{size}×</button>
    {#if blk}
      <button class="ghost" class:on={blk.on} role="switch" aria-checked={blk.on} onclick={() => studio.toggle(blk.slot)}>
        <Icon name="power" size={16} stroke={2.2} />{blk.on ? t('params.on') : t('params.off')}
      </button>
    {/if}
    <button class="close" onclick={onclose} aria-label={t('blocked.close')}><Icon name="close" size={18} stroke={2.2} /></button>
  </header>

  {#if problem}
    <p class="problem">{problem}</p>
  {:else}
    <div class="screen" class:off={blk && !blk.on}>
      <canvas bind:this={canvas} style:aspect-ratio="{W} / {height}"></canvas>
    </div>
    <div class="dock">
      <div class="menu">
        <button onclick={() => ed?.turn(Control.MENU, -1)} aria-label={t('blocked.menu_prev')} title={t('blocked.menu_prev')}><Icon name="prev" size={18} stroke={2.2} /></button>
        <button class="word" onclick={() => ed?.pressed(Control.MENU)} title={t('blocked.menu_push')}>MENU</button>
        <button onclick={() => ed?.turn(Control.MENU, 1)} aria-label={t('blocked.menu_next')} title={t('blocked.menu_next')}><Icon name="next" size={18} stroke={2.2} /></button>
      </div>
      {#each { length: KNOBS } as _, n (n)}
        {@const c = cells[n]}
        <div class="card" class:empty={!c || c.kind === 'empty'} class:dead={c?.dead} class:turns={c && c.kind !== 'empty' && !c.options.length}
             role="group" aria-label={c?.label ?? ''}
             onwheel={(e) => wheel(e, n)} onpointerdown={(e) => cardDown(e, n)} onpointermove={cardMove}
             onpointerup={cardUp} onpointercancel={cardUp}>
          {#if c && c.kind !== 'empty'}
            <div class="top"><span class="name">{c.label}</span><span class="note">{c.note}</span></div>
            {#if c.options.length}
              <div class="seg">
                {#each c.options as o, i (i)}
                  <button class:on={i === c.chosen} onclick={() => choose(c, i)}>{o}</button>
                {/each}
              </div>
            {:else}
              <div class="value">{c.value}</div>
              {#if c.steps}
                <div class="steps">{#each { length: c.steps } as _s, i (i)}<i class:on={i === c.at}></i>{/each}</div>
              {:else if c.frac >= 0}
                <div class="bar"><i style:width="{c.frac * 100}%"></i></div>
              {/if}
            {/if}
          {/if}
        </div>
      {/each}
    </div>
  {/if}
</div>

<style>
  .veil { position: fixed; inset: 0; z-index: 60; background: var(--veil); }
  .sheet {
    position: fixed; z-index: 61; left: 50%; top: 50%; transform: translate(-50%, -50%);
    /* the pedal's screen at the size chosen (--w), less on a small window (as wide as leaves the whole sheet in
       view) */
    width: min(var(--w), calc(100vw - 32px), calc((100vh - 230px) * 3.75 + 48px)); max-height: calc(100vh - 24px); overflow-y: auto;
    padding: 20px 24px 22px; border-radius: 16px; background: var(--deep); box-shadow: var(--float-shadow);
  }
  .sheet:focus { outline: none; }
  header { display: flex; align-items: center; gap: 10px; margin-bottom: 14px; }
  h3 { display: flex; align-items: center; gap: 12px; margin: 0 auto 0 0; min-width: 0; font: 600 28px/32px var(--f-display); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .kicker {
    flex: none; padding: 4px 10px; border-radius: 12px; background: var(--dark, var(--accent-bg)); color: var(--c, var(--accent));
    font: 600 13px/16px var(--f-display);
  }
  .ghost {
    display: flex; align-items: center; gap: 8px; height: 32px; padding: 0 14px; border-radius: 16px;
    background: var(--raised); font: 600 15px var(--f-display); color: var(--second); white-space: nowrap;
  }
  .ghost.on { color: var(--primary); }
  .ghost.size { padding: 0 10px; min-width: 52px; justify-content: center; font-variant-numeric: tabular-nums; }
  /* a small sheet: its own words no larger than the editor's */
  .sheet.small h3 { font-size: 22px; line-height: 28px; }
  .sheet.small .value { font-size: 17px; line-height: 20px; }
  .sheet.small .card { min-height: 62px; padding: 8px 10px 10px; }
  .sheet.small .menu button { min-width: 24px; }
  .ghost.on :global(svg) { color: var(--c, var(--accent)); }
  .ghost:hover { background: var(--picked); }
  .close { display: grid; place-items: center; width: 32px; height: 32px; border-radius: 16px; background: var(--raised); color: var(--second); }
  .close:hover { background: var(--picked); color: var(--primary); }
  .problem { margin: 0; padding: 18px; border-radius: 12px; background: var(--problem-bg); color: var(--problem); }

  /* the pedal's screen: its ground under the editor's cards */
  .screen { padding: 12px 0; border-radius: 12px; background: var(--bg); transition: opacity 0.15s; }
  .screen.off { opacity: 0.55; }
  /* the pedal's letters: its figures are not of one width, as the Studio's are */
  canvas { display: block; width: 100%; font-variant-numeric: normal; }

  .dock { display: grid; grid-template-columns: auto repeat(3, minmax(0, 1fr)); gap: 10px; margin-top: 12px; }
  .menu { display: flex; align-items: center; gap: 2px; padding: 0 4px; border-radius: 12px; background: var(--surface); }
  .menu button { display: grid; place-items: center; min-width: 30px; height: 44px; border-radius: 10px; color: var(--second); }
  .menu button:hover { background: var(--raised); color: var(--primary); }
  .menu .word { padding: 0 6px; font: 700 12px/1 var(--f-display); letter-spacing: 0.06em; }
  .card {
    min-height: 70px; padding: 10px 14px 12px; border-radius: 12px; background: var(--surface);
    display: flex; flex-direction: column; gap: 4px; touch-action: none; user-select: none;
  }
  .card.turns { cursor: ew-resize; }
  .card.empty { background: var(--sunk); }
  .top { display: flex; align-items: baseline; gap: 8px; min-width: 0; }
  .name { font: 600 14px/16px var(--f-display); color: var(--second); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .note { margin-left: auto; flex: none; font: 500 13px/16px var(--f-display); color: var(--accent); }
  .value { font: 600 20px/24px var(--f-display); color: var(--primary); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .bar, .steps { height: 4px; margin-top: auto; border-radius: 2px; }
  .bar { background: var(--raised); overflow: hidden; }
  .bar i { display: block; height: 100%; border-radius: 2px; background: var(--c, var(--accent)); }
  .steps { display: flex; gap: 3px; }
  .steps i { flex: 1; border-radius: 1px; background: var(--raised); }
  .steps i.on { background: var(--c, var(--accent)); }
  .card.dead .value { color: var(--quiet); }
  .card.dead .note { color: var(--second); }
  .card.dead .bar i { background: var(--faint); }
  .seg { display: flex; gap: 2px; height: 32px; margin-top: auto; padding: 2px; border-radius: 16px; background: var(--sunk); }
  .seg button { flex: 1; min-width: 0; border-radius: 14px; font: 700 15px var(--f-display); color: var(--second); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .seg button:hover:not(.on) { color: var(--primary); }
  .seg button.on { background: var(--dark, var(--accent-bg)); color: var(--c, var(--accent)); }
  .card.dead .seg button.on { background: var(--raised); color: var(--quiet); }
</style>
