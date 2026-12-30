// The community's effects (wvlib): the site's list, the search and the effect being installed.
//
// The list is a network call on the Python side (waveod_studio/wvstore.py), made outside the pedal's queue
// (studio.direct): a slow site never blocks the pedal, and reading the list needs no pedal at all. Installing
// writes the pedal's flash, so it goes through the queue with the progress box; "install and try" then puts the
// module in the edited preset through studio.placeModel.

import { errorText } from './api';
import { effects } from './fx.svelte';
import { menuInfo } from './menus';
import { t } from './i18n.svelte';
import { studio } from './store.svelte';
import type { FxLibrary, FxModule, ModulePick, WvlibItem } from './types';

/** the site tags Clone as CLONE; the pedal's library and the Studio say CLN */
const tag = (menu: string) => (menu === 'CLONE' ? 'CLN' : menu);
/** the way back: /api/effects accepts only the site's own menu ids */
const siteTag = (menu: string) => (menu === 'CLN' ? 'CLONE' : menu);

class Wvlib {
  items = $state<WvlibItem[]>([]);
  menus = $state<Record<string, number>>({});     // items per menu, whatever the search
  total = $state(0);                              // the list's size for the search and menu now
  q = $state('');
  menu = $state('');                              // the menu's tag; '' = all
  loading = $state(false);
  error = $state('');
  picked = $state<string | null>(null);           // the chosen effect's slug
  picks = $state<ModulePick[] | null>(null);      // the confirmation sheet's picks
  test = $state(false);                           // "install and try" (the second button)
  previewing = $state(false);                     // the sheet does not open again while one is being checked
  private loaded = false;
  private seq = 0;                                // the latest read: an older answer is dropped
  private typing: ReturnType<typeof setTimeout> | null = null;

  get item(): WvlibItem | null {
    return this.items.find((x) => x.slug === this.picked) ?? null;
  }

  /** the library's size, whatever the filter now (the "All" chip) */
  get all(): number {
    return Object.values(this.menus).reduce((n, x) => n + x, 0);
  }

  /** the screen is shown: the list read once (Reload reads it again) */
  async enter() {
    if (this.loaded) return;
    this.loaded = true;
    await this.load();
  }

  async load() {
    if (this.typing) { clearTimeout(this.typing); this.typing = null; }   // a reload now, not the old search
    const seq = ++this.seq;
    this.loading = true;
    this.error = '';
    try {
      const r = await studio.direct((b) => b.wvlibList(this.q.trim(), siteTag(this.menu)));
      if (seq !== this.seq) return;
      const items = r.items.map((x) => ({ ...x, menu: tag(x.menu) }));
      const menus: Record<string, number> = {};
      for (const [k, n] of Object.entries(r.menus)) menus[tag(k)] = (menus[tag(k)] ?? 0) + n;
      this.items = items;
      this.menus = menus;
      this.total = r.total;
      if (!items.some((x) => x.slug === this.picked)) this.picked = items[0]?.slug ?? null;
    } catch (e) {
      if (seq !== this.seq) return;
      this.items = [];
      this.menus = {};
      this.total = 0;
      this.picked = null;
      this.error = errorText(e);
    } finally {
      if (seq === this.seq) this.loading = false;
    }
  }

  /** a typed search: the list follows a moment after the last key */
  search(text: string) {
    this.q = text;
    if (this.typing) clearTimeout(this.typing);
    this.typing = setTimeout(() => { this.typing = null; void this.load(); }, 250);
  }

  /** a menu chip ('' = all); the search is not touched */
  filter(menu: string) {
    if (menu === this.menu) return;
    this.menu = menu;
    if (this.typing) { clearTimeout(this.typing); this.typing = null; }
    void this.load();
  }

  /** check the chosen effect's file and open the sheet; `test` also places it in the edited preset */
  async preview(test: boolean) {
    const x = this.item;
    if (!x || this.previewing) return;
    this.test = test;
    this.previewing = true;
    try {
      // the sheet says "novo"/"substitui" from the pedal's library: read it when this tab is the first to need it
      await effects.enter();
      const p = await studio.direct((b) => b.wvlibPreview(x.slug, x.fileName));
      this.picks = [p];
    } catch (e) {
      studio.say(errorText(e), 'error');
    } finally {
      this.previewing = false;
    }
  }

  /** the sheet's primary: write the module to the pedal's library (and, for "install and try", into a block) */
  async install() {
    // the sheet shows this pick: install exactly it, whatever the list does while the sheet is open
    const pick = this.picks?.[0];
    const slug = pick?.slug;
    if (!pick || !slug || pick.error) return;
    const test = this.test;
    this.picks = null;
    let r: { library: FxLibrary; module: FxModule };
    try {
      r = await studio.callLong(t('fx.writing'), (b) => b.wvlibInstall(slug));
    } catch (e) {
      studio.say(errorText(e), 'error');
      return;
    }
    const mod = r.module;
    // the effects store now has the library just written: its next sheet says "substitui"
    effects.lib = r.library;
    if (!r.library.modules.some((m) => m.id === effects.picked)) effects.picked = r.library.modules[0]?.id ?? null;
    const name = pick.name ?? mod.name;
    const menu = pick.menu ?? mod.menu;
    studio.libraryGen++;
    studio.reloadEditors();                       // (the editor of a package it replaced is gone)
    try {
      if (menu >= 0) await studio.reloadCatalogs([menu]);
      if (!test) {
        studio.say(t('fx.installed', { names: name }));
        return;
      }
      const named = menuInfo(menu).name;
      if (menu < 0) {
        studio.say(t('wvlib.not_placed', { name, menu: named }), 'error');
        return;
      }
      let hit = studio.catalogs[menu]?.find((i) => i.id === mod.id);
      if (!hit) {                                   // a stale catalog: one more read before giving up
        await studio.reloadCatalogs([menu]);
        hit = studio.catalogs[menu]?.find((i) => i.id === mod.id);
      }
      if (!hit) {
        studio.say(t('wvlib.not_placed', { name, menu: named }), 'error');
        return;
      }
      const slot = await studio.placeModel(menu, hit.index);
      if (slot === 'full') {                        // the module is on the flash, there is no block for it
        studio.say(t('wvlib.full', { name }), 'error');
        return;
      }
      if (slot === 'refused') {                     // never say "placed" when the pedal did not take it
        studio.say(t('wvlib.not_placed', { name, menu: named }), 'error');
        return;
      }
      const blk = studio.rig?.blocks.find((b) => b.slot === slot);
      if (blk && !blk.on) await studio.toggle(slot);
      await studio.select({ kind: 'block', slot });
      studio.say(t('wvlib.placed', { name }));
    } catch {
      // the module is on the pedal's flash: never claim it is in a block
      studio.say(t('wvlib.not_placed', { name, menu: menuInfo(menu).name }), 'error');
    }
  }
}

export const wvlib = new Wvlib();
