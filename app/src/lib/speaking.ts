// Sending what the microphone hears to the box while somebody is still
// speaking: in order, one request at a time, and whatever piled up during a
// request goes with the next one. Without React or a microphone, for the tests.

import type { RoomState, VoiceAnswer } from './api.ts';

export type Piece = { data: ArrayBuffer; sampleRate: number; channels: number };
type Way = {
  start: (rate: number) => Promise<number>;
  sound: (id: number, base64: string) => Promise<unknown>;
  stop: (id: number) => Promise<VoiceAnswer>;
  drop: (id: number) => Promise<unknown>;
};

const LETTERS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
export function toBase64(bytes: Uint8Array): string {
  const out: string[] = [];
  for (let i = 0; i < bytes.length; i += 3) {
    const n = (bytes[i] << 16) | ((bytes[i + 1] ?? 0) << 8) | (bytes[i + 2] ?? 0);
    out.push(LETTERS[n >> 18], LETTERS[(n >> 12) & 63],
      i + 1 < bytes.length ? LETTERS[(n >> 6) & 63] : '=', i + 2 < bytes.length ? LETTERS[n & 63] : '=');
  }
  return out.join('');
}

/** 16-bit sound as one channel: of two, the first. */
export function mono({ data, channels }: Piece): Uint8Array {
  if (channels < 2) return new Uint8Array(data);
  const all = new Int16Array(data, 0, data.byteLength >> 1);
  const one = new Int16Array(Math.floor(all.length / channels));
  for (let i = 0; i < one.length; i++) one[i] = all[i * channels];
  return new Uint8Array(one.buffer);
}

/** How loud it is, 0 to 1, for the moving bars. */
export function loudness({ data }: Piece): number {
  const s = new Int16Array(data, 0, data.byteLength >> 1);
  if (s.length === 0) return 0;
  let sum = 0;
  for (const v of s) sum += v * v;
  const db = 20 * Math.log10(Math.max(1, Math.sqrt(sum / s.length)) / 32768);
  return Math.min(1, Math.max(0, (db + 55) / 40));
}

export class Speaking {
  private way: Way;
  private waiting: Uint8Array[] = [];
  private id = 0;
  private busy: Promise<void> | null = null;
  private over = false;
  private failed: unknown = null;

  constructor(way: Way) { this.way = way; }

  add(piece: Piece) {
    if (this.over || this.failed) return;
    this.waiting.push(mono(piece));
    this.busy ??= this.send(piece.sampleRate).catch((e) => { this.failed = e; }).finally(() => { this.busy = null; });
  }

  private async send(rate: number) {
    if (!this.id) this.id = await this.way.start(rate);
    while (this.waiting.length > 0) {
      const pieces = this.waiting.splice(0);
      const all = new Uint8Array(pieces.reduce((n, p) => n + p.length, 0));
      let at = 0;
      for (const p of pieces) { all.set(p, at); at += p.length; }
      await this.way.sound(this.id, toBase64(all));
    }
  }

  /** They let go: what came of it. null when nothing was recorded. */
  async finish(): Promise<VoiceAnswer | null> {
    this.over = true;
    while (this.busy) await this.busy;
    if (this.failed) {
      if (this.id) this.way.drop(this.id).catch(() => {});
      throw this.failed;
    }
    return this.id ? this.way.stop(this.id) : null;
  }

  async cancel() {
    this.over = true;
    this.waiting = [];
    while (this.busy) await this.busy;
    if (this.id) await this.way.drop(this.id).catch(() => {});
  }
}

const PIECE_S = 0.2;             // how much goes at once: less is quicker, more is easier on the battery
const KEEP_S = 5;                // after a hiccup in the Wi-Fi, older sound isn't worth sending
const TRIES = 6;

/** Hands-free: the sound goes on and on, until stop(). */
export class RoomSound {
  private way: Pick<Way, 'start' | 'drop'> & { sound: (id: number, base64: string) => Promise<RoomState> };
  private tell: (s: RoomState) => void;
  private pause: number;
  private waiting: Uint8Array[] = [];
  private size = 0;
  private id = 0;
  private busy: Promise<void> | null = null;
  private over = false;

  constructor(way: RoomSound['way'], tell: (s: RoomState) => void, pause = 700) {
    this.way = way;
    this.tell = tell;
    this.pause = pause;
  }

  add(piece: Piece) {
    if (this.over) return;
    const sound = mono(piece);
    this.waiting.push(sound);
    this.size += sound.length;
    const second = piece.sampleRate * 2;
    while (this.size > KEEP_S * second) this.size -= this.waiting.shift()!.length;
    if (this.size < PIECE_S * second || this.busy) return;
    this.busy = this.send(piece.sampleRate).finally(() => { this.busy = null; });
  }

  private async send(rate: number) {
    const all = new Uint8Array(this.size);
    let at = 0;
    for (const p of this.waiting.splice(0)) { all.set(p, at); at += p.length; }
    this.size = 0;
    const sound = toBase64(all);
    for (let n = 1; !this.over; n++) {
      try {
        if (!this.id) this.id = await this.way.start(rate);
        const state = await this.way.sound(this.id, sound);
        if (this.over) return;
        if (!state.on) this.over = true;
        this.tell(state);
        return;
      } catch (e) {
        if (this.over) return;
        // Starting is answered with a reason; sound can get lost in the Wi-Fi.
        if (!this.id || n >= TRIES) {
          this.over = true;
          this.tell({ on: false, error: e instanceof Error ? e.message : String(e) });
          return;
        }
        await new Promise((r) => setTimeout(r, this.pause));
      }
    }
  }

  async stop() {
    this.over = true;
    this.waiting = [];
    if (this.busy) await this.busy;
    if (this.id) await this.way.drop(this.id).catch(() => {});
  }
}

export type HandsFree = { woke: number; missed: number; wrong: number; seconds: number };

/** What the test says, in words. */
export function verdict({ woke, missed, wrong, seconds }: HandsFree, name: string): string {
  const heard = Math.max(0, woke - wrong), said = heard + missed;
  if (said + wrong === 0) return `Start it again, and say “${name}” a few times while a film plays.`;
  const often = wrong > 1 && wrong / Math.max(seconds / 3600, 0.25) > 2;
  if (often) return 'It reacted to the film too often. Try it once more with the phone closer to you and further from the TV.';
  if (said < 5) return `Say “${name}” a few more times to get a fair picture.`;
  if (heard / said >= 0.85) return 'This works well in your room. Try it with a louder film as well.';
  return 'Try it once more with the phone closer to you, or with the film a little softer.';
}
