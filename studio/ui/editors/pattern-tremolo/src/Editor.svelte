<!--
  Pattern Tremolo's editor for the Studio (src/blocks/pattern_tremolo.h): the pattern as a sequencer's three rows.

    Steps     how many are played: a click on a number
    Level     a bar per step, drawn with the pointer (a drag across the bars draws them all); a step's pulses show
              in its bar, and the line over them is the gain over one time around, as the block computes it
    Pattern   a step's pattern, picked from its list

  Under it the block's other knobs. The step and the pulse that play are lit while the pedal says where it is.
  The words are the block's own, English as on the pedal.
-->
<script lang="ts">
  import { drag, theHost, useBlock, useStatus } from '../../../editor-kit/template/src/kit/block.svelte';
  import { MAX_STEPS, P, PULSES, gainAt, gainOf, model, patternName, pulsesOf, readStatus, stepAt } from './pattern.js';
  import Choice from './Choice.svelte';
  import Slider from './Slider.svelte';

  const host = theHost();
  const block = useBlock();
  const status = useStatus(12);

  const BAR_H = 208;
  const LINE_MIN = 4;            // pixels the shorter part of a pulse has to have for the line to follow it
  const ok = $derived(block.params.length >= P.COUNT);
  const k = $derived(block.params.map((p) => p.value));
  const m = $derived(ok ? model(k, block.tempo) : null);
  const pingpong = $derived(k[P.PINGPONG] >= 0.5);
  let width = $state(0);         // of the eight columns
  const cw = $derived(width / MAX_STEPS);

  /** the eight steps: the ones played where Swing puts them, the others after them */
  const bars = $derived.by(() => {
    if (!m) return [];
    return Array.from({ length: MAX_STEPS }, (_, i) => {
      const played = i < m.steps, level = Math.min(100, Math.max(0, k[P.LEVEL1 + i]));
      return {
        i, played, level, n: pulsesOf(k[P.PATTERN1 + i]), sounds: gainOf(level, m.depth) * 100,
        x: (played ? m.at[i] : i) * cw, w: (played ? m.len[i] : 1) * cw,
      };
    });
  });

  /** the line: the gain over one time around, over each run of steps it can follow */
  const line = $derived.by(() => {
    if (!m || cw <= 0) return [];
    const part = m.duty < 0.5 ? m.duty : 1 - m.duty, span = m.steps * cw, out: string[] = [];
    const lined = (i: number) => !m.n[i] || part * m.len[i] * cw >= LINE_MIN * m.n[i];
    for (let i = 0; i < m.steps;) {
      if (!lined(i)) {
        i++;
        continue;
      }
      let e = i;
      while (e + 1 < m.steps && lined(e + 1)) e++;
      const x0 = m.at[i] * cw, x1 = m.at[e + 1] * cw - 0.01;
      let d = '';
      for (let x = x0; ; x += 1) {
        const at = Math.min(x, x1);
        d += `${d ? 'L' : 'M'}${at.toFixed(1)} ${((1 - gainAt(m, (at / span) * m.steps)) * BAR_H).toFixed(1)}`;
        if (x >= x1) break;
      }
      out.push(d);
      i = e + 1;
    }
    return out;
  });

  // ---------------------------------------------------------------- where the pattern is
  const where = $derived(readStatus(status.bytes));
  const play = $derived(where?.running ? where : null);
  let hit = $state(false);       // Retrigger just sent the pattern back to its first step
  let seen = -1;
  $effect(() => {
    const r = where?.restarts;
    if (r === undefined) {
      seen = -1;
      return;
    }
    if (seen >= 0 && r !== seen) {
      hit = true;
      setTimeout(() => (hit = false), 140);
    }
    seen = r;
  });

  // ---------------------------------------------------------------- drawing the levels
  /** the step under a pointer on the bars */
  function stepUnder(clientX: number, node: HTMLElement): number {
    if (!m || cw <= 0) return 0;
    const x = clientX - node.getBoundingClientRect().left, span = m.steps * cw;
    if (x < span) return stepAt((Math.max(0, x) * m.steps) / span, m.steps, m.swing);
    return Math.min(MAX_STEPS - 1, Math.floor(x / cw));
  }
  const draw = drag((e, node) => {
    const r = node.getBoundingClientRect();
    if (r.height > 0) host.set(P.LEVEL1 + stepUnder(e.clientX, node), Math.round(100 * (1 - (e.clientY - r.top) / r.height)));
  });
  function wheel(e: WheelEvent) {
    e.preventDefault();
    const i = stepUnder(e.clientX, e.currentTarget as HTMLElement);
    host.set(P.LEVEL1 + i, k[P.LEVEL1 + i] + (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? 10 : 1));
  }
  function barKey(e: KeyboardEvent, i: number) {
    const d = e.key === 'ArrowUp' ? 1 : e.key === 'ArrowDown' ? -1 : 0;
    if (!d) return;
    e.preventDefault();
    host.set(P.LEVEL1 + i, k[P.LEVEL1 + i] + d * (e.shiftKey ? 10 : 1));
  }

  // ---------------------------------------------------------------- a step's pattern
  let open = $state(-1);         // the step whose list shows
  let patterns = $state<HTMLElement>();
  $effect(() => {
    if (open < 0) return;
    const away = (e: PointerEvent) => { if (!patterns?.contains(e.target as Node)) open = -1; };
    addEventListener('pointerdown', away, true);
    return () => removeEventListener('pointerdown', away, true);
  });
  function pick(i: number, pattern: number) {
    host.set(P.PATTERN1 + i, pattern);
    open = -1;
  }
  function patternWheel(e: WheelEvent, i: number) {
    e.preventDefault();
    host.set(P.PATTERN1 + i, k[P.PATTERN1 + i] + (e.deltaY < 0 ? 1 : -1));
  }
  function patternKey(e: KeyboardEvent) {
    if (e.key !== 'Escape' || open < 0) return;
    e.stopPropagation();           // the list closes, not the sheet
    open = -1;
  }
  const LIST_W = 204;
  const listLeft = $derived(open < 0 || !bars[open] ? 0 : Math.min(Math.max(0, width - LIST_W), Math.max(0, bars[open].x + bars[open].w / 2 - LIST_W / 2)));
