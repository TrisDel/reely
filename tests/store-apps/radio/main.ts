// Radio stations from everywhere. The list is Radio Browser's, which
// volunteers keep up to date; reely asks it, because the stations themselves
// are on thousands of sites. Every card is a station: OK plays it in reely's
// music player, which also shows the song that's on, when a station says so.
import { app, radio, type Row, Say } from "reely";

const ROWS: [string, () => ReturnType<typeof radio.top>][] = [
  ["Most listened to", () => radio.top("", 30)],
  ["In the Netherlands", () => radio.top("NL", 30)],
  ["In Belgium", () => radio.top("BE", 20)],
  ["In the United Kingdom", () => radio.top("GB", 20)],
  ["News and talk", () => radio.tag("news", 20)],
  ["Jazz", () => radio.tag("jazz", 20)],
  ["Classical", () => radio.tag("classical", 20)],
  ["Chill", () => radio.tag("chillout", 20)],
  ["Rock", () => radio.tag("rock", 20)],
  ["Pop", () => radio.tag("pop", 20)],
];

async function* home(): AsyncGenerator<Row[]> {
  const rows: (Row | null)[] = ROWS.map(() => null);
  // Each row as soon as it's there, in its own place.
  const asked = ROWS.map(([title, get], i) =>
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
