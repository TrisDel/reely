// Talking to a reely box: its web API, over the local network (plain HTTP,
// like the browser page). A paired phone sends its own token; pairing gets
// that token with the code from the TV's QR code, or with the web password.

export type Wake = { mac: string; broadcast: string; wired?: boolean };
export type Info = { app: 'reely'; version: string; api: number; name: string; wake?: Wake };
export type PowerStatus = {
  sleep: { mode: '' | 'timer' | 'end'; minutesLeft: number }; idleHours: number;
  warning: boolean; warningSeconds: number; warningReason: '' | 'sleep' | 'idle'; canShutDown: boolean;
  standby?: { possible: boolean; works: boolean; on: boolean };
};

export type Track = { id: number; label: string; detail: string; selected: boolean };

export type Playing = {
  title: string;
  position: number;
  duration: number;
  paused: boolean;
  /** Songs: previous and next make sense. */
  music?: boolean;
  /** It can go on in this phone's browser (reely 0.35 and later). */
  canWatch?: boolean;
  /** A key for the picture (changes with it), "" when there is none. */
  artwork: string;
  audio: Track[];
  subtitles: Track[];
};

/** A tile of the TV's home screen. */
export type TvApp = { key: string; name: string; sub: string; enabled: boolean };

/** An app of the box, on its home screen or removed from it. */
export type AnyApp = {
  key: string; name: string; about: string; on: boolean;
  /** Not made by reely: what it is, and the websites it can reach. */
  more?: string; sites?: string[]; by?: string; version?: string;
  /** It's being downloaded. */
  adding?: boolean;
  /** A new version that wants to connect to these websites too. */
  update?: { version: string; sites: string[] };
  /** Taken out of the store, and why. */
  pulled?: string;
  /** It can be removed completely; this much of yours would go with it. */
  kept?: Kept;
};
export type Kept = { channels: number; later: number; started: number };

export type SearchState = {
  text: string;
  searching: boolean;
  results: { id: string; title: string; sub?: string; kind?: string }[];
};

export type RemoteState = {
  volume: number;
  muted: boolean;
  playing: Playing | null;
  search: SearchState | null;
  game: GameState | null;
  /** The last minute before the box switches itself off. */
  power?: { warningSeconds: number; warningReason: 'sleep' | 'idle'; standby?: boolean };
};

/** A box this phone is paired with. */
export type UpdateStatus = {
  supported: boolean; current?: string; available?: string; notes?: string; others?: number;
  any?: boolean; reboot?: boolean; state?: '' | 'checking' | 'working' | 'done' | 'failed';
  step?: string; percent?: number; message?: string;
};

/** A game running on the box (RetroArch), and who plays it. */
export type GameState = {
  title: string; system: string; paused: boolean; buttons: string[];
  players: { player: number; name: string; phone: boolean }[];
};

export const CONSOLE_NAMES: Record<string, string> = {
  nes: 'NES', snes: 'SNES', gb: 'Game Boy', gba: 'Game Boy Advance', genesis: 'Mega Drive',
};

/** The gamepad's WebSocket (the sign-in rides in the address, as with browsers). */
export function padSocketUrl(box: Box): string {
  return `${baseUrl(box.host).replace(/^http/, 'ws')}/api/pad?auth=${encodeURIComponent(`Bearer ${box.token}`)}`;
}

/** An item of the library, as the box hands it out (pictures by key). */
export type LibItem = {
  id: string; type: string; name: string; title: string; subtitle: string; overview: string;
  progress: number; resumeSeconds: number; runtimeSeconds: number; played: boolean; favorite: boolean;
  playable: boolean; collectionType?: string; seriesId?: string; index?: number; season?: number;
  year?: number; rating?: string; score?: number; genres?: string[]; badges?: string[]; unplayedCount?: number;
  poster?: string; thumb?: string; backdrop?: string;
};
export type LibRow = { title: string; kind: 'landscape' | 'poster' | 'libraries'; items: LibItem[] };
export type LibDetails = {
  item: LibItem; people: LibItem[];
  seasons?: LibItem[]; seasonIndex?: number; episodes?: LibItem[]; nextUp?: LibItem;
};
export type LibSearch = { movies: LibItem[]; shows: LibItem[]; episodes: LibItem[] };

/** Searching everything: an app that can be searched, and what it found. */
export type SearchApp = { key: string; name: string; slow: boolean; hasAll: boolean };
export type FoundItem = { id: string; title: string; sub: string; shape: 'poster' | 'wide' | 'square'; pic?: string };
export type FoundIn = { items: FoundItem[]; summary: string; error?: string; replaced?: boolean; waiting?: boolean };