</script>

{#if m}
  <div class="editor">
    <div class="grid">
      <span class="row">Steps</span>
      <div class="count">
        {#each { length: MAX_STEPS } as _, i (i)}
          <button class:on={i < m.steps} class:last={i === m.steps - 1} aria-pressed={i === m.steps - 1}
                  title="{i + 1} {i ? 'steps' : 'step'}" onclick={() => host.set(P.STEPS, i + 1)}>{i + 1}</button>
        {/each}
      </div>

      <span class="row">Level</span>
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      <div class="bars" style:height="{BAR_H}px" bind:clientWidth={width} use:draw onwheel={wheel}>
        {#each bars as b (b.i)}
          {@const plays = play?.step === b.i}
          <div class="bar" class:idle={!b.played} class:plays role="slider" tabindex="0" aria-label="Level {b.i + 1}"
               aria-valuemin="0" aria-valuemax="100" aria-valuenow={b.level} aria-valuetext="{Math.round(b.level)}%"
               style:left="{b.x + 3}px" style:width="{Math.max(2, b.w - 6)}px" onkeydown={(e) => barKey(e, b.i)}>
            {#if b.n}
              <i class="floor" style:height="{m.floor * 100}%"></i>
              <div class="pulses">
                {#each { length: b.n } as _p, p (p)}
                  <span class="pulse" class:right={pingpong && (p & 1) === 1}>
                    <i class="left" style:width="{m.duty * 100}%" style:height="{b.sounds}%"></i>
                    <i class="on" class:lit={plays && play?.pulse === p} style:width="{m.duty * 100}%" style:height="{b.level}%"></i>
                  </span>
                {/each}
              </div>
            {:else}
              <i class="left" style:height="{b.sounds}%"></i>
              <i class="on" class:lit={plays} class:right={pingpong && (b.i & 1) === 1} style:height="{b.level}%"></i>
            {/if}
            {#if plays && b.level <= 0}<i class="mark"></i>{/if}
            <span class="pct">{Math.round(b.level)}{#if pingpong && !b.n}<b>{b.i & 1 ? 'R' : 'L'}</b>{/if}</span>
          </div>
        {/each}
        <svg class="line" width={width} height={BAR_H} aria-hidden="true">
          {#each line as d, i (i)}<path {d} />{/each}
        </svg>
      </div>

      <span class="row">Pattern</span>
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      <div class="patterns" bind:this={patterns} onkeydown={patternKey}>
        {#each bars as b (b.i)}
          <button class="pattern" class:idle={!b.played} class:open={open === b.i} aria-haspopup="listbox" aria-expanded={open === b.i}
                  aria-label="Pattern {b.i + 1}" style:left="{b.x + 3}px" style:width="{Math.max(2, b.w - 6)}px"
                  onclick={() => (open = open === b.i ? -1 : b.i)} onwheel={(e) => patternWheel(e, b.i)}>{patternName(b.n)}</button>
        {/each}
        {#if open >= 0 && bars[open]}
          <div class="list" role="listbox" aria-label="Pattern {open + 1}" style:left="{listLeft}px" style:width="{LIST_W}px">
            {#each PULSES as n, pattern (pattern)}
              <button role="option" aria-selected={bars[open].n === n} class:on={bars[open].n === n} onclick={() => pick(open, pattern)}>{patternName(n)}</button>
            {/each}
          </div>
        {/if}
      </div>
    </div>

    <div class="knobs">
      <Slider p={block.params[P.RATE]} i={P.RATE} note={block.params[P.RATE].synced ? 'Sync' : ''} />
      <Choice p={block.params[P.SYNC]} i={P.SYNC} />
      <Slider p={block.params[P.SWING]} i={P.SWING} />
      <Slider p={block.params[P.DUTY]} i={P.DUTY} />
      <Slider p={block.params[P.SMOOTH]} i={P.SMOOTH} />
      <Slider p={block.params[P.DEPTH]} i={P.DEPTH} />
      <Slider p={block.params[P.OUTPUT]} i={P.OUTPUT} />
      <Choice p={block.params[P.ORDER]} i={P.ORDER} />
      <Choice p={block.params[P.PINGPONG]} i={P.PINGPONG} />
      <Choice p={block.params[P.RETRIGGER]} i={P.RETRIGGER} lit={k[P.RETRIGGER] >= 0.5 ? hit : null} />
    </div>
  </div>
{/if}

<style>
  .editor { display: flex; flex-direction: column; gap: 12px; }

  /* the sequencer: a name at the left of each of its three rows */
  .grid {
    display: grid; grid-template-columns: 64px minmax(0, 1fr); align-items: center; row-gap: 8px;
    padding: 14px 16px 14px 0; border-radius: 12px; background: var(--bg);
  }
  .row { padding-left: 16px; font: 600 13px/16px var(--f-display); color: var(--quiet); }

  .count { display: grid; grid-template-columns: repeat(8, minmax(0, 1fr)); }
  .count button {
    height: 26px; margin: 0 3px; border-radius: 6px; font: 600 14px var(--f-display); color: var(--faint);
    box-shadow: inset 0 -2px 0 var(--raised);
  }
  .count button:hover { color: var(--primary); background: var(--surface); }
  .count button:focus-visible, .pattern:focus-visible, .list button:focus-visible, .bar:focus-visible { outline: 2px solid var(--block); outline-offset: -2px; }
  .count button.on { color: var(--second); box-shadow: inset 0 -2px 0 var(--block); }
  .count button.last { color: var(--primary); background: var(--surface); }

  .bars { position: relative; cursor: ns-resize; touch-action: none; }
  .bar { position: absolute; top: 0; bottom: 0; border-radius: 6px; background: var(--surface); overflow: hidden; }
  .bar.idle { opacity: 0.32; }
  .bar i { position: absolute; left: 0; right: 0; bottom: 0; }
  /* what Depth leaves of the sound behind a bar, and between a step's pulses */
  .left, .floor { background: var(--block-dim); }
  .bar .on { background: var(--block); border-radius: 4px 4px 0 0; }
  .bar .on.right, .pulse.right .on { background: color-mix(in srgb, var(--block) 62%, var(--primary)); }
  .bar .on.lit, .pulse.right .on.lit { background: var(--primary); }
  .pulses { position: absolute; inset: 0; display: flex; }
  .pulse { position: relative; flex: 1; min-width: 0; }
  .pulse i { right: auto; min-width: 1px; }
  .pulse .on { border-radius: 2px 2px 0 0; }
  .mark { height: 3px; background: var(--primary); }
  /* a step's level (and its side, with Ping Pong), on a ground of its own: read over the bar or over none */
  .pct {
    position: absolute; top: 6px; left: 50%; transform: translateX(-50%); padding: 1px 7px; border-radius: 9px;
    background: color-mix(in srgb, var(--bg) 78%, transparent); font: 600 13px/16px var(--f-display); color: var(--primary);
    white-space: nowrap; pointer-events: none;
  }
  .pct b { margin-left: 5px; font-weight: 700; color: var(--second); }
  .line { position: absolute; left: 0; top: 0; overflow: visible; pointer-events: none; }
  .line path { fill: none; stroke: var(--primary); stroke-opacity: 0.7; stroke-width: 1.5; stroke-linejoin: round; }

  .patterns { position: relative; height: 30px; }
  .pattern {
    position: absolute; top: 0; height: 30px; border-radius: 15px; background: var(--surface);
    font: 600 14px var(--f-display); color: var(--primary); white-space: nowrap; overflow: hidden;
  }
  .pattern.idle { opacity: 0.32; }
  .pattern:hover, .pattern.open { background: var(--raised); }
  .list {
    position: absolute; bottom: calc(100% + 8px); z-index: 2; display: grid; grid-template-columns: repeat(3, 1fr); gap: 4px;
    padding: 8px; border-radius: 12px; background: var(--raised); box-shadow: var(--float-shadow, 0 12px 32px rgba(0, 0, 0, 0.55));
  }
  .list button { height: 32px; border-radius: 8px; font: 600 14px var(--f-display); color: var(--second); }
  .list button:hover { background: var(--picked); color: var(--primary); }
  .list button.on { background: var(--block-dim); color: var(--block); }

  .knobs { display: grid; grid-template-columns: repeat(5, minmax(0, 1fr)); gap: 10px; }
</style>
