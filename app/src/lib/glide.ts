// Swiping on the phone's remote, as on an Apple TV remote: the TV moves while
// the finger does. Plain arithmetic, without React, so it can be tested.
//
// - Slide: every `step` points is one step in that direction.
// - Hold still near the edge you slid towards: it keeps going.
// - Flick: a quick swipe adds a few steps at the end.
// - Tap: OK. Hold still a moment: the long press (the TV's menu).

import type { Direction } from './logic.ts';

export type Press = { key: Direction | 'ok' | 'menu'; count: number };

export const SPEEDS = { slow: 56, normal: 40, fast: 28 } as const;
export type Speed = keyof typeof SPEEDS;

const TAP = 10;             // points: less is a tap
const HOLD_MS = 500;        // a long press
const EDGE = 0.16;          // the edge zone, part of the width or height
const EDGE_WAIT_MS = 350;   // still at the edge this long: it starts to repeat
const REPEAT_MS = 150;
const FLICK = 0.9;          // points per millisecond
const MOST_PER_MOVE = 4;

export class Glide {
  private step: number;
  private size = { w: 1, h: 1 };
  private start = { x: 0, y: 0, t: 0 };
  private anchor = { x: 0, y: 0 };
  private last = { x: 0, y: 0, t: 0 };
  private still = 0;                    // since when the finger hasn't moved
  private trail: { x: number; y: number; t: number }[] = [];
  private moved = false;
  private held = false;
  private dir: Direction | null = null;
  private repeated = 0;
  private active = false;

  constructor(step: number = SPEEDS.normal) { this.step = step; }

  setStep(step: number) { this.step = step; }

  begin(x: number, y: number, t: number, w: number, h: number) {
    this.size = { w: Math.max(1, w), h: Math.max(1, h) };
    this.start = { x, y, t };
    this.anchor = { x, y };
    this.last = { x, y, t };
    this.still = t;
    this.trail = [{ x, y, t }];
    this.moved = this.held = false;
    this.dir = null;
    this.repeated = 0;
    this.active = true;
  }

  move(x: number, y: number, t: number): Press[] {
    if (!this.active || this.held) return [];
    if (Math.hypot(x - this.last.x, y - this.last.y) > 3) this.still = t;
    this.last = { x, y, t };
    this.trail = [...this.trail.filter((p) => t - p.t < 120), { x, y, t }];
    if (!this.moved && Math.hypot(x - this.start.x, y - this.start.y) > TAP) this.moved = true;
    const out: Press[] = [];
    for (let n = 0; n < MOST_PER_MOVE; n++) {
      const dx = x - this.anchor.x, dy = y - this.anchor.y;
      if (Math.max(Math.abs(dx), Math.abs(dy)) < this.step) break;
      if (Math.abs(dx) >= Math.abs(dy)) {
        this.dir = dx > 0 ? 'right' : 'left';
        this.anchor = { x: this.anchor.x + Math.sign(dx) * this.step, y };
      } else {
        this.dir = dy > 0 ? 'down' : 'up';
        this.anchor = { x, y: this.anchor.y + Math.sign(dy) * this.step };
      }
      add(out, this.dir);
    }
    if (out.length) this.repeated = 0;
    return out;
  }

  /** Called now and then while the finger is down: holding and the edge. */
  tick(t: number): Press[] {
    if (!this.active || this.held) return [];
    if (!this.moved) {
      if (t - this.start.t >= HOLD_MS) {
        this.held = true;
        return [{ key: 'menu', count: 1 }];
      }
      return [];
    }
    if (!this.dir || !this.atEdge(this.dir) || t - this.still < EDGE_WAIT_MS) return [];
    const due = Math.floor((t - this.still - EDGE_WAIT_MS) / REPEAT_MS) + 1;
    if (due <= this.repeated) return [];
    const count = due - this.repeated;
    this.repeated = due;
    return [{ key: this.dir, count }];
  }

  end(x: number, y: number, t: number): Press[] {
    if (!this.active) return [];
    const out = this.held ? [] : this.move(x, y, t);
    this.active = false;
    if (this.held) return [];
    if (!this.moved) return t - this.start.t < HOLD_MS ? [{ key: 'ok', count: 1 }] : [];
    const first = this.trail[0];
    if (!first || !this.dir || t - first.t < 16) return out;
    const along = this.dir === 'left' || this.dir === 'right' ? x - first.x : y - first.y;
    const sign = this.dir === 'right' || this.dir === 'down' ? 1 : -1;
    const speed = (along * sign) / (t - first.t);
    if (speed > FLICK) {
      for (let n = Math.min(6, 1 + Math.round((speed - FLICK) * 4)); n > 0; n--) add(out, this.dir);
    }
    return out;
  }

  cancel() { this.active = false; }

  private atEdge(d: Direction) {
    const { x, y } = this.last, { w, h } = this.size;
    return d === 'left' ? x < w * EDGE : d === 'right' ? x > w * (1 - EDGE) : d === 'up' ? y < h * EDGE : y > h * (1 - EDGE);
  }
}

function add(out: Press[], key: Direction) {
  const prev = out[out.length - 1];
  if (prev && prev.key === key) prev.count++;
  else out.push({ key, count: 1 });
}
