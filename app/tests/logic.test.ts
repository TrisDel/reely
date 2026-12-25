/// <reference types="node" />
import { test } from 'node:test';
import assert from 'node:assert/strict';

import {
  hasSaved, keptLong, sitesLine,
  clock, normalizeHost, parsePairingQr, swipe, tapZone, textChange, trackLine, updateLine, volumeStep, runtime, factsLine, endsAt, episodeLine, playLabel,
  homeLayout, moved, PAD_BIT, PAD_REACH, padLayout, padBitsAt,
} from '../src/lib/logic.ts';
import { baseUrl } from '../src/lib/api.ts';

test('the TV QR code: address and pairing code', () => {
  assert.deepEqual(parsePairingQr('http://192.168.1.40:8080/#pair=abcd2345'),
    { host: '192.168.1.40:8080', code: 'abcd2345' });
  assert.deepEqual(parsePairingQr(' http://reely.local:8080/#install&pair=k7mn2pqr '),
    { host: 'reely.local:8080', code: 'k7mn2pqr' });
  assert.deepEqual(parsePairingQr('reely://pair?h=10.0.0.5:8080&c=abcdefgh'),
    { host: '10.0.0.5:8080', code: 'abcdefgh' });
  // Without a code it's just the web page: not something to pair with.
  assert.equal(parsePairingQr('http://192.168.1.40:8080/'), null);
  assert.equal(parsePairingQr('http://192.168.1.40:8080/#pair=SHORT'), null);
  assert.equal(parsePairingQr('https://evil.example/#pair=abcd2345x'), null);
  assert.equal(parsePairingQr('WIFI:S:home;T:WPA;P:secret;;'), null);
  assert.equal(parsePairingQr('reely://pair?h=bad host:1&c=abcdefgh'), null);
});

test('an address typed by hand', () => {
  assert.equal(normalizeHost('192.168.1.40'), '192.168.1.40:8080');
  assert.equal(normalizeHost('http://reely.local:9000/'), 'reely.local:9000');
  assert.equal(normalizeHost(' reely.local '), 'reely.local:8080');
  assert.equal(normalizeHost('[fe80::1]'), '[fe80::1]:8080');
  assert.equal(normalizeHost(''), null);
  assert.equal(normalizeHost('not a host'), null);
  assert.throws(() => baseUrl('x y:1'));
  assert.equal(baseUrl('reely.local:8080'), 'http://reely.local:8080');
});

test('typing goes to the TV as backspaces and new text', () => {
  assert.deepEqual(textChange('', 'dune'), { backspaces: 0, insert: 'dune' });
  assert.deepEqual(textChange('dune', 'dun'), { backspaces: 1, insert: '' });
  assert.deepEqual(textChange('dune', 'dunk'), { backspaces: 1, insert: 'k' });
  assert.deepEqual(textChange('the matrix', 'the'), { backspaces: 7, insert: '' });
  // Autocorrect replacing a word: the changed tail only.
  assert.deepEqual(textChange('teh', 'the '), { backspaces: 2, insert: 'he ' });
  assert.deepEqual(textChange('same', 'same'), { backspaces: 0, insert: '' });
});

test('swipes on the pad', () => {
  assert.equal(swipe(5, -10), null);
  assert.deepEqual(swipe(30, 4), { direction: 'right', steps: 1 });
  assert.deepEqual(swipe(-4, -40), { direction: 'up', steps: 1 });
  assert.deepEqual(swipe(0, 160), { direction: 'down', steps: 2 });
  assert.deepEqual(swipe(-900, 10), { direction: 'left', steps: 5 });
});

test('taps on the pad', () => {
  assert.equal(tapZone(100, 100, 200), 'ok');
  assert.equal(tapZone(100, 10, 200), 'up');
  assert.equal(tapZone(100, 190, 200), 'down');
  assert.equal(tapZone(10, 110, 200), 'left');
  assert.equal(tapZone(190, 90, 200), 'right');
});

test('times and tracks', () => {
  assert.equal(clock(75), '1:15');
  assert.equal(clock(4321), '1:12:01');
  assert.equal(clock(-3), '0:00');
  assert.equal(clock(NaN), '0:00');
  assert.equal(trackLine({ label: 'English', detail: 'Dolby Atmos · 7.1' }), 'English · Dolby Atmos · 7.1');
  assert.equal(trackLine({ label: 'Dutch', detail: '' }), 'Dutch');
});

