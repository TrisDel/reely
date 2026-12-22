/// <reference types="node" />
import { test } from 'node:test';
import assert from 'node:assert/strict';

import {
  clock, normalizeHost, parsePairingQr, swipe, tapZone, textChange, trackLine, updateLine, volumeStep, runtime, factsLine, endsAt, episodeLine, playLabel,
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
