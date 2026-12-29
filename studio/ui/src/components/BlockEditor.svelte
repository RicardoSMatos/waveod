<!--
  A block's own editor, in a sheet over the page (lib/editors.ts; docs/blocks.md, "Editors for the Studio"). The sheet
  is the same for the two kinds an editor comes in, and a block that has both is shown either way, the user's choice
  kept:

    Studio   an editor made for the Studio (BlockEditorWeb.svelte)
    Pedal    the pedal's own editor, as its screen shows it (BlockEditorPedal.svelte)

  The sheet's own words are the catalog's (studio.blocked.*); what an editor writes is its own.
-->
<script lang="ts">
  import Icon from './Icon.svelte';
  import BlockEditorPedal from './BlockEditorPedal.svelte';
  import BlockEditorWeb from './BlockEditorWeb.svelte';
  import { t } from '../lib/i18n.svelte';
  import { EDITOR_SIZES, studio } from '../lib/store.svelte';
  import { menuInfo } from '../lib/menus';
  import { editorWord, type OwnEditors } from '../lib/editors';
  import { W } from '../lib/wvui';

  let { editors, onclose }: { editors: OwnEditors; onclose: () => void } = $props();

  const blk = $derived(studio.selectedBlock);
  const m = $derived(blk ? menuInfo(blk.menu) : null);
  // each on its own: `editors` is made again at every change of the preset, the two in it are the same ones, and
  // what reads them here (an editor's set-up) must not run again for that
  const web = $derived(editors.web);
  const own = $derived(editors.pedal);
  const view = $derived(web && (!own || studio.editorView === 'studio') ? 'studio' : 'pedal');
  const shown = $derived(view === 'studio' ? web : own);
  let title = $state<[string, string | null] | null>(null);
  let pedal = $state<ReturnType<typeof BlockEditorPedal>>();

  function key(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.stopPropagation();
      onclose();
    } else if (view === 'pedal' && (e.key === 'ArrowLeft' || e.key === 'ArrowRight')) {
      e.preventDefault();
      pedal?.menu(e.key === 'ArrowRight' ? 1 : -1);
    }
  }
  function take(node: HTMLElement) { node.focus(); }

  // the pedal's view: the pedal's screen this many times, the next size at each click
  const size = $derived(studio.editorSize);
  function resize() {
    studio.setEditorSize(EDITOR_SIZES[(EDITOR_SIZES.indexOf(size) + 1) % EDITOR_SIZES.length]);
  }
</script>

<div class="veil" role="presentation" onclick={onclose}></div>
<div class="sheet" role="dialog" aria-modal="true" aria-labelledby="blocked-title" tabindex="-1" onkeydown={key} use:take
     style:--c={m?.color} style:--dark={m?.dark} style:--w="{W * size + 48}px" class:web={view === 'studio'}
     class:small={view === 'pedal' && size < 1.5}>
  <header>
    <h3 id="blocked-title"><span class="kicker">{title?.[0] ?? (shown ? editorWord(shown) : '')}</span>{title?.[1] ?? blk?.name ?? ''}</h3>
    {#if shown?.local}<span class="local" title={t('blocked.local_title')}>{t('blocked.local')}</span>{/if}
    {#if web && own}
      <div class="views" role="group" aria-label={t('blocked.view_title')} title={t('blocked.view_title')}>
        <button class:on={view === 'studio'} aria-pressed={view === 'studio'} onclick={() => studio.setEditorView('studio')}>{t('blocked.view_studio')}</button>
        <button class:on={view === 'pedal'} aria-pressed={view === 'pedal'} onclick={() => studio.setEditorView('pedal')}>{t('blocked.view_pedal')}</button>
      </div>
    {/if}
    {#if view === 'pedal'}
      <button class="ghost size" onclick={resize} title={t('blocked.size_title')}>{size}×</button>
    {/if}
    {#if blk}
      <button class="ghost" class:on={blk.on} role="switch" aria-checked={blk.on} onclick={() => studio.toggle(blk.slot)}>
        <Icon name="power" size={16} stroke={2.2} />{blk.on ? t('params.on') : t('params.off')}
      </button>
    {/if}
    <button class="close" onclick={onclose} aria-label={t('blocked.close')}><Icon name="close" size={18} stroke={2.2} /></button>
  </header>

  {#if view === 'studio' && web}
    {#key web}<BlockEditorWeb editor={web} {onclose} />{/key}
  {:else if own}
    {#key own}
      <BlockEditorPedal bind:this={pedal} editor={own} small={size < 1.5} ontitle={(x) => (title = x)} />
    {/key}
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
  /* an editor made for the Studio: a width of its own, the editor's height */
  .sheet.web { width: min(1000px, calc(100vw - 32px)); }
  .sheet:focus { outline: none; }
  header { display: flex; align-items: center; gap: 10px; margin-bottom: 14px; }
  h3 { display: flex; align-items: center; gap: 12px; margin: 0 auto 0 0; min-width: 0; font: 600 28px/32px var(--f-display); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .kicker {
    flex: none; padding: 4px 10px; border-radius: 12px; background: var(--dark, var(--accent-bg)); color: var(--c, var(--accent));
    font: 600 13px/16px var(--f-display);
  }
  .local { flex: none; padding: 4px 10px; border-radius: 12px; background: var(--problem-bg); color: var(--problem); font: 600 13px/16px var(--f-display); }
  .views { flex: none; display: flex; gap: 2px; height: 32px; padding: 2px; border-radius: 16px; background: var(--sunk); }
  .views button { padding: 0 12px; border-radius: 14px; font: 600 15px var(--f-display); color: var(--second); white-space: nowrap; }
  .views button:hover:not(.on) { color: var(--primary); }
  .views button.on { background: var(--raised); color: var(--primary); }
  .ghost {
    display: flex; align-items: center; gap: 8px; height: 32px; padding: 0 14px; border-radius: 16px;
    background: var(--raised); font: 600 15px var(--f-display); color: var(--second); white-space: nowrap;
  }
  .ghost.on { color: var(--primary); }
  .ghost.size { padding: 0 10px; min-width: 52px; justify-content: center; font-variant-numeric: tabular-nums; }
  /* a small sheet: its own words no larger than the editor's */
  .sheet.small h3 { font-size: 22px; line-height: 28px; }
  .ghost.on :global(svg) { color: var(--c, var(--accent)); }
  .ghost:hover { background: var(--picked); }
  .close { display: grid; place-items: center; width: 32px; height: 32px; border-radius: 16px; background: var(--raised); color: var(--second); }
  .close:hover { background: var(--picked); color: var(--primary); }
</style>
