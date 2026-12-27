// What an app for reely imports: app() with its answers, and the cards.
//
// An app answers questions ("what's on your first page?"); reely draws the
// screens and plays the films. It runs by itself, locked up: it reaches the
// websites named in its app.json and nothing else on the box or at home.

/** Something to show: a film, a video. */
export type Card = {
  /** "article": something to read, which opens a page to read ("reely": 6).
   * "sound": something to listen to, which plays at once in reely's music
   * player, and "album": a square card that opens a page, for a podcast or a
   * list of stations ("reely": 7). "screen": a wide card that opens the
   * app's own screen, for a game or a board ("reely": 9). */
  kind: "video" | "poster" | "article" | "sound" | "album" | "screen";
  /** Yours: it comes back in open() and play(). */
  id: string;
  title: string;
  /** A second line: a year, a channel. */
  sub?: string;
  /** A picture, https, from one of your sites. */
  art?: string;
  seconds?: number;
  /** Its page on the web, from one of your sites. */
  web?: string;
  /** When it was put there, in seconds since 1970, and whether it's going on
   * right now ("reely": 5). */
  at?: number;
  live?: boolean;
  /** The channel it's from. With "follow": true in app.json, people can follow
   * it from the menu of the card ("reely": 5). */
  by?: Channel;
};
export type Channel = { id: string; name: string };
export type Row = { title: string; items: Card[] };
/** A page about one thing. */
export type Page = {
  title: string;
  /** "1926", "1h 18m", "Buster Keaton": short, shown in one line. */
  facts?: string[];
  text?: string;
  art?: string;
  /** Who it comes from: "the Internet Archive". */
  from?: string;
  rows?: Row[];
  /** A page to read instead ("reely": 6): text, headings, pictures, quotes,
   * lists and links, top to bottom. title is its heading, facts the small line
   * above it, text the first lines in bigger letters, art the picture under
   * them, and rows come at the end as links. */
  read?: Block[];
};
/** One part of a page to read. A link opens open(id) of this app. */
export type Block =
  | { heading: string }
  | { text: string }
  | { picture: string; caption?: string }
  | { quote: string; by?: string }
  | { list: string[] }
  | { link: string; id: string }
  /** A chart ("reely": 11): lines or bars over 2 to 60 labels, up to four
   * series of numbers (null for a gap). */
  | { chart: Chart }
  /** A map ("reely": 11): around lat and lon, zoom 2 (the world) to 17 (a
   * street), with up to 50 pins. reely draws it from OpenStreetMap. */
  | { map: Map };
export type Chart = {
  kind: "line" | "bar";
  title?: string;
  /** After the highest value on the side: "°C", "mm". */
  unit?: string;
  labels: string[];
  series: { name?: string; values: (number | null)[] }[];
  caption?: string;
};
export type Map = {
  lat?: number;
  lon?: number;
  zoom?: number;
  pins?: { lat: number; lon: number; label?: string }[];
  caption?: string;
};
export type App = {
  /** The first page. When it takes a while, give what you have so far with
   * async *home() { yield some; … yield all; }: each time the whole page as it
   * is by then ("reely": 3). */
  home: () => Row[] | Promise<Row[]> | AsyncGenerator<Row[], void>;
  search?: (text: string) => Card[] | Promise<Card[]>;
  open?: (id: string) => Page | Promise<Page>;
  play?: (id: string) => Film | Promise<Film>;
  /** For an app with "follow": true: a channel's newest videos, about count of
   * them. id is the id in by, or what somebody typed to follow a channel: its
   * name or its address on the web ("reely": 5). */
  channel?: (id: string, count: number) => Card[] | Promise<Card[]>;
  /** A screen of your own ("reely": 9): a game, a clock, a board. OK on a
   * screen card asks screen(its id); every key after that asks key(); after
   * (in a scene) asks tick() that many milliseconds later. Each answers the
   * whole scene as it is now. Back closes it: that's reely's. */
  screen?: (id: string) => Scene | Promise<Scene>;
  key?: (key: Key) => Scene | Promise<Scene>;
  tick?: () => Scene | Promise<Scene>;
  /** Short messages over what plays ("reely": 10). With "watch": 15 in
   * app.json, reely asks this every 15 minutes, once people allowed it under
   * the app's Settings. Give only what's new and worth an interruption: reely
   * shows each id once, and at most 3 messages an hour. */
  watch?: () => Note[] | Promise<Note[]>;
  /** Spoken to ("reely": 12): "Okay Nabu, ask Radio to play jazz" gives
   * voice("play jazz"). Say something back, and open, play or search for
   * something if that's what was asked. */
  voice?: (words: string) => Answer | Promise<Answer>;
};
/** What an app answers when it's spoken to: say is shown where reely shows
 * what it heard; open opens a card's page, play plays a card, search shows
 * the app's search for those words. */
export type Answer = { say?: string; open?: Card; play?: Card; search?: string };
/** A short message: "Starship lifts off in 10 minutes". */
export type Note = { id: string; text: string; sub?: string; art?: string };
/** The keys of the remote, and of a game controller: its arrows, the lower
 * button (ok), the left or upper one (menu), Options (play), L1 and R1. */
