// Films up to 1930 from the Internet Archive (archive.org), which hands them
// out for free: a search, a list of files per film, no account and no key.
import { app, type Card, type Page, poster, type Row, Say } from "reely";

const SITE = "https://archive.org";
const FILMS = "mediatype:movies AND (collection:feature_films OR collection:silent_films) AND year:[1890 TO 1930]";
const ROWS: [string, string][] = [
  ["Most watched", ""],
  ["Comedies", "subject:(comedy OR slapstick)"],
  ["Thrillers and horror", "subject:(horror OR thriller OR mystery OR crime)"],
  ["Adventure and westerns", "subject:(adventure OR western)"],
  ["Drama and romance", "subject:(drama OR romance)"],
  ["Strange worlds", "subject:(fantasy OR \"science fiction\" OR sci-fi)"],
];

// The Archive gives one value as itself and several as a list.
type Some = string | string[] | number | undefined;
const all = (v: Some) => (Array.isArray(v) ? v : v === undefined ? [] : [String(v)]).map((s) => String(s).trim()).filter((s) => s);
const one = (v: Some) => all(v)[0] ?? "";

async function get(path: string) {
  const r = await fetch(SITE + path, { signal: AbortSignal.timeout(20000) });
  if (!r.ok) throw new Error(`${r.status} from ${path}`);
  return await r.json();
}

/** "The General (1926) Buster Keaton [HD]" is The General. */
function nameOf(title: string) {
  const short = title.replace(/\s*[([{].*$/, "").replace(/\s+[-–|:]?\s*(18|19)\d\d\b.*$/, "").trim();
  return short || title.trim();
}

async function films(more: string, count: number, not = ""): Promise<Card[]> {
  const q = new URLSearchParams({ q: FILMS + (more ? ` AND ${more}` : ""), rows: String(count * 2), page: "1", output: "json" });
  for (const f of ["identifier", "title", "year"]) q.append("fl[]", f);
  q.append("sort[]", "downloads desc");
  const docs = (await get("/advancedsearch.php?" + q)).response?.docs ?? [];
  // The same film is often there more than once: the most watched copy counts.
  const seen = new Set([not]), cards: Card[] = [];
  for (const d of docs) {
    const title = nameOf(one(d.title)), id = one(d.identifier);
    if (!id || !title || seen.has(title.toLowerCase()) || cards.length >= count) continue;
    seen.add(title.toLowerCase());
    cards.push(poster({ id, title, sub: one(d.year), art: `${SITE}/services/img/${encodeURIComponent(id)}`, web: `${SITE}/details/${encodeURIComponent(id)}` }));
  }
  return cards;
}

const plain = (html: string) =>
  html.replace(/<(br|\/p|\/div)[^>]*>/gi, "\n").replace(/<[^>]*>/g, "").replace(/&nbsp;/g, " ").replace(/&quot;/g, '"')
    .replace(/&#0?39;|&apos;/g, "'").replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/&amp;/g, "&")
    .replace(/https?:\/\/\S+/g, "").replace(/[ \t]+/g, " ").replace(/\s*\n\s*/g, "\n").trim();

type File = { name: string; format?: string; length?: string; height?: string; private?: string };
/** "4680.5" or "1:18:00", in seconds. */
const seconds = (l?: string) => (l ?? "").split(":").reduce((sum, n) => sum * 60 + (parseFloat(n) || 0), 0);

/** The file to play: the longest part, then one a small box decodes easily, then the sharpest up to 1080 lines. */
function best(files: File[]): File | undefined {
  const good = (f: File) => /\.(mp4|m4v)$/i.test(f.name) ? 3 : /\.(mkv|ogv|mpe?g|avi)$/i.test(f.name) ? 1 : 0;
  const height = (f: File) => { const h = Number(f.height) || 1; return h > 1080 ? 1 / h : h; };
  const films = files.filter((f) => good(f) > 0 && f.private !== "true");
  const longest = Math.max(0, ...films.map((f) => seconds(f.length)));
  return films.filter((f) => longest === 0 || seconds(f.length) > longest * 0.9)
    .sort((a, b) => good(b) - good(a) || height(b) - height(a))[0];
}

app({
  home: async () => {
    const rows = await Promise.allSettled(ROWS.map(async ([title, more]): Promise<Row> => ({ title, items: await films(more, 20) })));
    const good = rows.flatMap((r) => r.status === "fulfilled" ? [r.value] : []);
    for (const r of rows) if (r.status === "rejected") console.log("a row is missing:", String(r.reason));
    if (!good.length) throw new Say("The Internet Archive doesn't answer right now.");
    return good;
  },

  search: (text) => {
    const words = text.toLowerCase().match(/[\p{L}\p{N}]+/gu) ?? [];
    return words.length ? films(words.map((w) => `(title:${w}* OR creator:${w}* OR subject:${w})`).join(" AND "), 30) : [];
  },

  open: async (id): Promise<Page> => {
    const { metadata: m, files } = await get("/metadata/" + encodeURIComponent(id));
    if (!m) throw new Say("This film isn't at the Internet Archive any more.");
    const title = nameOf(one(m.title)), year = one(m.year) || (/\d{4}/.exec(one(m.date))?.[0] ?? "");
    const minutes = Math.round(seconds(best(files ?? [])?.length) / 60);
    const length = minutes >= 60 ? `${Math.floor(minutes / 60)}h ${minutes % 60}m` : minutes > 0 ? `${minutes}m` : "";
    const by = one(m.director) || one(m.creator);
    const text = plain(all(m.description).join("\n"));
    const kind = /comedy|slapstick|horror|thriller|mystery|crime|adventure|western|drama|romance|fantasy|science fiction/i
      .exec(all(m.subject).join(" "))?.[0].toLowerCase();
    const like = await films(kind ? `subject:"${kind}"` : year ? `year:[${Number(year) - 2} TO ${Number(year) + 2}]` : "", 12, title.toLowerCase())
      .catch(() => []);
    return {
      title, text: text.length > 600 ? text.slice(0, 600).replace(/\s+\S*$/, "") + " …" : text,
      facts: [year, length, by.length < 60 ? by : ""].filter((f) => f),
      art: `${SITE}/services/img/${encodeURIComponent(id)}`, from: "the Internet Archive",
      rows: like.length ? [{ title: "More like this", items: like }] : [],
    };
  },

  play: async (id) => {
    const file = best((await get("/metadata/" + encodeURIComponent(id))).files ?? []);
    if (!file) throw new Say("There's nothing to play for this one.");
    return { url: `${SITE}/download/${encodeURIComponent(id)}/${file.name.split("/").map(encodeURIComponent).join("/")}` };
  },
});
