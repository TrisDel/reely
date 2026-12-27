// Podcasts. Apple's charts say what's popular, its search finds the rest,
// and reely reads each podcast's own feed for the episodes. No account, no key.
import { album, app, type Card, type Page, podcasts, type Row, Say, settings } from "reely";

const CHARTS = "https://rss.marketingtools.apple.com/api/v2";
const NAMES: Record<string, string> = {
  nl: "the Netherlands", be: "Belgium", de: "Germany", fr: "France", gb: "the United Kingdom", ie: "Ireland", es: "Spain", it: "Italy",
  se: "Sweden", dk: "Denmark", no: "Norway", us: "the United States", ca: "Canada", au: "Australia",
};

type Chart = { feed?: { results?: { id: string; name: string; artistName?: string; artworkUrl100?: string }[] } };
async function chart(country: string): Promise<Card[]> {
  const r = await fetch(`${CHARTS}/${country}/podcasts/top/30/podcasts.json`, { signal: AbortSignal.timeout(15000) });
  if (!r.ok) throw new Error(`${r.status} from the charts`);
  const j = await r.json() as Chart;
  // The pictures are small in the list; the same address gives bigger ones.
  return (j.feed?.results ?? []).filter((p) => /^\d+$/.test(p.id)).map((p) =>
    album({ id: p.id, title: p.name, sub: p.artistName, art: p.artworkUrl100?.replace(/\/\d+x\d+bb\./, "/600x600bb.") })
  );
}

// When the charts don't answer: a few subjects, found with the search.
const SUBJECTS: [string, string][] = [["News", "daily news"], ["History", "history"], ["Science", "science"], ["Stories", "storytelling"], ["Comedy", "comedy"]];

async function home(): Promise<Row[]> {
  const problems: string[] = [];
  const { charts } = await settings<{ charts: string }>();
  // What's popular there, and in the United States, where most podcasts are made.
  const countries = [...new Set([charts, "us"])];
  let rows = (await Promise.all(countries.map(async (c) => ({ title: `Popular in ${NAMES[c] ?? c}`, items: await chart(c).catch((e) => { problems.push(String(e)); return []; }) }))))
    .filter((r) => r.items.length);
  if (!rows.length) {
    console.log("The charts didn't answer:", problems.join("; "));
    rows = (await Promise.all(SUBJECTS.map(async ([title, words]) => ({ title, items: await podcasts.search(words, 20).catch(() => []) }))))
      .filter((r) => r.items.length);
  }
  if (!rows.length) throw new Say("Apple's podcast search didn't answer. Try again in a moment.");
  return rows;
}

const day = (at?: number) => at ? new Date(at * 1000).toLocaleDateString("en-GB", { day: "numeric", month: "long", year: "numeric" }) : undefined;

async function open(id: string): Promise<Page> {
  const p = await podcasts.podcast(id);
  // Rows of 60: the newest first.
  const rows: Row[] = [];
  const all = p.episodes.map((e) => ({ ...e, sub: day(e.at) }));
  for (let i = 0; i < all.length && rows.length < 5; i += 60) rows.push({ title: i ? "Older" : "Episodes", items: all.slice(i, i + 60) });
  return { title: p.title, facts: [p.sub ?? "", `${p.episodes.length} episodes`].filter((f) => f), text: p.text, art: p.art, rows };
}

app({
  home,
  search: (text) => podcasts.search(text, 30),
  open,
  play: (id) => ({ podcast: id }),
});