test("the phone's volume buttons", () => {
  assert.equal(volumeStep(0.5), 0);
  assert.equal(volumeStep(0.5625), 1);
  assert.equal(volumeStep(0.4375), -1);
});

test('the update line', () => {
  assert.equal(updateLine(null), null);
  assert.equal(updateLine({ supported: false }), null);
  assert.equal(updateLine({ supported: true, state: '', others: 0 }), null);
  assert.deepEqual(updateLine({ supported: true, available: '0.19.0', others: 3 }),
    { text: 'reely 0.19.0 and 3 other updates ready to install.', action: { title: 'Update', does: 'install' } });
  assert.equal(updateLine({ supported: true, others: 1 })!.text, '1 system update ready to install.');
  assert.deepEqual(updateLine({ supported: true, state: 'working', step: 'downloading', percent: 12, available: '0.19.0' }),
    { text: 'Downloading updates… 12%', busy: true });
  assert.equal(updateLine({ supported: true, state: 'failed', message: 'No space left' })!.action!.does, 'retry');
  assert.equal(updateLine({ supported: true, state: 'done', reboot: true })!.action!.does, 'restart');
  assert.equal(updateLine({ supported: true, state: 'done', step: 'restarting' })!.busy, true);
});

test('library lines', () => {
  assert.equal(runtime(7500), '2h 5m');
  assert.equal(runtime(2700), '45m');
  assert.equal(runtime(0), '');
  assert.equal(factsLine({ year: 1995, rating: 'R', runtimeSeconds: 10200 }), '1995 · R · 2h 50m');
  assert.equal(factsLine({ runtimeSeconds: 0 }), '');
  assert.equal(endsAt({ runtimeSeconds: 3600, resumeSeconds: 600 }, new Date(2026, 0, 1, 21, 0)), 'Ends at 21:50');
  assert.equal(endsAt({ runtimeSeconds: 0, resumeSeconds: 0 }), '');
  assert.equal(episodeLine({ played: true, progress: 1, runtimeSeconds: 3000, resumeSeconds: 0 }), 'Watched');
  assert.equal(episodeLine({ played: false, progress: 0.5, runtimeSeconds: 3000, resumeSeconds: 1680 }), '22m left');
  assert.equal(episodeLine({ played: false, progress: 0, runtimeSeconds: 3060, resumeSeconds: 0 }), '51m');
  assert.equal(playLabel({ type: 'Movie', resumeSeconds: 4325 }), 'Resume · 1:12:05');
  assert.equal(playLabel({ type: 'Episode', resumeSeconds: 0, season: 2, index: 4 }), 'Play S2 E4');
});

test('the gamepad: layouts per console', () => {
  const snes = padLayout(844, 390, ['a', 'b', 'x', 'y', 'l', 'r']);
  assert.deepEqual(snes.keys.map((k) => k.bit).sort(), ['a', 'b', 'x', 'y']);
  assert.ok(snes.rects.some((r) => r.bit === 'l') && snes.rects.some((r) => r.bit === 'r'));
  const nes = padLayout(844, 390, ['a', 'b']);
  assert.deepEqual(nes.keys.map((k) => k.bit), ['b', 'a']);
  assert.ok(!nes.rects.some((r) => r.bit === 'l'));
  const md = padLayout(844, 390, ['y:A', 'b:B', 'a:C']);
  assert.deepEqual(md.keys.map((k) => k.label), ['A', 'B', 'C']);
  assert.deepEqual(md.keys.map((k) => k.bit), ['y', 'b', 'a']);
  // Nothing overlaps (the D-pad, the face buttons, the small ones), from a
  // small phone to a tablet.
  const sizes = [[568, 320], [667, 375], [844, 390], [932, 430], [1024, 768], [1366, 1024]];
  const all = sizes.flatMap(([w, h]) => [['a', 'b', 'x', 'y', 'l', 'r'], ['a', 'b'], ['a', 'b', 'l', 'r'], ['y:A', 'b:B', 'a:C']]
    .map((b) => padLayout(w, h, b)));
  for (const l of all) {
    const reach = l.dpad.r * PAD_REACH;
    for (const k of l.keys) assert.ok(Math.hypot(k.x - l.dpad.x, k.y - l.dpad.y) > reach + k.r);
    for (const r of l.rects) {   // the nearest point of each small button is out of the D-pad's reach
      const nx = Math.max(r.x - 10, Math.min(l.dpad.x, r.x + r.w + 10));
      const ny = Math.max(r.y - 10, Math.min(l.dpad.y, r.y + r.h + 10));
      assert.ok(Math.hypot(nx - l.dpad.x, ny - l.dpad.y) > reach, `${r.bit} in the D-pad's reach`);
    }
    for (const k of l.keys) for (const r of l.rects)
      assert.ok(k.y + k.r < r.y - 10 || k.y - k.r > r.y + r.h + 10 || k.x + k.r < r.x - 10 || k.x - k.r > r.x + r.w + 10);
  }
});

