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

// ---- the gamepad ------------------------------------------------------------

/** The box's button bits (as reely's gamepad helper has them). */
export const PAD_BIT = { up: 0, down: 1, left: 2, right: 3, a: 4, b: 5, x: 6, y: 7, l: 8, r: 9, select: 10, start: 11 } as const;
export type PadButton = keyof typeof PAD_BIT;

export type PadKey = { bit: PadButton; label: string; x: number; y: number; r: number; primary?: boolean };
export type PadRect = { bit: PadButton; label: string; x: number; y: number; w: number; h: number };
export type PadLayout = {
  dpad: { x: number; y: number; r: number };
  keys: PadKey[];          // round face buttons
  rects: PadRect[];        // shoulders, Select, Start
};

/**
 * Where everything sits on a landscape screen of w × h (below a top bar of
 * `top`), for the buttons the box says the console has: "a", "b", "x", "y",
 * "l", "r", or "bit:Label" (the Mega Drive's A B C are RetroArch's Y B A).
 */
export function padLayout(w: number, h: number, buttons: string[], top = 44): PadLayout {
  const area = h - top;
  const cy = top + area * 0.55;
  const r = Math.min(area * 0.3, w * 0.15);
  const dpad = { x: w * 0.2, y: cy, r };
  const parsed = buttons.map((b) => {
    const [bit, label] = b.split(':');
    return { bit: bit as PadButton, label: label ?? bit.toUpperCase() };
  }).filter((b) => b.bit in PAD_BIT);
  const face = parsed.filter((b) => b.bit !== 'l' && b.bit !== 'r');
  const fx = w * 0.8, kr = r * 0.34, o = r * 0.62;
  const at = (bit: PadButton, x: number, y: number): PadKey | null => {
    const b = face.find((f) => f.bit === bit);
    return b ? { bit, label: b.label, x, y, r: kr } : null;
  };
  let keys: (PadKey | null)[];
  if (face.length >= 4) {             // SNES: the diamond
    keys = [at('x', fx, cy - o), at('y', fx - o, cy), at('a', fx + o, cy), at('b', fx, cy + o)];
  } else if (face.length === 3) {     // Mega Drive: A B C in a rising arc, by their labels
    const order = [...face].sort((p, q) => p.label.localeCompare(q.label));
    keys = order.map((b, i) => ({ bit: b.bit, label: b.label, x: fx + (i - 1) * o * 1.15, y: cy + (1 - i) * o * 0.35, r: kr }));
  } else {                            // NES, Game Boy (Advance): B low left, A high right
    keys = [at('b', fx - o * 0.75, cy + o * 0.3), at('a', fx + o * 0.75, cy - o * 0.3)];
  }
  const faceKeys = keys.filter((k): k is PadKey => !!k);
  const primary = faceKeys.find((k) => k.bit === 'a') ?? faceKeys[faceKeys.length - 1];
  if (primary) primary.primary = true;

  const rects: PadRect[] = [];
  const sw = Math.min(w * 0.2, 170), sh = 38;
  // The shoulders in the top corners, like a controller's (the top bar's
  // title and Pause sit between them).
  if (parsed.some((b) => b.bit === 'l')) rects.push({ bit: 'l', label: 'L', x: 12, y: 4, w: sw, h: sh });
  if (parsed.some((b) => b.bit === 'r')) rects.push({ bit: 'r', label: 'R', x: w - 12 - sw, y: 4, w: sw, h: sh });
  const pw = Math.min(92, w * 0.13), ph = 34, py = h - ph - 8;
  rects.push({ bit: 'select', label: 'Select', x: w / 2 - pw - 8, y: py, w: pw, h: ph });
  rects.push({ bit: 'start', label: 'Start', x: w / 2 + 8, y: py, w: pw, h: ph });
  return { dpad, keys: faceKeys, rects };
}

/** How far past the D-pad's edge it still answers (a thumb slides off). */
export const PAD_REACH = 1.25;