export type Key = "up" | "down" | "left" | "right" | "ok" | "menu" | "play" | "previous" | "next";
/** What's on your screen. It's 1920 wide and 1080 high, whatever the TV;
 * x and y are from the top left. Colours are "#rgb", "#rrggbb" or "#rrggbbaa". */
export type Scene = {
  background?: string;
  /** Drawn in this order, up to 600. */
  shapes: Shape[];
  /** Ask tick() in this many milliseconds: 100 or more. */
  after?: number;
  /** A short message at the bottom of the screen, for a moment. */
  say?: string;
  /** Close the screen. */
  done?: boolean;
};
export type Shape =
  | { kind: "box"; x: number; y: number; w: number; h: number; color?: string; radius?: number; border?: number; borderColor?: string; opacity?: number }
  | { kind: "circle"; x: number; y: number; r: number; color?: string; border?: number; borderColor?: string; opacity?: number }
  | { kind: "line"; x: number; y: number; x2: number; y2: number; width?: number; color?: string; opacity?: number }
  | { kind: "text"; x: number; y: number; text: string; size?: number; w?: number; align?: "left" | "center" | "right"; bold?: boolean; color?: string; opacity?: number }
  | { kind: "picture"; x: number; y: number; w: number; h: number; url: string; radius?: number; opacity?: number };
type Draw<K> = Omit<Extract<Shape, { kind: K }>, "kind">;
/** A rectangle; x and y are its top left. */
export const box = (b: Draw<"box">): Shape => ({ kind: "box", ...b });
/** A circle; x and y are its middle. */
export const circle = (c: Draw<"circle">): Shape => ({ kind: "circle", ...c });
export const line = (l: Draw<"line">): Shape => ({ kind: "line", ...l });
/** Text; x and y are its top left, or with w and align its top middle or right. */
export const words = (t: Draw<"text">): Shape => ({ kind: "text", ...t });
/** A picture, https, from one of your sites. */
export const picture = (p: Draw<"picture">): Shape => ({ kind: "picture", ...p });
/** What to play: the film itself (https, from one of your sites), or a video on
 * YouTube or PeerTube by its id. With from and to (seconds) only that part.
 * For a sound card: the sound itself ({ url }, from one of your sites), a
 * radio station ({ radio: id }) or a podcast's episode ({ podcast: id }), with
 * the ids that radio and podcasts gave you ("reely": 7). */
export type Film = ({ url: string } | { youtube: string } | { peertube: string } | { radio: string } | { podcast: string }) & { from?: number; to?: number };

type WithoutKind = Omit<Card, "kind">;
/** A wide picture, 16:9. */
export const video = (card: WithoutKind): Card => ({ kind: "video", ...card });
/** A tall picture, 2:3. */
export const poster = (card: WithoutKind): Card => ({ kind: "poster", ...card });
/** Something to read: a wide picture, and OK opens its page ("reely": 6). */
export const article = (card: WithoutKind): Card => ({ kind: "article", ...card });

/** A screen of your own: OK opens it ("reely": 9). */
export const screen = (card: WithoutKind): Card => ({ kind: "screen", ...card });
/** Something to listen to: a square picture, and OK plays it ("reely": 7). */
export const sound = (card: WithoutKind): Card => ({ kind: "sound", ...card });
/** A square picture that opens its page: a podcast, a list of stations ("reely": 7). */
export const album = (card: WithoutKind): Card => ({ kind: "album", ...card });

/** Something the person may read: throw new Say("This film isn't there any more"). */
export class Say extends Error {}

/** A video on YouTube. about: roughly when it was put there (seconds since 1970). */
export type Tube = { id: string; title: string; art: string; seconds?: number; about?: number; live?: boolean; by?: Channel };
export type Chapter = { title: string; from: number; to: number };
/** YouTube, asked by reely itself: no key, no account. For apps with
 * "youtube.com" in sites, and "reely": 2. */
export const youtube = {
  /** A channel's newest videos, without Shorts: "@NBA". Up to 300; more take longer. */
  channel: (name: string, count = 30) => ask("channel", name, { count }) as Promise<Tube[]>,
  /** One video: its chapters, and exactly when it was put there (at, seconds
   * since 1970). A few seconds each, two at once; reely remembers them. */
  video: (id: string) => ask("video", id) as Promise<{ title: string; seconds?: number; at?: number; chapters: Chapter[] }>,
  /** What YouTube finds, up to 24 videos ("reely": 5). A new search ends the one before. */
  search: (text: string) => ask("search", text) as Promise<Tube[]>,
};

/** PeerTube: hundreds of video sites that belong together. reely asks them, because
 * an app can't name them all. For apps with "sepiasearch.org" in sites, and
 * "reely": 5. The answers are cards. */
