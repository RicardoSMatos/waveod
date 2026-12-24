<script lang="ts">
  import type { ModNow, Param } from '../lib/types';
  import { fraction, readTyped } from '../lib/format';
  import { floating, moveFocus } from '../lib/floating';
  import { dragged, notched } from '../lib/knobmove';
  import { t } from '../lib/i18n.svelte';

  let { param, color, onchange, onreset, onhold, onscene, mod = null, scenes = null, active = 0, onfill, typed }: {
    param: Param;
    color: string;
    onchange: (value: number) => void;
    onreset: () => void;
    onhold: (held: boolean) => void;
    onscene?: () => void;             /* the scene switch (KNOBS NA CENA): a value per scene, or the preset's */
    mod?: ModNow | null;              /* a modulator moves it: the range it sweeps and where it is now */
    scenes?: number[] | null;         /* its value per scene, when they are not all alike */
    active?: number;                  /* the scene that plays */
    onfill?: () => void;              /* the active scene's value in every scene */
    /* a value typed in, when the dial's value is not what its text says (a log knob's position): the number to
       start from, and what a typed number (with its unit, lower case: "s", "hz"...) sets */
    typed?: { text: string; set: (n: number, unit: string) => void };
  } = $props();

  const SIZE = 88, R = 34, C = SIZE / 2;
  const listed = $derived(param.options.length > 0);
  /** a raw value's place on the dial, 0..1 */
  const at = (v: number) => (param.max > param.min ? Math.min(1, Math.max(0, (v - param.min) / (param.max - param.min))) : 0);
  const deg = (v: number) => -135 + 270 * at(v);
  // a synced parameter shows note divisions, not the raw values a modulator writes
  const swept = $derived(mod && !param.synced ? [deg(Math.min(mod.off, mod.on)), deg(Math.max(mod.off, mod.on))] : null);
  // a modulated parameter: the dial follows where the modulator has it now (its own value is not what plays)
  const frac = $derived(swept && mod ? at(mod.value) : Math.min(1, Math.max(0, fraction(param))));
  const angle = $derived(-135 + 270 * frac);
  /** a value as text: its option, or the number at the parameter's step */
  function valueText(v: number) {
    if (listed) return param.options[Math.round(v)] ?? String(Math.round(v));
    const step = param.step > 0 ? param.step : 0.01;
    const digits = step >= 1 ? 0 : step >= 0.1 ? 1 : 2;
    return v.toFixed(digits);
  }
  /** under the value: the range a modulator sweeps, or the other scenes' values */
  const note = $derived(
    swept && mod ? `${valueText(Math.min(mod.off, mod.on))}–${valueText(Math.max(mod.off, mod.on))}` :
    scenes ? scenes.map((v, n) => (n === active ? '' : `C${n + 1} ${valueText(v)}`)).filter(Boolean).join(' · ') : '');
  /** an arc a little outside the dial's */
  function outer(a0: number, a1: number, r = R + 7) {
    const [x0, y0] = pt(a0, r), [x1, y1] = pt(a1, r);
    return `M${x0} ${y0}A${r} ${r} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1} ${y1}`;
  }
  let open = $state(false);
  let held = $state(false);

  function pt(a: number, r = R) {
    const rad = (a * Math.PI) / 180;
    return [C + r * Math.sin(rad), C - r * Math.cos(rad)];
  }
  function arc(a0: number, a1: number) {
    const [x0, y0] = pt(a0), [x1, y1] = pt(a1);
    return `M${x0} ${y0}A${R} ${R} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1} ${y1}`;
  }

  const unit = $derived(listed ? 1 : param.step > 0 ? param.step : (param.max - param.min) / 100);

  let startY = 0, startV = 0;
  function down(e: PointerEvent) {
    if (e.button !== 0) return;
    (e.currentTarget as Element).setPointerCapture(e.pointerId);
    startY = e.clientY;
    startV = param.value;
    held = true;
    onhold(true);
  }
  function move(e: PointerEvent) {
    if (!held) return;
    onchange(dragged(param, startV, startY - e.clientY, e.shiftKey));
  }
  function up(e: PointerEvent) {
    if (!held) return;
    (e.currentTarget as Element).releasePointerCapture(e.pointerId);
    held = false;
    onhold(false);
  }
  function wheel(e: WheelEvent) {
    e.preventDefault();
    onchange(notched(param, param.value, e.deltaY < 0 ? 1 : -1, e.shiftKey));
  }
  function key(e: KeyboardEvent) {
    const d = e.key === 'ArrowUp' || e.key === 'ArrowRight' ? 1 : e.key === 'ArrowDown' || e.key === 'ArrowLeft' ? -1 : 0;
    if (d) {
      e.preventDefault();
      onchange(param.value + d * unit * (e.shiftKey ? 10 : 1));
    }
  }
  // ---------------------------------------------------------------- a value typed in (double click on it)
  let typing = $state(false);
  let draft = $state('');
  function startTyping() {
    draft = typed ? typed.text : valueText(param.value);
    typing = true;
  }
  function takeFocus(node: HTMLInputElement) {
    node.focus();
    node.select();
  }
  /** Enter or leaving the field: the number typed, if it is one (out of range: the nearest end) */
  function commitTyped() {
    if (!typing) return;
    typing = false;
    const got = readTyped(draft);
    if (!got) return;
    if (typed) typed.set(got.n, got.unit);
    else onchange(Math.min(param.max, Math.max(param.min, got.n)));
  }
  function typedKey(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      e.preventDefault();
      commitTyped();
    } else if (e.key === 'Escape') {
      e.stopPropagation();                  // not the window's Escape (which drops the selection)
      typing = false;
    }
  }

  let anchor = $state<HTMLButtonElement>();
  function pick(i: number) {
    onchange(i);
    close();
  }
  function close(refocus = false) {
    open = false;
    if (refocus) anchor?.focus();
  }
  /** the list opens on the chosen option */
  function focusCurrent(list: HTMLElement) {
    const cur = list.querySelector<HTMLElement>('button.current') ?? list.querySelector<HTMLElement>('button');
    cur?.focus({ preventScroll: true });
    cur?.scrollIntoView({ block: 'center' });
  }
  function listKey(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.stopPropagation();                  // not the window's Escape (which drops the selection)
      close(true);
    } else if (e.key === 'Tab') {
      close();
    } else {
      moveFocus(e.currentTarget as HTMLElement, e);
    }
  }
