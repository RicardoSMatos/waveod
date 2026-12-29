<!-- One parameter that is a list, as a card with its choices side by side. `lit`: a lamp beside its name, on for a
     moment (Retrigger: the pattern was sent back to its first step). -->
<script lang="ts">
  import type { Param } from '../../../editor-kit/template/src/kit/waveod-editor';
  import { theHost } from '../../../editor-kit/template/src/kit/block.svelte';

  let { p, i, lit = null }: { p: Param; i: number; lit?: boolean | null } = $props();
  const host = theHost();
  const chosen = $derived(Math.round(p.value - p.min));
</script>

<div class="card" role="radiogroup" aria-label={p.name}>
  <div class="top"><span class="name">{p.name}</span>{#if lit !== null}<i class="lamp" class:on={lit}></i>{/if}</div>
  <div class="seg">
    {#each p.options as o, k (k)}
      <button role="radio" aria-checked={k === chosen} class:on={k === chosen} onclick={() => host.set(i, p.min + k)}>{o}</button>
    {/each}
  </div>
</div>

<style>
  .card { display: flex; flex-direction: column; gap: 4px; min-width: 0; min-height: 76px; padding: 10px 14px 12px; border-radius: 12px; background: var(--surface); }
  .top { display: flex; align-items: center; gap: 8px; min-width: 0; }
  .name { font: 600 14px/16px var(--f-display); color: var(--second); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .lamp { flex: none; width: 8px; height: 8px; margin-left: auto; border-radius: 4px; background: var(--raised); }
  .lamp.on { background: var(--primary); }
  .seg { display: flex; gap: 2px; height: 32px; margin-top: auto; padding: 2px; border-radius: 16px; background: var(--sunk); }
  .seg button { flex: 1; min-width: 0; border-radius: 14px; font: 700 14px var(--f-display); color: var(--second); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .seg button:hover:not(.on) { color: var(--primary); }
  .seg button:focus-visible { outline: 2px solid var(--block); outline-offset: -2px; }
  .seg button.on { background: var(--block-dim); color: var(--block); }
</style>