test('the gamepad: what a finger presses', () => {
  const l = padLayout(844, 390, ['a', 'b', 'x', 'y', 'l', 'r']);
  const { x, y, r } = l.dpad;
  const bit = (b: keyof typeof PAD_BIT) => 1 << PAD_BIT[b];
  assert.equal(padBitsAt(l, x, y - r * 0.8), bit('up'));
  assert.equal(padBitsAt(l, x + r * 0.8, y), bit('right'));
  assert.equal(padBitsAt(l, x - r * 0.6, y + r * 0.6), bit('left') | bit('down'));   // a diagonal
  assert.equal(padBitsAt(l, x, y), 0);                                               // the middle
  const a = l.keys.find((k) => k.bit === 'a')!;
  assert.equal(padBitsAt(l, a.x + 3, a.y - 3), bit('a'));
  const start = l.rects.find((k) => k.bit === 'start')!;
  assert.equal(padBitsAt(l, start.x + 5, start.y + 5), bit('start'));
  const lr = l.rects.find((k) => k.bit === 'l')!;
  assert.equal(padBitsAt(l, lr.x + 20, lr.y + 10), bit('l'));
  assert.equal(padBitsAt(l, 844 / 2, 60), 0);                                       // empty space
});

test('the first screen: tiles and pad fit', () => {
  // A tall phone: three to a row, as on the drawing.
  const tall = homeLayout(380, 640, 8);
  assert.equal(tall.columns, 3);
  assert.ok(tall.tilesHeight + tall.pad <= 640);
  // A Galaxy S8 (328 wide inside the margins): four to a row, a good pad.
  const s8 = homeLayout(328, 440, 8);
  assert.equal(s8.columns, 4);
  assert.ok(s8.pad >= 240 && s8.tilesHeight + s8.pad <= 440, JSON.stringify(s8));
  // Very many apps: they scroll, the pad stays usable.
  const many = homeLayout(328, 420, 40);
  assert.ok(many.pad >= 190 && many.tilesHeight + many.pad <= 420);
  // An older box without tiles: all for the pad.
  assert.deepEqual([homeLayout(328, 440, 0).tilesHeight, homeLayout(328, 440, 0).pad], [0, 288]);
});

test('moving an app in the list', () => {
  assert.deepEqual(moved(['a', 'b', 'c', 'd'], 0, 2), ['b', 'c', 'a', 'd']);
  assert.deepEqual(moved(['a', 'b', 'c', 'd'], 3, 0), ['d', 'a', 'b', 'c']);
  assert.deepEqual(moved(['a', 'b'], 0, 9), ['b', 'a']);
  assert.deepEqual(moved(['a', 'b'], 1, -3), ['b', 'a']);
});

test('what an app keeps, in words', () => {
  assert.equal(hasSaved({ channels: 0, later: 0, started: 0 }), false);
  assert.equal(hasSaved(undefined), false);
  assert.equal(hasSaved({ channels: 0, later: 0, started: 1 }), true);
  assert.equal(sitesLine(['a.org', 'b.org', 'c.org']), 'a.org, b.org and c.org');
  assert.equal(keptLong({ channels: 0, later: 0, started: 0 }), '');
  assert.equal(keptLong({ channels: 7, later: 1, started: 1 }), 'the 7 channels you follow, the video in Watch later and where you left off in 1 video');
  assert.equal(keptLong({ channels: 1, later: 0, started: 0 }), 'the channel you follow');
});
