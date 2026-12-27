// Radio stations from everywhere. The list is Radio Browser's, which
// volunteers keep up to date; reely asks it, because the stations themselves
// are on thousands of sites. Every card is a station: OK plays it in reely's
// music player, which also shows the song that's on, when a station says so.
import { app, radio, type Row, Say, settings } from "reely";

// The names of the countries in "Stations from", as app.json has them.
const NAMES: Record<string, string> = {
  NL: "the Netherlands", BE: "Belgium", DE: "Germany", FR: "France", GB: "the United Kingdom", IE: "Ireland", ES: "Spain", IT: "Italy",
  PT: "Portugal", AT: "Austria", CH: "Switzerland", DK: "Denmark", SE: "Sweden", NO: "Norway", FI: "Finland", PL: "Poland", GR: "Greece",
  TR: "Turkey", US: "the United States", CA: "Canada", BR: "Brazil", MX: "Mexico", AU: "Australia", JP: "Japan", IN: "India", ZA: "South Africa",
};
// Up to 18 kinds, so that with the two rows of what's popular there are 20.
const KINDS: [string, string, string?][] = [
  ["News and talk", "news"], ["Pop", "pop"], ["Rock", "rock"], ["Dance", "dance"], ["Electronic", "electronic", "electro"],
  ["Hip hop", "hip hop", "hiphop"], ["Soul and R&B", "soul", "rnb"], ["Jazz", "jazz"], ["Blues", "blues"], ["Classical", "classical"],
  ["Country", "country"], ["Reggae", "reggae"], ["Latin", "latin"], ["Metal", "metal"], ["Indie", "indie"],
  ["The 80s", "80s", "name:80s"], ["The 90s", "90s", "name:90s"], ["Chill", "chillout", "chill"],
];

async function* home(): AsyncGenerator<Row[]> {
  const { country, kinds } = await settings<{ country: string; kinds: boolean }>();
  const wanted: [string, () => ReturnType<typeof radio.top>][] = [];
  if (country) wanted.push([`Most listened to in ${NAMES[country] ?? country}`, () => radio.top(country, 40)]);
  wanted.push([country ? "Most listened to everywhere" : "Most listened to", () => radio.top("", 30)]);
  // Some kinds go by two names on Radio Browser, or only by the stations' names:
  // the second when the first has none.
  if (kinds) for (const [title, tag, other] of KINDS) wanted.push([title, async () => {
    const found = await radio.tag(tag, 20);
    if (found.length || !other) return found;
    return other.startsWith("name:") ? await radio.search(other.slice(5), 20) : await radio.tag(other, 20);
  }]);
  const rows: (Row | null)[] = wanted.map(() => null);
  // Each row as soon as it's there, in its own place.
  const asked = wanted.map(([title, get], i) =>
    get().then((items) => { if (items.length) rows[i] = { title, items }; else console.log(`Radio Browser has no stations for "${title}"`); })
      .catch((e) => console.log(`"${title}": ${e}`))
  );
  for (const one of asked) {
    await one;
    const some = rows.filter((r): r is Row => !!r);
    if (some.length) yield some;
  }
  if (!rows.some((r) => r)) throw new Say("Radio Browser didn't answer. Try again in a moment.");
}

app({
  home,
  // A station's name, or a kind of music: "jazz" finds both.
  search: async (text) => {
    const [named, kind] = await Promise.all([radio.search(text, 40), radio.tag(text.trim().toLowerCase(), 20).catch(() => [])]);
    const seen = new Set(named.map((c) => c.id));
    return [...named, ...kind.filter((c) => !seen.has(c.id))].slice(0, 60);
  },
  play: (id) => ({ radio: id }),
});
