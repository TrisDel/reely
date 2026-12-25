// What an app for reely imports: app() with its answers, and the cards.
//
// An app answers questions ("what's on your first page?"); reely draws the
// screens and plays the films. It runs by itself, locked up: it reaches the
// websites named in its app.json and nothing else on the box or at home.

/** Something to show: a film, a video. */
export type Card = {
  kind: "video" | "poster";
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
};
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
};
export type App = {
  /** The first page. When it takes a while, give what you have so far with
   * async *home() { yield some; … yield all; }: each time the whole page as it
   * is by then ("reely": 3). */
  home: () => Row[] | Promise<Row[]> | AsyncGenerator<Row[], void>;
  search?: (text: string) => Card[] | Promise<Card[]>;
  open?: (id: string) => Page | Promise<Page>;
  play?: (id: string) => Film | Promise<Film>;
};
/** What to play: the film itself (https, from one of your sites) or a
 * YouTube video by its id. With from and to (seconds) only that part. */
export type Film = ({ url: string } | { youtube: string }) & { from?: number; to?: number };

type WithoutKind = Omit<Card, "kind">;
/** A wide picture, 16:9. */
export const video = (card: WithoutKind): Card => ({ kind: "video", ...card });
/** A tall picture, 2:3. */
export const poster = (card: WithoutKind): Card => ({ kind: "poster", ...card });

/** Something the person may read: throw new Say("This film isn't there any more"). */
export class Say extends Error {}

/** A video on YouTube. about: roughly when it was put there (seconds since 1970). */
export type Tube = { id: string; title: string; art: string; seconds?: number; about?: number };
export type Chapter = { title: string; from: number; to: number };
/** YouTube, asked by reely itself: no key, no account. For apps with
 * "youtube.com" in sites, and "reely": 2. */
export const youtube = {
  /** A channel's newest videos, without Shorts: "@NBA". Up to 300; more take longer. */
  channel: (name: string, count = 30) => ask("channel", name, { count }) as Promise<Tube[]>,
  /** One video: its chapters, and exactly when it was put there (at, seconds
   * since 1970). A few seconds each, two at once; reely remembers them. */
  video: (id: string) => ask("video", id) as Promise<{ title: string; seconds?: number; at?: number; chapters: Chapter[] }>,
};

let answers: App | undefined;
export function app(a: App) { answers = a; }

// ---- how reely talks to it: a line in, a line out ---------------------------
const line = (o: unknown) => {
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
    line({ want, what, of, ...more });
  });
// What an app prints goes to reely's log.
console.log = console.info = console.debug = console.error;
addEventListener("unhandledrejection", (e) => { console.error(e.reason); e.preventDefault(); });

export async function serve() {
  if (!answers || typeof answers.home !== "function") throw new Error("main.ts has to call app({ home: ... })");
  line({ can: ["home", "search", "open", "play"].filter((k) => typeof (answers as Record<string, unknown>)[k] === "function") });
  const answer = async (q: { id: number; ask: string; of?: string }) => {
    try {
      const f = (answers as Record<string, ((of?: string) => unknown) | undefined>)[q.ask];
      if (!f) throw new Error("this app has no " + q.ask);
      let got = await f.call(answers, q.of) as unknown;
      if (q.ask === "home" && got && typeof got === "object" && Symbol.asyncIterator in got) {
        let last: unknown = null;
        for await (const rows of got as AsyncIterable<unknown>) {
          last = rows;
          line({ id: q.id, part: rows });
        }
        got = last;
      }
      line({ id: q.id, answer: got ?? null });
    } catch (e) {
      console.error(q.ask + ":", e);
      line({ id: q.id, error: e instanceof Say ? e.message : "" });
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
