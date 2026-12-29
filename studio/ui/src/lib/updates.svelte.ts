// Newer waveod versions: the latest release on GitHub (webapp.Api.update_check) against this Studio and the
// pedal's firmware. Asked once when the window opens (the preference `updateCheck`, on unless turned off) and
// from the pedal screen; a newer version opens the update sheet once per window, unless the user skipped it
// (`updateSkip`). The pedal's update goes through the usual firmware sheet; the Studio's zip is downloaded by the
// browser.

import { version as STUDIO_VERSION } from '../../package.json';
import { errorText } from './api';
import { t } from './i18n.svelte';
import { pedal } from './pedal.svelte';
import { studio } from './store.svelte';
import type { Release } from './types';

const FIRST_CHECK_MS = 2500;        // after the window opened: the pedal's connection goes first

/** 'v0.4.1' / '0.4.1' -> [0, 4, 1]; null for a build between releases ('v0.4.1+5f4fb22.dirty') or anything else */
export function parseVersion(v: string | null | undefined): number[] | null {
  const m = /^v?(\d+)\.(\d+)\.(\d+)$/.exec((v ?? '').trim());
  return m ? m.slice(1).map(Number) : null;
}

/** a newer than b (both X.Y.Z), compared as numbers: 0.4.10 is newer than 0.4.9 */
export function newer(a: number[], b: number[]) {
  for (let i = 0; i < 3; i++) if (a[i] !== b[i]) return a[i] > b[i];
  return false;
}

class Updates {
  release = $state<Release | null>(null);
  checking = $state(false);
  error = $state('');                 // why the last check failed ('' when it did not)
  checked = $state(false);            // a check answered in this window
  auto = $state(true);                // look when the window opens
  skipped = $state('');               // the version the user skipped: no sheet by itself for it
  open = $state(false);               // the update sheet
  readonly studioVersion = STUDIO_VERSION;
  private poppedFor = '';             // the version the sheet opened by itself for, in this window

  /** the preferences, then the first check when it is on */
  async init() {
    const p = await studio.direct((b) => b.prefs()).catch(() => ({} as Record<string, unknown>));
    this.auto = p.updateCheck !== false;
    this.skipped = typeof p.updateSkip === 'string' ? p.updateSkip : '';
    if (this.auto) setTimeout(() => void this.check(false), FIRST_CHECK_MS);
  }

  /** the connected pedal's waveod ('' for none and the emulator, whose firmware is a file on this computer) */
  get pedalVersion() {
    const l = studio.link;
    return l?.phase === 'connected' && l.transport !== 'emulador' ? l.version : '';
  }
  /** the pedal runs a build of its own (between releases): not compared */
  get pedalOwnBuild() { return !!this.pedalVersion && !parseVersion(this.pedalVersion); }
  /** older than the latest release, whether or not its files are there yet */
  get pedalOlder() { return this.older(this.pedalVersion); }
  get studioOlder() { return this.older(this.studioVersion); }
  /** ... and the release has the file to update it with */
  get pedalNewer() { return this.pedalOlder && !!this.release?.firmware; }
  get studioNewer() { return this.studioOlder && !!this.release?.studio; }
  /** something here can be updated */
  get any() { return this.pedalNewer || this.studioNewer; }
  /** a newer release whose files GitHub is still building (the first minutes after it is published) */
  get pending() { return (this.pedalOlder || this.studioOlder) && !this.any; }

  private older(have: string) {
    const h = parseVersion(have), v = parseVersion(this.release?.version);
    return !!(h && v && newer(v, h));
  }

  /** ask GitHub; manual: the answer is shown even when there is nothing new (and a failure) */
  async check(manual: boolean) {
    if (this.checking) return;
    this.checking = true;
    this.error = '';
    try {
      this.release = await studio.direct((b) => b.updateCheck());
      this.checked = true;
      if (manual && this.any) this.open = true;
      else this.popUp();
    } catch (e) {
      if (manual) this.error = errorText(e);    // the automatic check stays quiet: no network is no news
    } finally {
      this.checking = false;
    }
  }

  /** the sheet by itself, once per version in this window, never over a question, a sheet or a long task;
   *  called again when the pedal (re)connects: its firmware may be the older one */
  popUp() {
    const r = this.release;
    if (!r || !this.any || r.version === this.skipped || r.version === this.poppedFor) return;
    if (studio.dialog || studio.progress || pedal.fw || studio.link?.phase === 'updating') return;
    this.poppedFor = r.version;
    this.open = true;
  }

  setAuto(on: boolean) {
    this.auto = on;
    void studio.direct((b) => b.setPrefs({ updateCheck: on })).catch(() => {});
    if (on && !this.checked) void this.check(false);
  }

  /** no sheet by itself for this version any more (the top bar still shows it) */
  skip() {
    const v = this.release?.version ?? '';
    this.skipped = v;
    this.open = false;
    void studio.direct((b) => b.setPrefs({ updateSkip: v })).catch(() => {});
  }

  /** the release's firmware downloaded and checked, then the usual sheet: what it rewrites, "I understand", write */
  async updatePedal() {
    this.open = false;
    try {
      const f = await studio.callLong(t('upd.downloading'), (b) => b.updateDownloadFirmware());
      pedal.fw = f;
      pedal.agree = false;
    } catch (e) {
      await studio.ask({ title: t('upd.download_failed'), text: errorText(e), actions: [{ id: 'ok', label: t('pedal.close') }] });
    }
  }

  /** the Studio's file for this computer, downloaded by the browser */
  async getStudio() {
    const r = this.release;
    if (!r) return;
    const end = { darwin: 'macos.zip', linux: 'linux-x86_64.AppImage' }[r.platform] ?? 'windows.zip';
    const file = `waveod-studio-${r.tag}-${end}`;
    try {
      await studio.direct((b) => b.openUrl(r.assets[file] ?? r.url));
      studio.say(t(r.platform === 'linux' ? 'upd.studio_how_linux' : 'upd.studio_how'));
    } catch (e) {
      studio.say(errorText(e), 'error');
    }
  }

  async openPage() {
    const r = this.release;
    if (r) await studio.direct((b) => b.openUrl(r.url)).catch((e) => studio.say(errorText(e), 'error'));
  }
}

export const updates = new Updates();
