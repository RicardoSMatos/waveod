<!-- One parameter as a card with a track: a drag along it, the wheel (Shift: ten steps), a double click for its
     default. The value's text is the pedal's own. -->
<script lang="ts">
  import type { Param } from '../../../editor-kit/template/src/kit/waveod-editor';
  import { drag, theHost } from '../../../editor-kit/template/src/kit/block.svelte';

  let { p, i, note = '' }: { p: Param; i: number; note?: string } = $props();
  const host = theHost();

  const span = $derived(p.max - p.min);
  const frac = $derived(span > 0 ? Math.min(1, Math.max(0, (p.value - p.min) / span)) : 0);
  const unit = $derived(p.step > 0 ? p.step : span / 100);
  let track = $state<HTMLElement>();

  const held = drag((e) => {
    const r = track?.getBoundingClientRect();
    if (r && r.width > 0) host.set(i, p.min + span * Math.min(1, Math.max(0, (e.clientX - r.left) / r.width)));
  });
  function wheel(e: WheelEvent) {
    e.preventDefault();
    host.set(i, p.value + (e.deltaY < 0 ? 1 : -1) * unit * (e.shiftKey ? 10 : 1));
  }
  function key(e: KeyboardEvent) {
    const d = e.key === 'ArrowRight' || e.key === 'ArrowUp' ? 1 : e.key === 'ArrowLeft' || e.key === 'ArrowDown' ? -1 : 0;
    if (!d) return;
    e.preventDefault();
    host.set(i, p.value + d * unit * (e.shiftKey ? 10 : 1));
  }
</script>

<div class="card" role="slider" tabindex="0" aria-label={p.name} aria-valuemin={p.min} aria-valuemax={p.max}
     aria-valuenow={p.value} aria-valuetext={p.text} use:held onwheel={wheel} onkeydown={key}
     ondblclick={() => host.set(i, p.default)}>
  <div class="top"><span class="name">{p.name}</span>{#if note}<span class="note">{note}</span>{/if}</div>
  <div class="value">{p.text}</div>
  <div class="track" bind:this={track}><i style:width="{frac * 100}%"></i></div>
</div>

<style>
  .card {
    display: flex; flex-direction: column; gap: 4px; min-width: 0; min-height: 76px; padding: 10px 14px 14px;
    border-radius: 12px; background: var(--surface); cursor: ew-resize; touch-action: none;
  }
  .card:focus-visible { outline: 2px solid var(--block); outline-offset: -2px; }
  .top { display: flex; align-items: baseline; gap: 8px; min-width: 0; }
  .name { font: 600 14px/16px var(--f-display); color: var(--second); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .note { margin-left: auto; flex: none; font: 500 13px/16px var(--f-display); color: var(--block); }
  .value { font: 600 20px/24px var(--f-display); color: var(--primary); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .track { height: 4px; margin-top: auto; border-radius: 2px; background: var(--raised); overflow: hidden; }
  .track i { display: block; height: 100%; border-radius: 2px; background: var(--block); }
</style>
