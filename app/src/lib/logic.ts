// The app's small decisions, kept apart from React so they can be tested
// with plain Node: reading the TV's QR code, turning typing into what the
// TV gets, swipes into arrow presses, and times into text.

import { HOST_RE } from './api.ts';
import type { LibItem, UpdateStatus } from './api.ts';

/** What the TV's QR code says: the box's address and the pairing code. */
export type Pairing = { host: string; code: string };

/**
 * The TV's "Connect a phone" code is the web page's address with the code
 * after it: http://192.168.1.40:8080/#pair=abcd2345. (reely://pair?h=&c=
 * is read too, for a later TV that writes that.) null for anything else.
 */
export function parsePairingQr(text: string): Pairing | null {
  const trimmed = text.trim();
  let m = /^http:\/\/([^/#?\s]+)\/?(?:\?[^#]*)?#(?:.*&)?pair=([a-z0-9]{8})(?:&.*)?$/.exec(trimmed);
  if (m) {
    const host = m[1].includes(':') && !m[1].endsWith(']') ? m[1] : `${m[1]}:80`;
    return HOST_RE.test(host) ? { host, code: m[2] } : null;
  }
  m = /^reely:\/\/pair\?(.*)$/.exec(trimmed);
  if (m) {
    const q = new URLSearchParams(m[1]);
    const host = q.get('h') ?? '';
    const code = q.get('c') ?? '';
    return HOST_RE.test(host) && /^[a-z0-9]{8}$/.test(code) ? { host, code } : null;
  }
  return null;
}

/** An address typed by hand: "192.168.1.40", "reely.local:8080", "http://x:8080/". */
export function normalizeHost(input: string): string | null {
  let s = input.trim().replace(/^https?:\/\//i, '').replace(/\/.*$/, '');
  if (!s) return null;
  if (!/:\d+$/.test(s) || (s.startsWith('[') && s.endsWith(']'))) s = `${s}:8080`;
  return HOST_RE.test(s) ? s : null;
}

/**
 * Typing on the phone, as the TV gets it: the text field holds what was
 * typed so far; each change becomes backspaces for what went, then the new
 * text. Only the changed tail is sent.
 */
export function textChange(before: string, after: string): { backspaces: number; insert: string } {
  let p = 0;
  while (p < before.length && p < after.length && before[p] === after[p]) p++;
  return { backspaces: before.length - p, insert: after.slice(p) };
}

export type Direction = 'up' | 'down' | 'left' | 'right';

/** Movement under this many points is a tap, not a swipe. */
export const SWIPE_MIN = 22;
/** Each further this-many points of the same swipe moves one more step. */
export const SWIPE_STEP = 70;

/** A swipe on the pad: which way, and how many steps (1-5). null for a tap. */
export function swipe(dx: number, dy: number): { direction: Direction; steps: number } | null {
  const ax = Math.abs(dx);
  const ay = Math.abs(dy);
  const distance = Math.max(ax, ay);
  if (distance < SWIPE_MIN) return null;
  const direction: Direction = ax > ay ? (dx > 0 ? 'right' : 'left') : (dy > 0 ? 'down' : 'up');
  const steps = Math.min(5, 1 + Math.floor((distance - SWIPE_MIN) / SWIPE_STEP));
  return { direction, steps };
}

/** A tap on the round pad: the OK button in the middle, or an arrow around it. */
export function tapZone(x: number, y: number, size: number): Direction | 'ok' {
  const r = size / 2;
  const dx = x - r;
  const dy = y - r;
  if (Math.hypot(dx, dy) < r * 0.38) return 'ok';
  return Math.abs(dx) > Math.abs(dy) ? (dx > 0 ? 'right' : 'left') : (dy > 0 ? 'down' : 'up');
}

/** 4321 → "1:12:01", 75 → "1:15". */
export function clock(seconds: number): string {
  const s = Math.max(0, Math.floor(Number.isFinite(seconds) ? seconds : 0));
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const sec = String(s % 60).padStart(2, '0');
  return h > 0 ? `${h}:${String(m).padStart(2, '0')}:${sec}` : `${m}:${sec}`;
}

/** A track's line in the picker: "English · Dolby Atmos 7.1". */
export function trackLine(t: { label: string; detail: string }): string {
  return [t.label, t.detail].filter(Boolean).join(' · ');
}

/**
 * The phone's volume buttons, read through the phone's own volume: it's
 * kept at the middle, and every change from there is one step up or down
 * for the TV. A change back to the middle is our own reset.
 */
export const VOLUME_HOME = 0.5;
export function volumeStep(value: number): -1 | 0 | 1 {
  if (Math.abs(value - VOLUME_HOME) < 0.01) return 0;
  return value > VOLUME_HOME ? 1 : -1;
}

/** What the remote's update line says, and what its button does. */
export type UpdateLine = { text: string; action?: { title: string; does: 'install' | 'restart' | 'retry' }; busy?: boolean };

export function updateLine(u: UpdateStatus | null): UpdateLine | null {
  if (!u || !u.supported) return null;
  if (u.step === 'restarting') return { text: 'The box is restarting…', busy: true };
  if (u.state === 'working') {
    const what = u.step === 'downloading' ? 'Downloading' : 'Installing';
    return { text: `${what} updates… ${Math.max(0, Math.min(100, u.percent ?? 0))}%`, busy: true };
  }
  if (u.state === 'failed') {
    return { text: `The update didn't work${u.message ? `: ${u.message}` : '.'}`, action: { title: 'Try again', does: 'retry' } };
  }
  if (u.reboot) return { text: 'Updated. Restart the box to finish.', action: { title: 'Restart', does: 'restart' } };
  if (u.available) {
    const more = u.others ? ` and ${u.others} other update${u.others === 1 ? '' : 's'}` : '';
    return { text: `reely ${u.available}${more} ready to install.`, action: { title: 'Update', does: 'install' } };
  }
  if (u.others) {
    return { text: `${u.others} system update${u.others === 1 ? '' : 's'} ready to install.`, action: { title: 'Update', does: 'install' } };
  }
  return null;
}

/** 7500 → "2h 5m", 2700 → "45m". */
export function runtime(seconds: number): string {
  const m = Math.round((Number.isFinite(seconds) ? seconds : 0) / 60);
  if (m <= 0) return '';
  return m >= 60 ? `${Math.floor(m / 60)}h ${m % 60}m` : `${m}m`;
}

/** "1995 · R · 2h 50m" (what's known of it). */
export function factsLine(item: Pick<LibItem, 'year' | 'rating' | 'runtimeSeconds'>): string {
  return [item.year ? String(item.year) : '', item.rating ?? '', runtime(item.runtimeSeconds)]
    .filter(Boolean).join(' · ');
}

/** "Ends at 22:41" for what's left of it, from now. */
export function endsAt(item: Pick<LibItem, 'runtimeSeconds' | 'resumeSeconds'>, now = new Date()): string {
  const left = Math.max(0, item.runtimeSeconds - (item.resumeSeconds || 0));
  if (left <= 0) return '';
  const end = new Date(now.getTime() + left * 1000);
  return `Ends at ${String(end.getHours()).padStart(2, '0')}:${String(end.getMinutes()).padStart(2, '0')}`;
}

/** An episode's line under its title: watched, minutes left, or its length. */
export function episodeLine(e: Pick<LibItem, 'played' | 'progress' | 'runtimeSeconds' | 'resumeSeconds'>): string {
  if (e.played) return 'Watched';
  if (e.progress > 0 && e.runtimeSeconds > 0) {
    const left = runtime(e.runtimeSeconds - e.resumeSeconds);
    return left ? `${left} left` : '';
  }
  return runtime(e.runtimeSeconds);
}

/** The big button: "Resume · 1:12:05" or "Play", and for a series its next episode. */
export function playLabel(item: Pick<LibItem, 'type' | 'resumeSeconds' | 'season' | 'index'>): string {
  const ep = item.type === 'Episode' && item.season !== undefined && item.index !== undefined
    ? ` S${item.season} E${item.index}` : '';
  return item.resumeSeconds > 5 ? `Resume${ep} · ${clock(item.resumeSeconds)}` : `Play${ep}`;
}
