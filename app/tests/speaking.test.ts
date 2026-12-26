/// <reference types="node" />
import { test } from 'node:test';
import assert from 'node:assert/strict';

import { loudness, mono, RoomSound, Speaking, toBase64, verdict } from '../src/lib/speaking.ts';
import type { RoomState } from '../src/lib/api.ts';

const piece = (...samples: number[]) => ({ data: new Int16Array(samples).buffer as ArrayBuffer, sampleRate: 16000, channels: 1 });
const wait = (ms: number) => new Promise((r) => setTimeout(r, ms));

test('base64, whatever the length', () => {
  for (let n = 0; n < 9; n++) {
    const b = Uint8Array.from({ length: n }, (_, i) => (i * 91 + 200) & 255);
    assert.equal(toBase64(b), Buffer.from(b).toString('base64'));
  }
});

test('one channel of two, and how loud it is', () => {
  assert.deepEqual([...new Int16Array(mono({ ...piece(1, -1, 2, -2, 3, -3), channels: 2 }).buffer)], [1, 2, 3]);
  assert.equal(loudness(piece(0, 0, 0)), 0);
  assert.equal(loudness(piece()), 0);
  assert.equal(loudness(piece(32000, -32000)), 1);
  assert.ok(loudness(piece(600, -600)) > 0.3 && loudness(piece(600, -600)) < 0.8);
});

function box(slow = 5) {
  const log: string[] = [];
  let sound = Buffer.alloc(0), busy = 0;
  const one = async <T>(name: string, value: T) => {
    assert.equal(busy++, 0, 'one request at a time');
    log.push(name);
    await wait(slow);
    busy--;
    return value;
  };
  return {
    log, sound: () => [...new Int16Array(new Uint8Array(sound).buffer)],
    way: {
      start: (rate: number) => one(`start ${rate}`, 7),
      sound: (id: number, b: string) => { sound = Buffer.concat([sound, Buffer.from(b, 'base64')]); return one(`sound ${id}`, null); },
      stop: (id: number) => one(`stop ${id}`, { ok: true, heard: 'pause', did: 'Pause', ms: 3 }),
      drop: (id: number) => one(`drop ${id}`, null),
    },
  };
}

test('everything arrives, in order, and the rest before the end', async () => {
  const b = box();
  const s = new Speaking(b.way);
  for (let i = 0; i < 12; i++) { s.add(piece(i * 2, i * 2 + 1)); await wait(2); }
  const answer = await s.finish();
  s.add(piece(99));                                        // too late: not sent
  assert.equal(answer?.did, 'Pause');
  assert.deepEqual(b.sound(), Array.from({ length: 24 }, (_, i) => i));
  assert.equal(b.log[0], 'start 16000');
  assert.equal(b.log.at(-1), 'stop 7');
  assert.ok(b.log.length < 14, 'what piled up went together');
});

test('nothing recorded, never mind, and a box that is gone', async () => {
  const empty = box();
  assert.equal(await new Speaking(empty.way).finish(), null);
  assert.deepEqual(empty.log, []);

  const b = box();
  const s = new Speaking(b.way);
  s.add(piece(1));
  await s.cancel();
  assert.equal(b.log.at(-1), 'drop 7');

  const gone = new Speaking({ ...box().way, start: async () => { throw new Error('Can’t reach the box'); } });
  gone.add(piece(1));
  await wait(5);
  gone.add(piece(2));
  await assert.rejects(gone.finish(), /reach the box/);
});

test('hands-free: goes on after a hiccup, and stops when the box does', async () => {
  let got = 0, fail = 0, on = true, dropped = 0;
  const told: RoomState[] = [];
  const room = new RoomSound({
    start: async () => 5,
    sound: async (id, b) => {
      assert.equal(id, 5);
      if (fail > 0) { fail--; throw new Error('Wi-Fi'); }
      got += Buffer.from(b, 'base64').length;
      return { on, woke: 1 };
    },
    drop: async () => { dropped++; },
  }, (s) => told.push(s), 1);
  const tenth = { data: new ArrayBuffer(3200), sampleRate: 16000, channels: 1 };
  room.add(tenth);
  await wait(3);
  assert.equal(got, 0, 'waits for a fifth of a second');
  room.add(tenth);
  await wait(3);
  assert.equal(got, 6400);
  fail = 3;
  room.add(tenth); room.add(tenth);
  await wait(30);
  assert.equal(got, 12800);
  on = false;
  room.add(tenth); room.add(tenth);
  await wait(5);
  assert.equal(told.at(-1)?.on, false);
  const before = got;
  room.add(tenth); room.add(tenth);
  await wait(5);
  assert.equal(got, before);
  await room.stop();
  assert.equal(dropped, 1);

  const errors: RoomState[] = [];
  const none = new RoomSound({ start: async () => { throw new Error('not switched on'); }, sound: async () => ({ on: true }), drop: async () => {} }, (s) => errors.push(s), 1);
  none.add(tenth); none.add(tenth);
  await wait(5);
  assert.deepEqual(errors, [{ on: false, error: 'not switched on' }]);
});

test('what the hands-free test says', () => {
  const v = (woke: number, missed: number, wrong: number, seconds = 1800) => verdict({ woke, missed, wrong, seconds }, 'Okay Nabu');
  assert.match(v(0, 0, 0), /Start it again/);
  assert.match(v(2, 0, 0), /a few more times/);
  assert.match(v(10, 1, 0), /works well/);
  assert.match(v(6, 5, 0), /closer to you/);
  assert.match(v(12, 0, 4), /too often/);
});
