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
const KINDS: [string, string][] = [["News and talk", "news"], ["Jazz", "jazz"], ["Classical", "classical"], ["Chill", "chillout"], ["Rock", "rock"], ["Pop", "pop"]];

async function* home(): AsyncGenerator<Row[]> {
  const { country, kinds } = await settings<{ country: string; kinds: boolean }>();
  const wanted: [string, () => ReturnType<typeof radio.top>][] = [];
  if (country) wanted.push([`Most listened to in ${NAMES[country] ?? country}`, () => radio.top(country, 40)]);
  wanted.push([country ? "Most listened to everywhere" : "Most listened to", () => radio.top("", 30)]);
  if (kinds) for (const [title, tag] of KINDS) wanted.push([title, () => radio.tag(tag, 20)]);
  const rows: (Row | null)[] = wanted.map(() => null);
  // Each row as soon as it's there, in its own place.
  const asked = wanted.map(([title, get], i) =>
    get().then((items) => { if (items.length) rows[i] = { title, items }; }).catch(() => {})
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
  search: (text) => radio.search(text, 40),
  play: (id) => ({ radio: id }),
});
