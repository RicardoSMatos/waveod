<!--
  A starting point: every parameter of the block as a slider, a row of choices or, when they are many, a list.
  Replace it with the block's own drawing; what stays is `host` (kit/waveod-editor.d.ts) and the Studio's colours
  (the CSS variables listed there).
-->
<script lang="ts">
  import { useBlock } from './kit/block.svelte';

  const block = useBlock();
  const MOST_IN_A_ROW = 5;        // options: more than these are a list
</script>

<div class="editor">
  {#each block.params as p, i (i)}
    <div class="row">
      <span class="name">{p.name}</span>
      {#if p.options.length > MOST_IN_A_ROW}
        <select aria-label={p.name} value={Math.round(p.value - p.min)} onchange={(e) => block.set(i, p.min + +e.currentTarget.value)}>
          {#each p.options as o, k (k)}<option value={k}>{o}</option>{/each}
        </select>
      {:else if p.options.length}
        <span class="choices" role="group" aria-label={p.name}>
          {#each p.options as o, k (k)}
            <button class:on={Math.round(p.value - p.min) === k} aria-pressed={Math.round(p.value - p.min) === k}
                    onclick={() => block.set(i, p.min + k)}>{o}</button>
          {/each}
        </span>
      {:else}
        <input type="range" aria-label={p.name} min={p.min} max={p.max} step={p.step || 'any'} value={p.value}
               onpointerdown={() => block.hold(true)} onpointerup={() => block.hold(false)}
               oninput={(e) => block.set(i, +e.currentTarget.value)} />
        <span class="value">{p.text}</span>
      {/if}
    </div>
  {/each}
</div>

<style>
  .editor { display: grid; gap: 8px; padding: 4px 0; }
  .row { display: grid; grid-template-columns: 140px 1fr 90px; align-items: center; gap: 12px; padding: 10px 14px; border-radius: 12px; background: var(--surface); }
  .name { color: var(--second); font-weight: 600; }
  .value { text-align: right; font-weight: 600; }
  input { accent-color: var(--block); }
  .choices { grid-column: 2 / 4; display: flex; gap: 2px; padding: 2px; border-radius: 16px; background: var(--sunk); }
  .choices button { flex: 1; height: 28px; border-radius: 14px; color: var(--second); font-weight: 700; }
  .choices button.on { background: var(--block-dim); color: var(--block); }
  select {
    grid-column: 2 / 4; height: 32px; padding: 0 10px; border: 0; border-radius: 10px; background: var(--sunk);
    color: var(--primary); font-weight: 600;
  }
</style>
