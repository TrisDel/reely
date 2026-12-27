// Four clocks with the time in cities around the world. No network: the
// time and the time zones come from the box itself.
import { app, box, circle, line, type Scene, screen, settings, type Shape, words } from "reely";

type Chosen = { clock1: string; clock2: string; clock3: string; clock4: string; seconds: boolean };
const NAMES: Record<string, string> = {
  "Europe/Amsterdam": "Amsterdam", "Europe/London": "London", "Europe/Lisbon": "Lisbon", "Europe/Paris": "Paris", "Europe/Berlin": "Berlin",
  "Europe/Rome": "Rome", "Europe/Madrid": "Madrid", "Europe/Athens": "Athens", "Europe/Istanbul": "Istanbul", "Europe/Moscow": "Moscow",
  "Africa/Cairo": "Cairo", "Africa/Johannesburg": "Johannesburg", "Asia/Dubai": "Dubai", "Asia/Kolkata": "Delhi", "Asia/Bangkok": "Bangkok",
  "Asia/Singapore": "Singapore", "Asia/Shanghai": "Shanghai", "Asia/Tokyo": "Tokyo", "Australia/Sydney": "Sydney", "Pacific/Auckland": "Auckland",
  "America/Sao_Paulo": "São Paulo", "America/New_York": "New York", "America/Chicago": "Chicago", "America/Denver": "Denver",
  "America/Los_Angeles": "Los Angeles", "Pacific/Honolulu": "Honolulu", "America/Mexico_City": "Mexico City", "America/Toronto": "Toronto",
  "America/Curacao": "Curaçao", "Asia/Jakarta": "Jakarta",
};

// The hour, minute and second in a time zone, and the day there.
function there(zone: string, now: Date) {
  const parts = Object.fromEntries(new Intl.DateTimeFormat("en-GB", {
    timeZone: zone, hour: "2-digit", minute: "2-digit", second: "2-digit", hourCycle: "h23", weekday: "long", day: "numeric", month: "long",
  }).formatToParts(now).map((p) => [p.type, p.value]));
  return { h: Number(parts.hour), m: Number(parts.minute), s: Number(parts.second), day: `${parts.weekday} ${parts.day} ${parts.month}` };
}

function clock(zone: string, cx: number, cy: number, r: number, now: Date, seconds: boolean): Shape[] {
  const t = there(zone, now), night = t.h < 7 || t.h >= 20;
  const hand = (turn: number, length: number, width: number, color: string) =>
    line({ x: cx, y: cy, x2: cx + Math.sin(turn * 2 * Math.PI) * length, y2: cy - Math.cos(turn * 2 * Math.PI) * length, width, color });
  const shapes: Shape[] = [circle({ x: cx, y: cy, r, color: night ? "#1a1d2b" : "#f4f1ea" })];
  for (let i = 0; i < 12; i++) {
    const a = (i / 12) * 2 * Math.PI, inner = i % 3 === 0 ? r * 0.8 : r * 0.87;
    shapes.push(line({ x: cx + Math.sin(a) * inner, y: cy - Math.cos(a) * inner, x2: cx + Math.sin(a) * r * 0.94, y2: cy - Math.cos(a) * r * 0.94,
      width: i % 3 === 0 ? 8 : 4, color: night ? "#7d8497" : "#3b3f48" }));
  }
  const ink = night ? "#e9ecf5" : "#1b1d22";
  shapes.push(hand(((t.h % 12) + t.m / 60) / 12, r * 0.5, 14, ink), hand((t.m + t.s / 60) / 60, r * 0.76, 9, ink));
  if (seconds) shapes.push(hand(t.s / 60, r * 0.82, 4, "#e5534b"));
  shapes.push(circle({ x: cx, y: cy, r: 12, color: seconds ? "#e5534b" : ink }));
  shapes.push(words({ x: cx, y: cy + r + 30, w: 2 * r + 120, align: "center", text: NAMES[zone] ?? zone, size: 44, bold: true }));
  shapes.push(words({ x: cx, y: cy + r + 88, w: 2 * r + 120, align: "center", size: 30, color: "#9aa0aa",
    text: `${String(t.h).padStart(2, "0")}:${String(t.m).padStart(2, "0")} · ${t.day}` }));
  return shapes;
}

async function draw(): Promise<Scene> {
  const s = await settings<Chosen>(), now = new Date();
  const zones = [s.clock1, s.clock2, s.clock3, s.clock4];
  const shapes: Shape[] = [box({ x: 0, y: 0, w: 1920, h: 1080, color: "#0e1014" })];
  zones.forEach((z, i) => shapes.push(...clock(z, 240 + i * 480, 420, 190, now, s.seconds)));
  // The next second, or the next minute without a second hand.
  const after = s.seconds ? 1000 - now.getMilliseconds() + 5 : (60 - now.getSeconds()) * 1000 - now.getMilliseconds() + 5;
  return { background: "#0e1014", shapes, after };
}

app({
  home: async () => {
    const s = await settings<Chosen>();
    const names = [s.clock1, s.clock2, s.clock3, s.clock4].map((z) => NAMES[z] ?? z);
    return [{ title: "Clocks", items: [screen({ id: "clocks", title: "Time around the world", sub: names.join(", ") })] }];
  },
  screen: () => draw(),
  key: () => draw(),
  tick: () => draw(),
});