/** Voice control on the box. */
export type VoiceStatus = { state: 'off' | 'installing' | 'on' | 'failed'; percent: number; error: string; name?: string };
/** Hands-free: how it's going, with every piece of sound. */
export type RoomState = {
  on: boolean; error?: string; woke?: number; awake?: boolean; heard?: string; did?: string; load?: number;
};
export type VoiceAnswer = { ok: boolean; heard: string; did: string; ms: number };

/** A paired box. wake: what switches it on (Wake-on-LAN), once it was seen. */
export type Box = { id: string; name: string; host: string; token: string; wake?: Wake };

export type Key =
  | 'up' | 'down' | 'left' | 'right' | 'ok' | 'back' | 'play'
  | 'menu' | 'home' | 'stop' | 'enter' | 'backspace';

export type PlayerAction =
  | { action: 'pause' | 'play' | 'toggle' | 'stop' | 'next' | 'previous' }
  | { action: 'seek'; delta: number }
  | { action: 'seek'; position: number }
  | { action: 'audio' | 'subtitles'; id: number };

export class ReelyError extends Error {
  /** HTTP status, or 0 when the box couldn't be reached at all. */
  status: number;
  constructor(message: string, status: number) {
    super(message);
    this.status = status;
  }
  get unreachable() { return this.status === 0; }
  /** The box doesn't know this phone (any more): pair again. */
  get unpaired() { return this.status === 401; }
}

/** "192.168.1.40:8080", "reely.local:8080" or "[fe80::1]:8080"; a port is required. */
export const HOST_RE = /^(\[[0-9a-fA-F:.%a-zA-Z]+\]|[A-Za-z0-9.-]{1,253}):\d{1,5}$/;

export function baseUrl(host: string): string {
  if (!HOST_RE.test(host)) throw new ReelyError(`not a box address: ${host}`, -1);
  return `http://${host}`;
}

type CallOptions = {
  method?: 'GET' | 'POST' | 'DELETE';
  body?: unknown;
  token?: string;
  /** user:password for pairing with the web password */
  basic?: { user: string; password: string };
  timeoutMs?: number;
};

function base64(text: string): string {
  // btoa is in Hermes and Node; the password may hold non-Latin-1 characters.
  const bytes = new TextEncoder().encode(text);
  let bin = '';
  for (const b of bytes) bin += String.fromCharCode(b);
  return btoa(bin);
}

async function call<T>(host: string, path: string, opts: CallOptions = {}): Promise<T> {
  const headers: Record<string, string> = {};
  if (opts.token) headers.Authorization = `Bearer ${opts.token}`;
  else if (opts.basic) headers.Authorization = `Basic ${base64(`${opts.basic.user}:${opts.basic.password}`)}`;
  if (opts.body !== undefined) headers['Content-Type'] = 'application/json';
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), opts.timeoutMs ?? 4000);
  let response: Response;
  try {
    response = await fetch(baseUrl(host) + path, {
      method: opts.method ?? 'GET',
      headers,
      body: opts.body === undefined ? undefined : JSON.stringify(opts.body),
      signal: controller.signal,
    });
  } catch (e) {
    if (e instanceof ReelyError) throw e;
    throw new ReelyError("Can't reach the box", 0);
  } finally {
    clearTimeout(timer);
  }
  const text = await response.text();
  let data: any = null;
  try { data = text ? JSON.parse(text) : null; } catch { data = null; }
  if (!response.ok) {
    const message = (data && typeof data.error === 'string' && data.error)
      || (response.status === 401 ? 'Not signed in' : `HTTP ${response.status}`);
    throw new ReelyError(message, response.status);
  }
  return data as T;
}

