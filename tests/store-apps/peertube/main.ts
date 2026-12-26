// PeerTube: free video sites all over the world, searched through Sepia Search
// (by Framasoft, who make PeerTube). reely asks the sites themselves.
import { app, peertube, Say } from "reely";

/** "name@site", or a channel's address: https://site/c/name, .../c/name@other.site/videos. */
function channelIn(text: string): string {
  const t = text.trim();
  const m = /^(?:https?:\/\/)?([^/\s@]+)\/(?:c|video-channels)\/([^/?#\s@]+)(?:@([^/?#\s]+))?/i.exec(t);
  const [name, site] = m ? [m[2], m[3] ?? m[1]] : t.replace(/^@/, "").split("@");
  if (!/^\w[\w.:-]*$/.test(name) || !site?.includes(".")) throw new Say("That isn't a channel. Type it as name@site, or paste its address.");
  return `${name}@${site.toLowerCase()}`;
}

app({
  home: async () => [{ title: "New on Framatube", items: await peertube.newest("framatube.org", 12) }].filter((r) => r.items.length),
  search: (text) => peertube.search(text),
  channel: (id, count) => peertube.channel(channelIn(id), count),
  play: (id) => ({ peertube: id }),
});
