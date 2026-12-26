/// <reference types="node" />
import { test } from 'node:test';
import assert from 'node:assert/strict';

import { Glide } from '../src/lib/glide.ts';
import type { Press } from '../src/lib/glide.ts';
import { choose, DEFAULT_BUTTONS, readSetup } from '../src/lib/buttons.ts';

const W = 340, H = 300;
// A finger: [x, y, ms] one after the other, and moments the timer looks;
// what the TV gets, in order.
type Point = [number, number, number];
function run(points: Point[], step = 40, ticks: number[] = []): string {
  const g = new Glide(step);
  const out: Press[] = [];
  const [x0, y0, t0] = points[0];
  g.begin(x0, y0, t0, W, H);
  const events: { at: number; point?: Point }[] = [
    ...points.slice(1).map((point) => ({ at: point[2], point })),
    ...ticks.map((at) => ({ at })),
  ].sort((a, b) => a.at - b.at);
  for (const e of events) out.push(...(e.point ? g.move(e.point[0], e.point[1], e.at) : g.tick(e.at)));
  const last = points[points.length - 1];
  out.push(...g.end(last[0], last[1], Math.max(last[2], ...ticks) + 10));
  const merged: Press[] = [];
  for (const p of out) {
    const prev = merged[merged.length - 1];
    if (prev && prev.key === p.key) prev.count += p.count; else merged.push({ ...p });
  }
  return merged.map((p) => `${p.key}${p.count > 1 ? '×' + p.count : ''}`).join(' ');
}

test('a tap is OK, holding it the menu', () => {
  assert.equal(run([[170, 150, 0], [172, 151, 120]]), 'ok');
  assert.equal(run([[170, 150, 0], [171, 150, 100]], 40, [300, 520, 700]), 'menu');
  assert.equal(run([[170, 150, 0], [175, 152, 700]]), '');         // too long for a tap, no ticks: nothing
});

test('sliding: a step for every stretch, and back again', () => {
  // Slowly 130 points to the right: three steps.
  assert.equal(run([[100, 150, 0], [130, 151, 100], [160, 152, 200], [190, 152, 300], [230, 153, 400], [230, 153, 600]]), 'right×3');
  assert.equal(run([[150, 200, 0], [150, 150, 200], [151, 110, 400], [151, 110, 700]]), 'up×2');
  // Right, then back left without letting go.
  assert.equal(run([[100, 150, 0], [150, 150, 200], [190, 150, 400], [140, 150, 600], [100, 150, 800], [100, 150, 1000]]), 'right×2 left×2');
  // Slanted: the way it moves most.
  assert.equal(run([[100, 100, 0], [150, 125, 200], [150, 125, 500]]), 'right');
  // Slower setting: further for one step.
  assert.equal(run([[100, 150, 0], [150, 150, 200], [150, 150, 500]], 56), '');
});

test('holding still at the edge keeps going, in the middle it doesn\'t', () => {
  const edge = run([[200, 150, 0], [250, 150, 100], [300, 150, 200], [300, 150, 300]], 40, [600, 800, 1000, 1200]);
  assert.match(edge, /^right×\d+$/);
  assert.ok(Number(edge.split('×')[1]) >= 4, edge);
  assert.equal(run([[100, 150, 0], [150, 150, 100], [190, 150, 200]], 40, [600, 900, 1200]), 'right×2');
});

test('a flick adds a few steps', () => {
  const slow = run([[60, 150, 0], [100, 150, 100], [140, 150, 200], [180, 150, 300]]);
  const fast = run([[60, 150, 0], [100, 150, 20], [140, 150, 40], [180, 150, 60]]);
  assert.equal(slow, 'right×3');
  assert.match(fast, /^right×\d+$/);
  assert.ok(Number(fast.split('×')[1]) > 3, fast);
});

test('the buttons: swapping, and what was saved', () => {
  assert.deepEqual(choose(DEFAULT_BUTTONS, 0, 'subtitles'), ['subtitles', 'home', 'play', 'back10', 'menu', 'ahead30']);
  assert.deepEqual(choose(DEFAULT_BUTTONS, 0, 'play'), ['play', 'home', 'back', 'back10', 'menu', 'ahead30']);
  assert.deepEqual(choose(DEFAULT_BUTTONS, 5, 'app:youtube'), ['back', 'home', 'play', 'back10', 'menu', 'app:youtube']);
  assert.deepEqual(readSetup(null).buttons, DEFAULT_BUTTONS);
  assert.deepEqual(readSetup('{"buttons":["back","home"]}').buttons, DEFAULT_BUTTONS);
  assert.deepEqual(readSetup('{"buttons":["back","home","play","nonsense","menu","ahead30"]}').buttons, DEFAULT_BUTTONS);
  const s = readSetup('{"buttons":["app:nba","home","play","back10","menu","mute"],"speed":"fast","arrows":true}');
  assert.deepEqual(s, { buttons: ['app:nba', 'home', 'play', 'back10', 'menu', 'mute'], speed: 'fast', arrows: true });
  assert.equal(readSetup('{"speed":"warp"}').speed, 'normal');
});
