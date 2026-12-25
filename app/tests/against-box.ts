/// <reference types="node" />
// The app's own API client against a real reely (not part of `npm test`):
//
//   REELY_HOST=127.0.0.1:8080 REELY_PASSWORD=reely REELY_PLAY=m1 npm run test:box
//
// Pairs with the password, presses keys, and with REELY_PLAY set opens that
// item on the TV and plays it, then checks what the now playing screen uses:
// the title, the picture, the tracks, seeking, pausing, picking tracks and
// stopping. With REELY_LIBRARY set (a box signed in to the fake Jellyfin of
// tests/fake_jellyfin.py, with --media), the library: home, a library, a
// series with its seasons, search, a picture, and Play on the TV.
// Finally it unpairs and checks the token stops working.

import assert from 'node:assert/strict';

import { api, artworkSource, pictureSource, ReelyError, type Box } from '../src/lib/api.ts';

const host = process.env.REELY_HOST ?? '127.0.0.1:8080';
const password = process.env.REELY_PASSWORD ?? 'reely';
const play = process.env.REELY_PLAY ?? '';
const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));
let passed = 0;
const ok = (what: string) => { passed++; console.log(`ok   ${what}`); };

async function until<T>(what: string, get: () => Promise<T>, good: (v: T) => boolean, ms = 30000): Promise<T> {
  const end = Date.now() + ms;
  let last: T | undefined;
  while (Date.now() < end) {
    try { last = await get(); if (good(last)) return last; } catch { /* again */ }
    await sleep(500);
  }
  throw new Error(`timed out waiting for ${what}; last: ${JSON.stringify(last)}`);
}

const info = await api.info(host);
assert.equal(info.app, 'reely');
assert.equal(info.api, 1);
ok(`info: ${info.name}, reely ${info.version}`);

await assert.rejects(api.pairWithPassword(host, 'reely', 'wrong-password', 'test'), (e: ReelyError) => e.unpaired);
ok('a wrong password is refused');
const token = await api.pairWithPassword(host, 'reely', password, 'reely app test');
const box: Box = { id: 'test', name: info.name, host, token };
ok('paired with the password');

const first = await api.state(box);
assert.equal(typeof first.volume, 'number');
ok(`state: volume ${first.volume}, playing ${first.playing ? first.playing.title : 'nothing'}`);

await api.key(box, 'down');
await api.key(box, 'right', 3);
await assert.rejects(api.key(box, 'nonsense' as never), (e: ReelyError) => e.status === 400);
ok('keys (and an unknown one refused)');

const v = await api.volume(box, 5);
assert.equal(typeof v.volume, 'number');
await api.volume(box, -5);
ok('volume up and down');

