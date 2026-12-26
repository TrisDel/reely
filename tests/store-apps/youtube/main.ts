// YouTube without an account: a search, and channels to follow. reely asks
// YouTube, keeps the channels, and puts their new videos on the first page.
import { app, type Card, Say, type Tube, video, youtube } from "reely";

const card = (t: Tube): Card =>
  video({ id: t.id, title: t.title, sub: t.by?.name, art: t.art, seconds: t.seconds, at: t.about, live: t.live, by: t.by, web: `https://www.youtube.com/watch?v=${t.id}` });

/** What somebody types to follow a channel: its address, "@name", or just the name. */
function channelIn(text: string): string {
  const t = text.trim();
  const m = /^(?:https?:\/\/)?(?:www\.|m\.)?youtube\.com\/(?:channel\/(UC[\w-]{22})|(@[^/?#\s]+))/i.exec(t);
  if (m) return m[1] ?? decodeURIComponent(m[2]);
  if (/^UC[\w-]{22}$/.test(t) || t.startsWith("@")) return t;
  if (/^[\w.-]{2,60}$/.test(t)) return "@" + t;
  throw new Say("That isn't a channel. Type its name as YouTube shows it, with the @, or paste its address.");
}

app({
  home: () => [],                 // the channels, Continue watching and Watch later are reely's
  search: async (text) => (await youtube.search(text)).map(card),
  channel: async (id, count) => (await youtube.channel(channelIn(id), count)).map(card),
  play: (id) => ({ youtube: id }),
});