/** Which bits a finger at (x, y) holds: the D-pad by angle (diagonals too), else the nearest button. */
export function padBitsAt(layout: PadLayout, x: number, y: number): number {
  const { dpad } = layout;
  const dx = x - dpad.x, dy = y - dpad.y;
  const dist = Math.hypot(dx, dy);
  if (dist <= dpad.r * PAD_REACH) {
    if (dist < dpad.r * 0.16) return 0;           // the middle: nothing
    const ax = Math.abs(dx), ay = Math.abs(dy);
    let bits = 0;
    if (ax > ay * 0.41) bits |= 1 << (dx < 0 ? PAD_BIT.left : PAD_BIT.right);
    if (ay > ax * 0.41) bits |= 1 << (dy < 0 ? PAD_BIT.up : PAD_BIT.down);
    return bits;
  }
  for (const rect of layout.rects) {
    const m = 10;   // a little slack around the small ones
    if (x >= rect.x - m && x <= rect.x + rect.w + m && y >= rect.y - m && y <= rect.y + rect.h + m)
      return 1 << PAD_BIT[rect.bit];
  }
  let best: PadKey | null = null, bestD = Infinity;
  for (const k of layout.keys) {
    const d = Math.hypot(x - k.x, y - k.y);
    if (d < bestD) { best = k; bestD = d; }
  }
  return best && bestD <= best.r * 1.5 ? 1 << PAD_BIT[best.bit] : 0;
}

/**
 * The first screen: the TV's tiles above the pad. Three tiles to a row where
 * there's room for them and a good pad; four (smaller) on a shorter phone.
 * If they still don't fit, the tiles scroll. All sizes in dp.
 */
export function homeLayout(width: number, height: number, tiles: number): {
  columns: number; tileWidth: number; tileHeight: number; tilesHeight: number; pad: number;
} {
  const gap = 10, label = 24, smallest = 190, between = 18;
  const make = (columns: number) => {
    const tileWidth = Math.floor((width - (columns - 1) * gap) / columns);
    const tileHeight = Math.round(tileWidth * 160 / 260);
    const rows = Math.ceil(tiles / columns);
    return { columns, tileWidth, tileHeight, tilesHeight: rows * (tileHeight + label) };
  };
  let grid = make(3);
  if (height - grid.tilesHeight - between < 220) grid = make(4);
  const tilesHeight = Math.min(grid.tilesHeight, Math.max(0, height - smallest - between));
  const pad = Math.max(smallest, Math.min(300, width - 40, height - tilesHeight - between));
  return { ...grid, tilesHeight, pad };
}

/** The list with the item at `from` moved to `to`. */
export function moved<T>(list: T[], from: number, to: number): T[] {
  const out = list.slice();
  out.splice(Math.max(0, Math.min(list.length - 1, to)), 0, ...out.splice(from, 1));
  return out;
}

const listed = (parts: string[]) =>
  parts.length < 2 ? parts.join('') : `${parts.slice(0, -1).join(', ')} and ${parts[parts.length - 1]}`;

/** What an app keeps, for "Remove from the home screen": '' when it's nothing of yours. */
export function keptShort(k: { channels: number; later: number; started: number }): string {
  return listed([k.channels ? 'your channels' : '', k.later ? 'Watch later' : '', k.started ? 'where you were' : ''].filter(Boolean));
}

/** The same, counted, for the question before it's all deleted. */
export function keptLong(k: { channels: number; later: number; started: number }): string {
  return listed([
    k.channels === 1 ? 'the channel you follow' : k.channels ? `the ${k.channels} channels you follow` : '',
    k.later === 1 ? 'the video in Watch later' : k.later ? `the ${k.later} videos in Watch later` : '',
    k.started ? `where you were in ${k.started} video${k.started === 1 ? '' : 's'}` : '',
  ].filter(Boolean));
}