</script>

<!-- a knob in its card: the name and its marks (a modulator moves it, the scenes differ), the dial, the value, a note -->
<div class="knob" class:held>
  <div class="top" class:roomc={!!onscene && param.scene}>
    <span class="name" title={param.name}>{param.name}</span>
    {#if onfill}
      <button class="chip fill" onclick={onfill}
              title={t('params.scene_fill_title', { n: active + 1 })} aria-label={t('params.scene_fill_title', { n: active + 1 })}>=</button>
    {/if}
    {#if onscene}
      <button class="chip scene" class:on={param.scene} aria-pressed={param.scene} onclick={onscene}
              title={param.scene ? t('params.scene_on_title') : t('params.scene_off_title')}>C</button>
    {/if}
  </div>
  <div class="dial" role="slider" tabindex="0" aria-label={param.name} aria-valuetext={param.text}
       aria-valuemin={param.min} aria-valuemax={param.max} aria-valuenow={param.value}
       onpointerdown={down} onpointermove={move} onpointerup={up} onpointercancel={up}
       ondblclick={onreset} onwheel={wheel} onkeydown={key}>
    <svg width={SIZE} height={SIZE} viewBox="0 0 {SIZE} {SIZE}">
      <path d={arc(-135, 135)} class="track" />
      {#if frac > 0.002}<path d={arc(-135, angle)} stroke={color} class="value" />{/if}
      <circle cx={C} cy={C} r={R - 7} class="cap" />
      <g class="turn" class:eased={!!swept} style:transform="rotate({angle}deg)" style:transform-origin="{C}px {C}px">
        <line x1={C} y1={C - R + 20} x2={C} y2={C - R + 9} class="pointer" />
      </g>
      {#if param.scene && !onscene}<circle cx={C} cy={SIZE - 6} r="2.5" fill="var(--accent)"><title>{t('params.scene_param')}</title></circle>{/if}
      {#if scenes}
        <!-- each scene's value: a tick outside the dial, the scene that plays brighter -->
        {#each scenes as v, n (n)}
          <line x1={pt(deg(v), R + 5)[0]} y1={pt(deg(v), R + 5)[1]} x2={pt(deg(v), R + 10)[0]} y2={pt(deg(v), R + 10)[1]}
                class="tick" class:cur={n === active}><title>C{n + 1}: {valueText(v)}</title></line>
        {/each}
      {/if}
      {#if swept && mod}
        <!-- the range the modulator sweeps; the pointer shows where it is now (sampled ten times a second, eased) -->
        <path d={outer(swept[0], Math.max(swept[1], swept[0] + 0.5))} class="sweep" stroke={color}>
          <title>{t('params.mod_title', { n: mod.mod + 1, from: valueText(mod.off), to: valueText(mod.on) })}</title>
        </path>
      {/if}
    </svg>
  </div>
  {#if listed}
    <button class="text listed" bind:this={anchor} onclick={() => (open = !open)} aria-haspopup="listbox"
            aria-expanded={open} title={param.text}>
      {param.text}
    </button>
    {#if open && anchor}
      <!-- svelte-ignore a11y_no_noninteractive_element_interactions -->
      <ul class="options" role="listbox" aria-label={param.name} onkeydown={listKey}
          use:floating={{ anchor, onclose: () => close() }} use:focusCurrent>
        {#each param.options as o, i (i)}
          {#if o}
            <li role="option" aria-selected={Math.round(param.value) === i}>
              <button class:current={Math.round(param.value) === i} onclick={() => pick(i)}
                      style:--c={color}>{o}</button>
            </li>
          {/if}
        {/each}
      </ul>
    {/if}
  {:else if typing}
    <input class="text typed" bind:value={draft} use:takeFocus onkeydown={typedKey} onblur={commitTyped}
           spellcheck="false" autocomplete="off" aria-label={t('params.type_aria', { name: param.name })} />
  {:else}
    <!-- svelte-ignore a11y_no_static_element_interactions -->
    <span class="text value" ondblclick={startTyping} title={t('params.type_title')}>{param.text}</span>
  {/if}
  <span class="note" title={note}>
    {#if swept && mod}<i class="mchip">{t('params.mod_chip', { n: mod.mod + 1 })}</i>{/if}{note}
  </span>
</div>

<style>
  .knob {
    position: relative;
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 4px;
    flex: 1 1 0;
    min-width: 106px;
    max-width: 190px;
    padding: 12px 12px 12px;
    border-radius: 12px;
    background: var(--surface);
  }
  .top { align-self: stretch; display: flex; align-items: center; gap: 4px; height: 22px; }
  .top.roomc { padding-right: 26px; }               /* the scene switch, lit, sits over the row's end */
  .name {
    flex: 1;
    min-width: 0;
    font: 500 14px/1.2 var(--f-display);
    color: var(--second);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .held .name { color: var(--primary); }
  .chip {
    flex: none;
    height: 22px;
    min-width: 22px;
    padding: 0 7px;
    border-radius: 11px;
    display: grid;
    place-items: center;
    background: var(--picked);
    color: var(--primary);
    font: 600 12px/1 var(--f-display);
    white-space: nowrap;
  }
  button.chip { font-size: 13px; font-weight: 700; transition: background 0.15s, color 0.15s, opacity 0.15s; }
  button.chip:hover { background: var(--edge); }
  /* the scene switch (KNOBS IN SCENE): shown on pointing at the card, or while it is on */
  .scene { position: absolute; top: 12px; right: 10px; opacity: 0; background: var(--raised); color: var(--second); }
  .knob:hover .scene, .scene:focus-visible, .scene.on { opacity: 1; }
  .scene.on, .scene.on:hover { background: var(--accent); color: var(--on-fill); }
  .dial { position: relative; cursor: ns-resize; border-radius: 50%; touch-action: none; }
  .track { fill: none; stroke: var(--raised); stroke-width: 5; stroke-linecap: round; }
  .value { fill: none; stroke-width: 5; stroke-linecap: round; }
  .cap { fill: var(--sunk); }
  .pointer { stroke: var(--primary); stroke-width: 2.5; stroke-linecap: round; }
  .tick { stroke: var(--mid); stroke-width: 2; stroke-linecap: round; }
  .tick.cur { stroke: var(--primary); }
  .sweep { fill: none; stroke-width: 2; stroke-linecap: round; opacity: 0.55; }
  .turn.eased { transition: transform 0.1s linear; }
  @media (prefers-reduced-motion: reduce) { .turn.eased { transition: none; } }
  .text {
    max-width: 100%;
    font: 600 20px/26px var(--f-display);
    color: var(--primary);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    padding: 0 6px;
    border-radius: 8px;
  }
  .held .text { color: var(--accent); }
  /* the value: a double click types one in, in a field of the same line (the card keeps its height) */
  .text.value { cursor: text; }
  .text.value:hover { background: var(--raised); }
  .typed {
    width: min(100%, 112px);
    height: 26px;
    border: 0;
    outline: none;
    text-align: center;
    background: var(--sunk);
    box-shadow: inset 0 0 0 1.5px var(--accent);
    font-variant-numeric: tabular-nums;
    user-select: text;
  }
  /* a value from a list (a type, a model): smaller, and a button that opens the list */
  .listed { font-size: 16px; line-height: 26px; padding: 0 10px; background: var(--raised); border-radius: 13px; }
  .listed:hover { background: var(--picked); }
  .mchip {
    margin-right: 5px;
    padding: 1px 6px;
    border-radius: 8px;
    background: var(--picked);
    color: var(--primary);
    font: 600 12px/14px var(--f-display);
    font-style: normal;
  }
  .note {
    height: 16px;
    max-width: 100%;
    font: 500 13px/16px var(--f-display);
    color: var(--quiet);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  /* placed by floating() (lib/floating.ts), in <body>: the knob row clips what sits inside it */
  .options {
    position: fixed;
    z-index: 40;
    list-style: none;
    margin: 0;
    padding: 6px;
    min-width: 170px;
    max-width: 300px;
    overflow-y: auto;
    overscroll-behavior: contain;
    animation: pop 0.16s var(--ease-out);
    background: var(--raised);
    border-radius: var(--r-md);
    box-shadow: var(--float-shadow);
  }
  .options button {
    display: block;
    width: 100%;
    text-align: left;
    padding: 7px 10px;
    border-radius: 8px;
    font: 500 15px/1.3 var(--f-display);
    color: var(--primary);
  }
  .options button:hover, .options button:focus-visible { background: var(--picked); outline: none; }
  .options button.current { color: var(--c); background: var(--sunk); font-weight: 600; }
  .options button.current:focus-visible { box-shadow: inset 0 0 0 1.5px var(--c); }
  @keyframes pop { from { opacity: 0; } }
  @media (prefers-reduced-motion: reduce) { .options { animation: none; } }
</style>