export const api = {
  /** Who the box is: no sign-in needed. */
  info: (host: string, timeoutMs = 2500) => call<Info>(host, '/api/info', { timeoutMs }),

  pairWithCode: async (host: string, code: string, phoneName: string) =>
    (await call<{ token: string }>(host, '/api/remote/pair', {
      method: 'POST', body: { code, name: phoneName },
    })).token,

  pairWithPassword: async (host: string, user: string, password: string, phoneName: string) =>
    (await call<{ token: string }>(host, '/api/remote/pair', {
      method: 'POST', body: { name: phoneName }, basic: { user, password },
    })).token,

  /** Forget this phone on the box (its token stops working). */
  unpair: (box: Box) => call(box.host, '/api/remote/pair', { method: 'DELETE', token: box.token }),

  state: (box: Box) => call<RemoteState>(box.host, '/api/remote/state', { token: box.token, timeoutMs: 3000 }),

  key: (box: Box, key: Key, count = 1) =>
    call(box.host, '/api/remote/key', { method: 'POST', token: box.token, body: count > 1 ? { key, count } : { key } }),

  text: (box: Box, text: string) =>
    call(box.host, '/api/remote/text', { method: 'POST', token: box.token, body: { text } }),

  volume: (box: Box, delta: number) =>
    call<RemoteState>(box.host, '/api/remote/volume', { method: 'POST', token: box.token, body: { delta } }),

  mute: (box: Box, muted: boolean) =>
    call<RemoteState>(box.host, '/api/remote/volume', { method: 'POST', token: box.token, body: { muted } }),

  player: (box: Box, action: PlayerAction) =>
    call(box.host, '/api/remote/player', { method: 'POST', token: box.token, body: action }),

  /** Updates for the box (reely and Debian's). */
  update: (box: Box) => call<UpdateStatus>(box.host, '/api/update', { token: box.token, timeoutMs: 3000 }),

  shutDown: (box: Box) => call(box.host, '/api/power/shutdown', { method: 'POST', token: box.token }),
  standby: (box: Box) => call(box.host, '/api/power/standby', { method: 'POST', token: box.token }),
  power: (box: Box) => call<PowerStatus>(box.host, '/api/power', { token: box.token, timeoutMs: 3000 }),
  setSleep: (box: Box, minutes: number | 'end') =>
    call<PowerStatus>(box.host, '/api/power/sleep', {
      method: 'POST', token: box.token, body: minutes === 'end' ? { end: true } : { minutes },
    }),
  stayOn: (box: Box) => call<PowerStatus>(box.host, '/api/power/stay', { method: 'POST', token: box.token }),

  updateAction: (box: Box, action: 'check' | 'install' | 'restart') =>
    call(box.host, `/api/update/${action}`, { method: 'POST', token: box.token }),

  /** The library (browse on the phone, play on the TV). */
  libraryHome: (box: Box) =>
    call<{ rows: LibRow[]; server: string }>(box.host, '/api/library/home', { token: box.token, timeoutMs: 22000 }),
  libraryItems: (box: Box, parentId: string) =>
    call<{ items: LibItem[] }>(box.host, `/api/library/items/${encodeURIComponent(parentId)}`, { token: box.token, timeoutMs: 22000 }),
  libraryItem: (box: Box, id: string, season?: number) =>
    call<LibDetails>(box.host, `/api/library/item/${encodeURIComponent(id)}${season === undefined ? '' : `?season=${season}`}`,
      { token: box.token, timeoutMs: 22000 }),
  librarySearch: (box: Box, text: string) =>
    call<LibSearch>(box.host, `/api/library/search?q=${encodeURIComponent(text)}`, { token: box.token, timeoutMs: 22000 }),
  playOnTv: (box: Box, id: string, fromStart = false) =>
    call(box.host, '/api/library/play', { method: 'POST', token: box.token, body: { id, fromStart } }),
  /** Watching on this phone: the address of a page for its browser. The page
   *  needs no sign-in: its address, made for this once, is the key. */
  watchHere: async (box: Box, what: { id: string; position?: number } | { takeOver: true }) => {
    try {
      const r = await call<{ url: string }>(box.host, '/api/watch', { method: 'POST', token: box.token, body: what, timeoutMs: 22000 });
      return `${baseUrl(box.host)}${r.url}#app`;
    } catch (e) {
      if (e instanceof ReelyError && e.status === 404 && e.message.startsWith('HTTP'))
        throw new ReelyError('Update the box first: watching on the phone needs reely 0.35.', 404);
      throw e;
    }
  },
  setPlayed: (box: Box, id: string, played: boolean) =>
    call(box.host, '/api/library/played', { method: 'POST', token: box.token, body: { id, played } }),
  setFavorite: (box: Box, id: string, favorite: boolean) =>
    call(box.host, '/api/library/favorite', { method: 'POST', token: box.token, body: { id, favorite } }),

  /** The TV's home screen: its tiles, and opening one there. */
  apps: async (box: Box) =>
    (await call<{ apps: TvApp[] }>(box.host, '/api/remote/apps', { token: box.token, timeoutMs: 3000 })).apps,
  openApp: (box: Box, key: string) =>
    call(box.host, '/api/remote/apps', { method: 'POST', token: box.token, body: { key } }),

  /** The Apps manager: every app, those on the home screen first, in order. */
  allApps: async (box: Box) => (await call<{ apps: AnyApp[] }>(box.host, '/api/apps', { token: box.token })).apps,
  setAppOn: async (box: Box, key: string, on: boolean) =>
    (await call<{ apps: AnyApp[] }>(box.host, '/api/apps', { method: 'POST', token: box.token, body: { key, on } })).apps,
  /** Off the home screen, and everything it keeps deleted. */
  eraseApp: async (box: Box, key: string) =>
    (await call<{ apps: AnyApp[] }>(box.host, '/api/apps', { method: 'POST', token: box.token, body: { key, erase: true } })).apps,
  /** Yes to an update that connects to more websites. */
  allowUpdate: async (box: Box, key: string) =>
    (await call<{ apps: AnyApp[] }>(box.host, '/api/apps', { method: 'POST', token: box.token, body: { key, allow: true } })).apps,
  setAppOrder: async (box: Box, order: string[]) =>
    (await call<{ apps: AnyApp[] }>(box.host, '/api/apps', { method: 'POST', token: box.token, body: { order } })).apps,

  /** Searching everything (older boxes answer 404). */
  searchApps: async (box: Box) =>
    (await call<{ apps: SearchApp[] }>(box.host, '/api/search', { token: box.token })).apps,
  searchIn: (box: Box, app: string, text: string) =>
    call<FoundIn>(box.host, `/api/search/in/${encodeURIComponent(app)}?q=${encodeURIComponent(text)}`,
      { token: box.token, timeoutMs: 32000 }),
  openFound: (box: Box, id: string) =>
    call(box.host, '/api/search/open', { method: 'POST', token: box.token, body: { id } }),
  /** An app's own search on the TV, with the text filled in. */
  searchOnTv: (box: Box, app: string, text: string) =>
    call(box.host, '/api/search/all', { method: 'POST', token: box.token, body: { app, text } }),

  /** Voice control (older boxes answer 404). */
  voice: (box: Box) => call<VoiceStatus>(box.host, '/api/voice', { token: box.token }),
  setVoice: (box: Box, on: boolean) =>
    call<VoiceStatus>(box.host, '/api/voice/switch', { method: 'POST', token: box.token, body: { on } }),
  voiceStart: (box: Box, rate: number) =>
    call<{ id: number }>(box.host, '/api/voice/start', { method: 'POST', token: box.token, body: { rate } }),
  voiceSound: (box: Box, id: number, sound: string) =>
    call<RoomState>(box.host, '/api/voice/sound', { method: 'POST', token: box.token, body: { id, sound } }),
  voiceRoom: (box: Box, rate: number) =>
    call<{ id: number }>(box.host, '/api/voice/room', { method: 'POST', token: box.token, body: { rate } }),
  voiceStop: (box: Box, id: number) =>
    call<VoiceAnswer>(box.host, '/api/voice/stop', { method: 'POST', token: box.token, body: { id }, timeoutMs: 27000 }),
  voiceDrop: (box: Box, id: number) =>
    call(box.host, '/api/voice/drop', { method: 'POST', token: box.token, body: { id } }),

  /** Open a search result on the TV. */
  open: (box: Box, id: string) =>
    call(box.host, '/api/remote/open', { method: 'POST', token: box.token, body: { id } }),
};

/** An <Image> source for a library picture (a key from an item). */
export function pictureSource(box: Box, key: string | undefined) {
  if (!key) return undefined;
  return {
    uri: `${baseUrl(box.host)}/api/library/image/${encodeURIComponent(key)}`,
    headers: { Authorization: `Bearer ${box.token}` },
  };
}

/** The picture of something that was found. */
export function foundPicture(box: Box, key: string) {
  return {
    uri: `${baseUrl(box.host)}/api/search/image/${encodeURIComponent(key)}`,
    headers: { Authorization: `Bearer ${box.token}` },
  };
}

/** A tile's picture; `version` (the box's) fetches it anew after an update. */
export function appIconSource(box: Box, key: string, version: string) {
  return {
    uri: `${baseUrl(box.host)}/api/remote/app-icon/${encodeURIComponent(key)}?v=${encodeURIComponent(version)}`,
    headers: { Authorization: `Bearer ${box.token}` },
  };
}

/** An <Image> source for the playing item's picture. */
export function artworkSource(box: Box, key: string) {
  return {
    uri: `${baseUrl(box.host)}/api/remote/artwork?v=${encodeURIComponent(key)}`,
    headers: { Authorization: `Bearer ${box.token}` },
  };
}
