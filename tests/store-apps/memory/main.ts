// Memory: turn over two cards at a time and find the pairs. Everything is
// drawn here, on reely's sheet of 1920 × 1080; reely sends the keys.
import { app, box, circle, line, memory, type Key, type Scene, screen, type Shape, words } from "reely";

type Size = { id: string; title: string; cols: number; rows: number };
const SIZES: Size[] = [
  { id: "small", title: "12 cards", cols: 4, rows: 3 },
  { id: "large", title: "20 cards", cols: 5, rows: 4 },
];
// What's on a card: a shape and a colour, two of each.
const COLOURS = ["#f2a93b", "#4cb5f5", "#e5534b", "#57c785", "#b083f0", "#f0e14a", "#ec8fd0", "#9aa5b1", "#3ed3c4", "#ff8a5c"];
const SHAPES = ["dot", "square", "ring", "cross", "bar"] as const;

type Game = { size: Size; cards: { face: number; open: boolean; found: boolean }[]; at: number; turned: number[]; turns: number; won: boolean };
let game: Game | undefined;

function deal(size: Size): Game {
  const pairs = (size.cols * size.rows) / 2;
  const faces = [...Array(pairs).keys()].flatMap((f) => [f, f]);
  for (let i = faces.length - 1; i > 0; i--) {
    const j = Math.floor(Math.random() * (i + 1));
    [faces[i], faces[j]] = [faces[j], faces[i]];
  }
  return { size, cards: faces.map((face) => ({ face, open: false, found: false })), at: 0, turned: [], turns: 0, won: false };
}

function face(n: number, x: number, y: number, s: number): Shape[] {
  const colour = COLOURS[n % COLOURS.length], kind = SHAPES[Math.floor(n / 2) % SHAPES.length], r = s * 0.28;
  switch (kind) {
    case "dot": return [circle({ x, y, r, color: colour })];
    case "square": return [box({ x: x - r, y: y - r, w: 2 * r, h: 2 * r, radius: r * 0.25, color: colour })];
    case "ring": return [circle({ x, y, r, border: r * 0.35, borderColor: colour })];
    case "cross": return [line({ x: x - r, y: y - r, x2: x + r, y2: y + r, width: r * 0.4, color: colour }), line({ x: x - r, y: y + r, x2: x + r, y2: y - r, width: r * 0.4, color: colour })];
    case "bar": return [box({ x: x - r, y: y - r * 0.35, w: 2 * r, h: r * 0.7, radius: r * 0.35, color: colour })];
  }
}

async function draw(g: Game, after?: number): Promise<Scene> {
  const { cols, rows } = g.size, gap = 26, top = 215;
  const s = Math.min((1700 - gap * (cols - 1)) / cols, (1080 - top - 80 - gap * (rows - 1)) / rows);
  const left = (1920 - (cols * s + (cols - 1) * gap)) / 2;
  const shapes: Shape[] = [
    words({ x: 960, y: 50, w: 1600, align: "center", text: g.won ? "You found them all!" : "Memory", size: 64, bold: true }),
    words({ x: 960, y: 128, w: 1600, align: "center", size: 30, color: "#9aa0aa",
      text: g.won ? `In ${g.turns} turns. ${await best(g)} Press OK to play again.` : `Turns: ${g.turns}. Arrows to move, OK to turn a card over.` }),
  ];
  g.cards.forEach((c, i) => {
    const x = left + (i % cols) * (s + gap), y = top + Math.floor(i / cols) * (s + gap);
    const here = i === g.at && !g.won;
    if (here) shapes.push(box({ x: x - 12, y: y - 12, w: s + 24, h: s + 24, radius: 30, border: 8, borderColor: "#ffffff" }));
    if (c.open || c.found) {
      shapes.push(box({ x, y, w: s, h: s, radius: 22, color: c.found ? "#1c2a22" : "#2a2d35" }));
      shapes.push(...face(c.face, x + s / 2, y + s / 2, s).map((f) => ({ ...f, opacity: c.found ? 0.55 : 1 })));
    } else {
      shapes.push(box({ x, y, w: s, h: s, radius: 22, color: "#2f6fd6" }));
      shapes.push(box({ x: x + s * 0.18, y: y + s * 0.18, w: s * 0.64, h: s * 0.64, radius: 16, border: 4, borderColor: "#ffffff40" }));
    }
  });
  return { background: "#101218", shapes, after };
}

async function best(g: Game): Promise<string> {
  const key = "best-" + g.size.id, was = await memory.get<number>(key);
  if (was === null || g.turns < was) {
    await memory.set(key, g.turns);
    return was === null ? "" : "That's your best game yet.";
  }
  return `Your best is ${was}.`;
}

app({
  home: async () => [{
    title: "Play",
    items: await Promise.all(SIZES.map(async (s) => {
      const b = await memory.get<number>("best-" + s.id);
      return screen({ id: s.id, title: s.title, sub: b === null ? "Not played yet" : `Your best: ${b} turns` });
    })),
  }],
  screen: (id) => draw(game = deal(SIZES.find((s) => s.id === id) ?? SIZES[0])),
  key: (k: Key) => {
    const g = game ??= deal(SIZES[0]);
    if (g.won) return k === "ok" ? draw(game = deal(g.size)) : draw(g);
    // Two that didn't match close by themselves (tick), or with the next key.
    if (g.turned.length === 2) close(g);
    const { cols } = g.size, n = g.cards.length;
    if (k === "left" && g.at % cols > 0) g.at--;
    else if (k === "right" && g.at % cols < cols - 1 && g.at + 1 < n) g.at++;
    else if (k === "up" && g.at >= cols) g.at -= cols;
    else if (k === "down" && g.at + cols < n) g.at += cols;
    else if (k === "ok") {
      const c = g.cards[g.at];
      if (c.open || c.found) return draw(g);
      c.open = true;
      g.turned.push(g.at);
      if (g.turned.length === 2) {
        g.turns++;
        const [a, b] = g.turned.map((i) => g.cards[i]);
        if (a.face === b.face) {
          a.found = b.found = true;
          g.turned = [];
          g.won = g.cards.every((x) => x.found);
        } else return draw(g, 1100);
      }
    }
    return draw(g);
  },
  tick: () => {
    const g = game ??= deal(SIZES[0]);
    if (g.turned.length === 2) close(g);
    return draw(g);
  },
});

function close(g: Game) {
  for (const i of g.turned) g.cards[i].open = false;
  g.turned = [];
}