export const peertube = {
  search: (text: string) => ask("peertube-search", text) as Promise<Card[]>,
  /** "name@site". */
  channel: (id: string, count = 30) => ask("peertube-channel", id, { count }) as Promise<Card[]>,
  /** The newest of one site: "framatube.org". */
  newest: (site: string, count = 30) => ask("peertube-newest", site, { count }) as Promise<Card[]>,
};

/** Radio stations from Radio Browser (radio-browser.info), a list that
 * volunteers keep of tens of thousands of stations. reely asks it, because the
 * stations are on more sites than an app can name. For apps with
 * "radio-browser.info" in sites, and "reely": 7. The answers are sound cards;
 * play one with { radio: card.id }. */
export const radio = {
  /** Stations by their name: "jazz", "NPO Radio 1". */
  search: (text: string, count = 30) => ask("radio-search", text, { count }) as Promise<Card[]>,
  /** Stations that call themselves this: "jazz", "classical", "news". */
  tag: (tag: string, count = 30) => ask("radio-tag", tag, { count }) as Promise<Card[]>,
  /** What most people listen to, in a country ("NL") or everywhere (""). */
  top: (country = "", count = 30) => ask("radio-top", country, { count }) as Promise<Card[]>,
};
export type Podcast = { id: string; title: string; sub?: string; text?: string; art?: string; episodes: Card[] };
/** Podcasts: Apple's podcast search finds them, and reely reads their feeds.
 * For apps with "itunes.apple.com" in sites, and "reely": 7. search gives
 * album cards; podcast(id) the podcast with its episodes, the newest first, as
 * sound cards; play one with { podcast: card.id }. */
export const podcasts = {
  search: (text: string, count = 24) => ask("podcast-search", text, { count }) as Promise<Card[]>,
  podcast: (id: string) => ask("podcast", id) as Promise<Podcast>,
};

/** What people chose in your app's settings ("reely": 8), by the ids in
 * "settings" in app.json: { country: "NL", clock: true }. A setting that was
 * never touched has its default. When somebody changes one, reely asks home()
 * again. */
export const settings = <T extends Record<string, string | boolean> = Record<string, string | boolean>>() => ask("settings", "") as Promise<T>;

/** What your app remembers on this box: a text, a number, a list, anything that
 * JSON can hold, up to 64 kB for all of it ("reely": 5). It's gone when somebody
 * removes the app completely. Which channels people follow, Watch later and
 * how far they watched is reely's work already. */
export const memory = {
  get: <T>(key: string) => ask("recall", key) as Promise<T | null>,
  /** null forgets it. */
  set: (key: string, value: unknown) => ask("remember", key, { value: value ?? null }) as Promise<void>,
};

let answers: App | undefined;
export function app(a: App) { answers = a; }

// ---- how reely talks to it: a line in, a line out ---------------------------
const send = (o: unknown) => {
  const bytes = new TextEncoder().encode("\u001ereely " + JSON.stringify(o) + "\n");
  for (let at = 0; at < bytes.length;) at += Deno.stdout.writeSync(bytes.subarray(at));
};
// What the app asks of reely.
const wishes = new Map<number, (o: { answer?: unknown; error?: string }) => void>();
let wished = 0;
const ask = (what: string, of: string, more = {}) =>
  new Promise<unknown>((yes, no) => {
    const want = ++wished;
    wishes.set(want, (o) => o.error === undefined ? yes(o.answer) : no(new Say(o.error)));
    send({ want, what, of, ...more });
  });
// What an app prints goes to reely's log.
console.log = console.info = console.debug = console.error;
addEventListener("unhandledrejection", (e) => { console.error(e.reason); e.preventDefault(); });

export async function serve() {
  if (!answers || typeof answers.home !== "function") throw new Error("main.ts has to call app({ home: ... })");
  send({ can: ["home", "search", "open", "play", "channel", "screen", "key", "tick", "watch", "voice"].filter((k) => typeof (answers as Record<string, unknown>)[k] === "function") });
  const answer = async (q: { id: number; ask: string; of?: string; count?: number }) => {
    try {
      const f = (answers as Record<string, ((of?: string, count?: number) => unknown) | undefined>)[q.ask];
      if (!f) throw new Error("this app has no " + q.ask);
      let got = await f.call(answers, q.of, q.count) as unknown;
      if (q.ask === "home" && got && typeof got === "object" && Symbol.asyncIterator in got) {
        let last: unknown = null;
        for await (const rows of got as AsyncIterable<unknown>) {
          last = rows;
          send({ id: q.id, part: rows });
        }
        got = last;
      }
      send({ id: q.id, answer: got ?? null });
    } catch (e) {
      console.error(q.ask + ":", e);
      send({ id: q.id, error: e instanceof Say ? e.message : "" });
    }
  };
  let rest = "";
  for await (const part of Deno.stdin.readable.pipeThrough(new TextDecoderStream())) {
    const lines = (rest + part).split("\n");
    rest = lines.pop()!;
    for (const l of lines) {
      if (!l) continue;
      const o = JSON.parse(l);
      if (o.got === undefined) answer(o);    // several at once
      else { wishes.get(o.got)?.(o); wishes.delete(o.got); }
    }
  }
  Deno.exit(0);
}
