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
  /** The first page. */
  home: () => Row[] | Promise<Row[]>;
  search?: (text: string) => Card[] | Promise<Card[]>;
  open?: (id: string) => Page | Promise<Page>;
  /** The film itself, https, from one of your sites. */
  play?: (id: string) => { url: string } | Promise<{ url: string }>;
};

type WithoutKind = Omit<Card, "kind">;
/** A wide picture, 16:9. */
export const video = (card: WithoutKind): Card => ({ kind: "video", ...card });
/** A tall picture, 2:3. */
export const poster = (card: WithoutKind): Card => ({ kind: "poster", ...card });

/** Something the person may read: throw new Say("This film isn't there any more"). */
export class Say extends Error {}

let answers: App | undefined;
export function app(a: App) { answers = a; }

// ---- how reely talks to it: a line in, a line out ---------------------------
const line = (o: unknown) => {
  const bytes = new TextEncoder().encode("\u001ereely " + JSON.stringify(o) + "\n");
  for (let at = 0; at < bytes.length;) at += Deno.stdout.writeSync(bytes.subarray(at));
};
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
      line({ id: q.id, answer: await f.call(answers, q.of) ?? null });
    } catch (e) {
      console.error(q.ask + ":", e);
      line({ id: q.id, error: e instanceof Say ? e.message : "" });
    }
  };
  let rest = "";
  for await (const part of Deno.stdin.readable.pipeThrough(new TextDecoderStream())) {
    const lines = (rest + part).split("\n");
    rest = lines.pop()!;
    for (const l of lines) if (l) answer(JSON.parse(l));    // several at once
  }
  Deno.exit(0);
}
