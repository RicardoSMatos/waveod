// The effects screen's state: waveod's effect library on the pedal (protocol 5), the module shown, and module
// files on their way in.

import { errorText } from './api';
import { num, t } from './i18n.svelte';
import { studio } from './store.svelte';
import type { FxFate, FxLibrary, FxModule, ModulePick } from './types';

/** what is installed only after the user says so (waveod_studio/wvfxpkg.py: ASKS) */
const ASKS: FxFate[] = ['rebuilt', 'back', 'other', 'unknown', 'unnamed'];

/** the first editor protocol whose firmware shows the screen a module carries (docs/blocks.md) */
const SCREEN_PROTOCOL = 33;

class Effects {
  lib = $state<FxLibrary | null>(null);
  picked = $state<number | null>(null);         // module id
  picks = $state<ModulePick[] | null>(null);    // files chosen, before installing
  private readFor = -1;                         // the connection the library was read on
  private readGen = 0;                          // studio.libraryGen then (a pack installed modules since)
  private entering = false;                     // the read is on its way (two screens may ask at once)

  get module(): FxModule | null {
    return this.lib?.modules.find((m) => m.id === this.picked) ?? null;
  }

  /** the screen is shown: the library read once per connection (it changes only through this screen) */
  async enter() {
    const c = studio.link?.connections ?? 0;
    if (this.lib && this.readFor === c && this.readGen === studio.libraryGen) return;
    if (this.entering) return;                    // the call already on its way will fill it
    this.entering = true;
    try {
      const gen = studio.libraryGen;
      this.take(await studio.callLong(t('fx.reading'), (b) => b.library()));
      this.readFor = c;
      this.readGen = gen;
    } catch (e) {
      studio.say(errorText(e), 'error');
    } finally {
      this.entering = false;
    }
  }

  private take(lib: FxLibrary) {
    if (this.lib) void studio.reloadCatalogs();   // the grid's browser lists the modules: read its menus again
    this.lib = lib;
    if (!lib.modules.some((m) => m.id === this.picked)) this.picked = lib.modules[0]?.id ?? null;
  }

  async pick() {
    try {
      const p = await studio.call((b) => b.pickModules());
      if (p?.length) this.picks = p;
    } catch (e) {
      studio.say(errorText(e), 'error');
    }
  }

  /** the module installed with the same id, if any (a file replaces it) */
  installed(id: number | undefined) {
    return id === undefined ? null : this.lib?.modules.find((m) => m.id === id) ?? null;
  }

  /** what installing a pick does; without the backend's word (the library was not read), as the ids say */
  fate(p: ModulePick): FxFate {
    return p.fate || (this.installed(p.id) ? 'replace' : 'new');
  }
  asks(p: ModulePick) {
    return !p.error && ASKS.includes(this.fate(p));
  }

  /** the module has a screen for the pedal that this pedal's firmware is too old to show */
  hidesScreen(m: { screen?: boolean }) {
    return !!m.screen && (studio.hello?.protocol ?? SCREEN_PROTOCOL) < SCREEN_PROTOCOL;
  }

  /** whose the pedal's module `id` is: its uid, '' when it does not say, undefined when the library of this
   *  connection was not read (the chain screen does not read it for this) */
  uidOf(id: number): string | undefined {
    if (!this.lib || this.readFor !== (studio.link?.connections ?? 0)) return undefined;
    return this.lib.modules.find((m) => m.id === id)?.uid;
  }

  /** the picks the user left in: written, with their packages' editors kept on this computer */
  async install(good: ModulePick[]) {
    const paths = good.map((p) => p.path).filter((p): p is string => !!p);
    if (!paths.length) return;
    this.picks = null;
    try {
      const lib = await studio.callLong(t('fx.writing'), (b) => b.installModules(paths));
      this.take(lib);
      studio.reloadEditors();
      this.picked = good[good.length - 1].id ?? this.picked;
      if (lib.notes?.length) studio.say(lib.notes.join(' '), 'error');
      else studio.say(t('fx.installed', { names: good.map((p) => p.name).join(', ') }));
    } catch (e) {
      studio.say(errorText(e), 'error');
    }
  }

  async remove(m: FxModule) {
    const id = await studio.ask({
      title: t('fx.remove_title', { name: m.name }),
      text: t('fx.remove_text', { name: m.name }),
      actions: [{ id: 'go', label: t('common.remove'), kind: 'danger' }, { id: 'cancel', label: t('common.cancel') }],
    });
    if (id !== 'go') return;
    try {
      this.take(await studio.callLong(t('fx.writing'), (b) => b.removeModules([m.id])));
      studio.reloadEditors();
      studio.say(t('fx.removed', { name: m.name }));
    } catch (e) {
      studio.say(errorText(e), 'error');
    }
  }
}

/** a value as the pedal writes it: the parameter's printf format ('%.1f dB', 'x%.2f', '%.0f%%') */
export function fxValue(unit: string, v: number) {
  if (!unit) return Number.isInteger(v) ? String(v) : v.toFixed(2);
  return unit.replace(/%\.?(\d*)f/, (_, n) => v.toFixed(n === '' ? 6 : Number(n))).replace('%%', '%');
}

export function kb(n: number) {
  return n < 1024 ? `${n} B` : n < 100 * 1024 ? `${num(n / 1024, 1)} KB` : `${Math.round(n / 1024)} KB`;
}

export const effects = new Effects();