if (play) {
  await api.key(box, 'home');
  await sleep(800);
  await api.open(box, play);
  await sleep(2500);
  await api.key(box, 'ok');           // the details page's Play
  const s = await until('playback', () => api.state(box), (x) => !!x.playing && x.playing.duration > 0, 60000);
  const p = s.playing!;
  ok(`playing "${p.title}" (${Math.round(p.duration)} s), ${p.audio.length} audio and ${p.subtitles.length} subtitle tracks`);
  assert.ok(p.artwork, 'a picture key');
  const art = await until('the picture', async () => {
    const src = artworkSource(box, p.artwork);
    const r = await fetch(src.uri, { headers: src.headers });
    return { status: r.status, type: r.headers.get('content-type') ?? '', size: (await r.arrayBuffer()).byteLength };
  }, (r) => r.status === 200, 15000);
  assert.match(art.type, /^image\//);
  ok(`picture: ${art.type}, ${art.size} bytes`);

  await api.player(box, { action: 'pause' });
  await until('paused', () => api.state(box), (x) => !!x.playing?.paused);
  ok('pause');
  await api.player(box, { action: 'seek', position: 30 });
  await until('at 30 s', () => api.state(box), (x) => !!x.playing && Math.abs(x.playing.position - 30) < 2);
  ok('seek to a position (exact)');
  // Steps land on a keyframe near the target, like a remote's.
  await api.player(box, { action: 'seek', delta: 30 });
  await until('about 30 s further', () => api.state(box), (x) => !!x.playing && x.playing.position > 45);
  ok('seek by a +30 step');
  await api.player(box, { action: 'play' });
  await until('playing again', () => api.state(box), (x) => !!x.playing && !x.playing.paused);
  ok('play');

  if (p.audio.length > 1 && !p.audio.some((t) => t.selected)) {
    console.log('skip audio track: no audio track is on (a box without a sound device)');
  } else if (p.audio.length > 1) {
    const other = p.audio.find((t) => !t.selected)!;
    await api.player(box, { action: 'audio', id: other.id });
    await until('the other audio track', () => api.state(box),
      (x) => !!x.playing?.audio.find((t) => t.id === other.id)?.selected);
    ok(`audio track: ${other.label}`);
  }
  if (p.subtitles.length > 0) {
    const sub = p.subtitles[0];
    await api.player(box, { action: 'subtitles', id: sub.id });
    await until('subtitles on', () => api.state(box), (x) => !!x.playing?.subtitles.find((t) => t.id === sub.id)?.selected);
    await api.player(box, { action: 'subtitles', id: 0 });
    await until('subtitles off', () => api.state(box), (x) => !!x.playing && !x.playing.subtitles.some((t) => t.selected));
    ok(`subtitles: ${sub.label} on, then off`);
  }
  await assert.rejects(api.player(box, { action: 'audio', id: 999 }), (e: ReelyError) => e.status === 400);
  ok('an unknown track is refused');

  await api.player(box, { action: 'stop' });
  await until('stopped', () => api.state(box), (x) => !x.playing);
  ok('stop');
}

if (process.env.REELY_LIBRARY) {
  const home = await api.libraryHome(box);
  const libraries = home.rows.find((r) => r.kind === 'libraries');
  assert.ok(libraries && libraries.items.some((l) => l.name === 'Shows'));
  assert.ok(home.rows.some((r) => r.kind === 'landscape' && r.items.length > 0));
  ok(`library home: ${home.rows.map((r) => r.title).join(', ')}`);

  const shows = await api.libraryItems(box, libraries!.items.find((l) => l.name === 'Shows')!.id);
  const severance = shows.items.find((i) => i.name === 'Severance');
  assert.ok(severance && severance.type === 'Series');
  ok(`a library: ${shows.items.length} series`);

  const series = await api.libraryItem(box, severance!.id);
  assert.ok((series.seasons ?? []).length >= 2 && (series.episodes ?? []).length > 0);
  const other = (series.seasonIndex ?? 0) === 0 ? 1 : 0;
  const season = await api.libraryItem(box, severance!.id, other);
  assert.equal(season.seasonIndex, other);
  assert.notEqual(season.episodes?.[0]?.id, series.episodes?.[0]?.id);
  ok(`a series: ${series.seasons!.length} seasons, next ${series.nextUp?.subtitle ?? '-'}`);

  const found = await api.librarySearch(box, 'hea');
  const heat = found.movies.find((m) => m.name === 'Heat');
  assert.ok(heat);
  ok('search');

  const picture = pictureSource(box, heat!.poster ?? heat!.thumb ?? heat!.backdrop)!;
  const res = await fetch(picture.uri, { headers: picture.headers });
  assert.equal(res.status, 200);
  assert.match(res.headers.get('content-type') ?? '', /^image\//);
  ok('a picture through the box');

  await assert.rejects(api.playOnTv(box, 'never-shown'), (e: ReelyError) => e.status === 404);
  await api.playOnTv(box, heat!.id, true);
  const playing = await until('Heat playing', () => api.state(box), (x) => !!x.playing && x.playing.position > 0.5);
  assert.match(playing.playing!.title, /Heat/);
  ok('Play on the TV');
  await api.player(box, { action: 'stop' });
  await until('stopped', () => api.state(box), (x) => !x.playing);
}

const searchable = await api.searchApps(box);
if (searchable.length > 0) {
  const quick = searchable.find((a) => !a.slow)!;
  const inIt = await api.searchIn(box, quick.key, 'a');
  assert.ok(Array.isArray(inIt.items));
  await assert.rejects(api.searchIn(box, 'nope', 'a'), (e: ReelyError) => e.status === 404);
  await assert.rejects(api.openFound(box, 'never-shown'), (e: ReelyError) => e.status === 404);
  ok(`searching everything: ${searchable.map((a) => a.name).join(', ')}`);
}

await api.unpair(box);
await assert.rejects(api.state(box), (e: ReelyError) => e.unpaired);
ok('unpaired: the token no longer works');
console.log(`\n${passed} passed`);
