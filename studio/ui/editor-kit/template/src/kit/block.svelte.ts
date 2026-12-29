/**
 * The Studio's `host` (waveod-editor.d.ts) for Svelte components: main.ts hands it to the editor's components
 * (`mount(Editor, { target, context: withHost(host) })`), any of which gets it with theHost(); and the block as
 * Svelte state, where what a component reads is redrawn when it changes. Call these while a component is being set up.
 */
import { getContext } from 'svelte';
import type { Block, Host, Param } from './waveod-editor';

const HOST = Symbol('waveod editor host');

/** the context for mount(): the editor's components reach `host` through it */
export function withHost(host: Host): Map<unknown, unknown> {
  return new Map([[HOST, host]]);
}
/** the Studio's host */
export function theHost(): Host {
  return getContext<Host>(HOST);
}

/** the block: its parameters, the tempo, its name and state */
export function useBlock() {
  const host = theHost();
  let params = $state.raw<Param[]>(host.params());
  let tempo = $state(host.tempo());
  let block = $state.raw<Block>(host.block());
  $effect(() => {
    const off = [host.on('params', (p) => (params = p)), host.on('tempo', (t) => (tempo = t)), host.on('block', (b) => (block = b))];
    return () => off.forEach((f) => f());
  });
  return {
    get params() { return params; },
    get tempo() { return tempo; },
    get block() { return block; },
    /** parameter i's value (0 when the block has none there) */
    value: (i: number) => params[i]?.value ?? 0,
    set: (i: number, value: number) => host.set(i, value),
    hold: (on: boolean) => host.hold(on),
  };
}

/** the block as it runs: the first `size` bytes of its status, null when there is none. The pedal is asked while the
 *  component that called this is shown. */
export function useStatus(size: number) {
  const host = theHost();
  let bytes = $state.raw<Uint8Array | null>(null);
  $effect(() => host.status(size, (b) => (bytes = b)));
  return { get bytes() { return bytes; } };
}

/** A drag on an element, as a Svelte action: `move` at the press and at every move while the button is down, with the
 *  Studio told that a control is held. */
export function drag(move: (e: PointerEvent, node: HTMLElement) => void) {
  const host = theHost();
  return (node: HTMLElement) => {
    let id = -1;
    const down = (e: PointerEvent) => {
      if (e.button > 0 || id >= 0) return;
      id = e.pointerId;
      node.setPointerCapture(id);
      host.hold(true);
      move(e, node);
    };
    const moved = (e: PointerEvent) => { if (e.pointerId === id) move(e, node); };
    const up = (e: PointerEvent) => {
      if (e.pointerId !== id) return;
      id = -1;
      host.hold(false);
    };
    node.addEventListener('pointerdown', down);
    node.addEventListener('pointermove', moved);
    node.addEventListener('pointerup', up);
    node.addEventListener('pointercancel', up);
    return {
      destroy() {
        node.removeEventListener('pointerdown', down);
        node.removeEventListener('pointermove', moved);
        node.removeEventListener('pointerup', up);
        node.removeEventListener('pointercancel', up);
        if (id >= 0) host.hold(false);
      },
    };
  };
}
