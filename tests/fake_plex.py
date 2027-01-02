#!/usr/bin/env python3
"""A tiny fake Plex for reely's tests: plex.tv and one Plex Media Server.

One process answers both, so reely is pointed at it with REEL_PLEX_TV:

  plex.tv:  POST /api/v2/pins, GET /api/v2/pins/<id> (claimed by the
            "user" on the second look), GET /api/v2/user, GET
            /api/home/users (XML, like plex.tv), POST
            /api/home/users/<id>/switch, GET /api/v2/resources
  server:   /identity, /library/sections, .../all, /library/onDeck,
            /library/metadata/<id> (+ /children, /allLeaves, /similar),
            /hubs/search, /:/scrobble, /:/unscrobble, /:/timeline,
            /video/:/transcode/universal/stop, /photo/:/transcode

The account's resources list this server twice: as "Plex Sam" (owned;
its first address doesn't answer, the second does) and as "Jan's Plex"
(shared by Jan, at an address nobody answers).

    python3 tests/fake_plex.py [--port N] [--home] [--media FILE]

--home: the account has a Plex Home with a second user ("Kids", PIN 1234).
Prints "PORT n" first; then one line per request worth checking.
"""
import argparse
import json
import math
import os
import re
import struct
import sys
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

USER_TOKEN = "plexuser1"
KIDS_TOKEN = "plexkids2"
SERVER_TOKEN = "srvtok9"
MACHINE = "machine-sam"
HLS = None
MEDIA = None   # --media FILE: every film and episode plays this file
def _png(rgb=(58, 61, 69)):
    """A one-pixel picture: what the photo scaler answers with."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    raw = b"\x00" + bytes(rgb)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


PNG = _png()
COVERS = {"/311/": (32, 96, 140), "/313/": (168, 74, 48), "/301/": (96, 70, 130), "/302/": (60, 120, 90), "/390/": (190, 140, 50)}

SECTIONS = [
    {"key": "1", "type": "movie", "title": "Movies", "composite": "/library/sections/1/composite/1"},
    {"key": "2", "type": "show", "title": "TV Shows", "art": "/library/sections/2/art"},
    {"key": "3", "type": "artist", "title": "Music"},
]


def movie(key, title, year, codec, depth, offset=0, views=0):
    return {"ratingKey": key, "key": f"/library/metadata/{key}", "type": "movie", "title": title, "year": year,
            "summary": f"{title} summary.", "contentRating": "R", "audienceRating": 8.1, "duration": 6_000_000,
            "viewOffset": offset, "viewCount": views, "librarySectionID": "1",
            "thumb": f"/library/metadata/{key}/thumb/1", "art": f"/library/metadata/{key}/art/1",
            "Genre": [{"tag": "Crime"}],
            "Media": [{"videoCodec": codec, "videoResolution": "1080", "audioChannels": 6, "duration": 6_000_000,
                       "Part": [{"key": f"/library/parts/{key}/1/file.mkv",
                                 "Stream": [{"streamType": 1, "codec": codec, "bitDepth": depth},
                                            {"streamType": 2, "codec": "ac3", "languageCode": "eng"},
                                            {"streamType": 3, "codec": "srt", "key": f"/library/streams/{key}9",
                                             "languageCode": "nld", "title": "Dutch"}]}]}],
            "Role": [{"id": 501, "tag": "Al Pacino", "role": "Vincent Hanna", "thumb": "https://metadata.example/al.jpg"}],
            "Director": [{"id": 502, "tag": "Michael Mann"}]}


ITEMS = {}
for m in (movie("101", "Heat", 1995, "h264", 8, offset=600_000),
          movie("102", "Arrival", 2016, "hevc", 10)):
    ITEMS[m["ratingKey"]] = m
OFF_DECK = False      # --off-deck: as Plex does after a while, nothing on deck
ITEMS["201"] = {"ratingKey": "201", "type": "show", "title": "Severance", "year": 2022, "summary": "Work.",
                "leafCount": 3, "viewedLeafCount": 1, "librarySectionID": "2",
                "thumb": "/library/metadata/201/thumb/1", "art": "/library/metadata/201/art/1"}
for key, idx in (("211", 1), ("212", 2)):
    ITEMS[key] = {"ratingKey": key, "type": "season", "title": f"Season {idx}", "index": idx,
                  "parentRatingKey": "201", "parentTitle": "Severance", "leafCount": 2 if idx == 1 else 1,
                  "viewedLeafCount": 1 if idx == 1 else 0, "thumb": f"/library/metadata/{key}/thumb/1"}
for key, s, e, title, offset, views in (("2111", 1, 1, "Good News About Hell", 0, 1),
                                        ("2112", 1, 2, "Half Loop", 900_000, 0),
                                        ("2121", 2, 1, "Hello, Ms. Cobel", 0, 0)):
    ITEMS[key] = {"ratingKey": key, "type": "episode", "title": title, "index": e, "parentIndex": s,
                  "parentRatingKey": f"21{s}", "grandparentRatingKey": "201", "grandparentTitle": "Severance",
                  "duration": 3_000_000, "viewOffset": offset, "viewCount": views,
                  "thumb": f"/library/metadata/{key}/thumb/1", "grandparentThumb": "/library/metadata/201/thumb/1",
                  "grandparentArt": "/library/metadata/201/art/1",
                  "Media": [{"videoCodec": "h264", "duration": 3_000_000,
                             "Part": [{"key": f"/library/parts/{key}/1/file.mkv", "Stream": []}]}]}
# --lively-deck (for trying the TV by hand): On Deck changes as you watch,
# and a second show is being watched, so Next Up has more than one.
LIVELY = "--lively-deck" in sys.argv
LAST_VIEWED = {"201": 2, "202": 1}    # show -> when it was last watched (for On Deck's order)


def _second_show():
    ITEMS["202"] = {"ratingKey": "202", "type": "show", "title": "Slow Horses", "year": 2022, "summary": "Spies.",
                    "leafCount": 2, "viewedLeafCount": 1, "librarySectionID": "2",
                    "thumb": "/library/metadata/202/thumb/1", "art": "/library/metadata/202/art/1"}
    ITEMS["221"] = {"ratingKey": "221", "type": "season", "title": "Season 1", "index": 1, "parentRatingKey": "202",
                    "parentTitle": "Slow Horses", "leafCount": 2, "viewedLeafCount": 1, "thumb": "/library/metadata/221/thumb/1"}
    for key, e, title, views in (("2211", 1, "Failure's Contagious", 1), ("2212", 2, "Work Drinks", 0)):
        ITEMS[key] = {"ratingKey": key, "type": "episode", "title": title, "index": e, "parentIndex": 1,
                      "parentRatingKey": "221", "grandparentRatingKey": "202", "grandparentTitle": "Slow Horses",
                      "duration": 3_000_000, "viewOffset": 0, "viewCount": views,
                      "thumb": f"/library/metadata/{key}/thumb/1", "grandparentThumb": "/library/metadata/202/thumb/1",
                      "grandparentArt": "/library/metadata/202/art/1",
                      "Media": [{"videoCodec": "h264", "duration": 3_000_000,
                                 "Part": [{"key": f"/library/parts/{key}/1/file.mkv", "Stream": []}]}]}


if LIVELY:
    _second_show()
    for _v in ITEMS.values():               # as long as the test video: watched to the end
        if _v.get("type") == "episode":
            _v["duration"] = _v["Media"][0]["duration"] = 5_000
            _v["viewOffset"] = min(_v["viewOffset"], 2_000)


def on_deck():
    """Like Plex: films part-way through, and each show's episode in progress or next, the last watched first."""
    out = [ITEMS["101"]] if ITEMS["101"].get("viewOffset") and not ITEMS["101"].get("viewCount") else []
    for show in sorted(LAST_VIEWED, key=lambda k: -LAST_VIEWED[k]):
        eps = sorted((v for v in ITEMS.values() if v.get("grandparentRatingKey") == show),
                     key=lambda v: (v["parentIndex"], v["index"]))
        nxt = next((v for v in eps if not v.get("viewCount")), None)
        if nxt:
            out.append(nxt)
    return out


# Music: Mira Vale (two albums, one without a cover) and The Low Tide.
def _artist(key, title):
    ITEMS[key] = {"ratingKey": key, "type": "artist", "title": title, "librarySectionID": "3",
                  "thumb": f"/library/metadata/{key}/thumb/1"}


def _album(key, artist, title, year, songs, cover=True, seconds=6):
    ITEMS[key] = {"ratingKey": key, "type": "album", "title": title, "year": year, "parentRatingKey": artist,
                  "parentTitle": ITEMS[artist]["title"], "leafCount": len(songs), "librarySectionID": "3", "index": year,
                  **({"thumb": f"/library/metadata/{key}/thumb/1"} if cover else {})}
    for i, name in enumerate(songs, 1):
        t = f"{key}{i}"
        ITEMS[t] = {"ratingKey": t, "type": "track", "title": name, "index": i, "parentIndex": 1,
                    "parentRatingKey": key, "parentTitle": title, "grandparentRatingKey": artist,
                    "grandparentTitle": ITEMS[artist]["title"], "duration": seconds * 1000, "librarySectionID": "3",
                    **({"parentThumb": f"/library/metadata/{key}/thumb/1"} if cover else {}),
                    "Media": [{"Part": [{"key": f"/library/parts/{t}/1/file.wav"}]}]}


_artist("301", "Mira Vale")
_artist("302", "The Low Tide")
_album("311", "301", "Harbour Lights", 2019, ["First Ferry", "Salt & Glass", "Harbour Lights"])
_album("312", "301", "Winter Rooms", 2023, ["Frost", "Kettle Song"], cover=False)
_album("313", "302", "Long Way Down", 2008, ["Undertow", "Long Way Down"], seconds=100)
SECONDS = {}


def wav(key):
    """A few seconds of notes, a different one per song."""
    rate, n = 16000, int(ITEMS[key]["duration"] / 1000 * 16000)
    base = 110 * 2 ** ((int(key) % 24) / 12)
    out = bytearray()
    for i in range(n):
        t = i / rate
        beat = max(0.0, 1 - (t * 2 % 1) * 1.6)
        v = 0.30 * math.sin(2 * math.pi * base * t) + 0.18 * beat * math.sin(2 * math.pi * base * 4 * t) \
            + 0.10 * beat * math.sin(2 * math.pi * base * 13 * t)
        out += struct.pack("<h", int(v * 30000))
    return (b"RIFF" + struct.pack("<I", 36 + len(out)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
            + b"data" + struct.pack("<I", len(out)) + bytes(out))


def children(parent):
    kids = [v for v in ITEMS.values() if v.get("parentRatingKey") == parent]
    return sorted(kids, key=lambda v: v.get("index", 0))


def brief(item):
    """List entries carry no cast or streams, like the real server's."""
    return {k: v for k, v in item.items() if k not in ("Role", "Director")}


class Handler(BaseHTTPRequestHandler):
    home = False
    pins = {}
    port = 0

    def log_message(self, *args):
        pass

    def log(self, line):
        print(line, flush=True)

    def reply(self, code, body=b"", ctype="application/json", more=None):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        for name, value in (more or {}).items():
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def mc(self, **content):
        self.reply(200, {"MediaContainer": {"size": len(content.get("Metadata", [])), **content}})

    def handle_any(self, method):
        url = urlparse(self.path)
        path = url.path
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        token = self.headers.get("X-Plex-Token") or q.get("X-Plex-Token", "")
        client = self.headers.get("X-Plex-Client-Identifier", "")

        # ---- plex.tv
        if path == "/api/v2/pins" and method == "POST":
            pid = len(self.pins) + 1
            self.pins[pid] = {"looks": 0, "code": f"K7Q{pid}"}
            self.log(f"PIN {pid} client={client}")
            return self.reply(201, {"id": pid, "code": self.pins[pid]["code"], "authToken": None})
        if path.startswith("/api/v2/pins/"):
            pin = self.pins.get(int(path.rsplit("/", 1)[1]))
            if not pin:
                return self.reply(404, {"errors": []})
            pin["looks"] += 1
            return self.reply(200, {"id": 1, "code": pin["code"],
                                    "authToken": USER_TOKEN if pin["looks"] >= 2 else None})
        if path == "/api/v2/user":
            if token not in (USER_TOKEN, KIDS_TOKEN):
                return self.reply(401, {})
            kids = token == KIDS_TOKEN
            return self.reply(200, {"id": 2 if kids else 1, "username": "kids" if kids else "sam",
                                    "title": "Kids" if kids else "sam",
                                    "profile": {"defaultAudioLanguage": "nl", "defaultSubtitleLanguage": "en",
                                                "autoSelectSubtitle": 2, "autoSelectAudio": True}})
        if path == "/api/home/users":
            users = '<User id="1" title="sam" protected="0" admin="1"/>'
            if self.home:
                users += '<User id="2" title="Kids" protected="1" admin="0"/>'
            body = f'<?xml version="1.0" encoding="UTF-8"?><MediaContainer size="2">{users}</MediaContainer>'
            return self.reply(200, body.encode(), "application/xml")
        if path.startswith("/api/home/users/") and path.endswith("/switch"):
            uid = path.split("/")[4]
            if uid == "2" and q.get("pin") != "1234":
                return self.reply(401, b"<errors/>", "application/xml")
            tok = KIDS_TOKEN if uid == "2" else USER_TOKEN
            self.log(f"SWITCH {uid}")
            return self.reply(201, f'<user id="{uid}" authenticationToken="{tok}"/>'.encode(), "application/xml")
        if path == "/api/v2/resources":
            if token not in (USER_TOKEN, KIDS_TOKEN):
                return self.reply(401, [])
            here = {"protocol": "http", "address": "127.0.0.1", "port": self.port,
                    "uri": f"http://127.0.0.1:{self.port}", "local": True, "relay": False}
            nowhere = {"protocol": "http", "address": "127.0.0.1", "port": 9, "uri": "http://127.0.0.1:9",
                       "local": True, "relay": False}
            return self.reply(200, [
                {"name": "Plex Sam", "provides": "server", "clientIdentifier": MACHINE, "owned": True,
                 "accessToken": SERVER_TOKEN, "connections": [nowhere, here]},
                {"name": "Jan's Plex", "provides": "server", "clientIdentifier": "machine-jan", "owned": False,
                 "sourceTitle": "Jan", "accessToken": "jantok", "connections": [nowhere]},
                {"name": "Living room TV", "provides": "client,player", "clientIdentifier": "tv1"},
            ])

        # ---- the server
        if path == "/identity":
            return self.mc(machineIdentifier=MACHINE, version="1.40.0")
        if path.startswith("/photo/:/transcode"):
            album = [c for c in COVERS if c in q.get("url", "")]   # each album its own colour
            return self.reply(200, _png(COVERS[album[0]]) if album else PNG, "image/png")
        if token != SERVER_TOKEN:
            self.log(f"DENIED {path}")
            return self.reply(401, b"")
        self.log(f"REQ {method} {path} {json.dumps(q, sort_keys=True)}")
        if path.startswith("/library/parts/") and path.endswith(".wav"):
            key = path.split("/")[3]
            SECONDS[key] = SECONDS.get(key) or wav(key)
            return self.reply(200, SECONDS[key], "audio/wav")
        if path == "/playlists":
            return self.mc(Metadata=[{"ratingKey": "390", "type": "playlist", "title": "Sunday", "playlistType": "audio",
                                      "leafCount": 3, "composite": "/playlists/390/composite/1"}])
        if path == "/playlists/390/items":
            return self.mc(Metadata=[brief(ITEMS[k]) for k in ("3111", "3121", "3132")])
        if path.startswith("/library/parts/") and MEDIA:
            with open(MEDIA, "rb") as f:
                data = f.read()
            part = re.match(r"bytes=(\d+)-(\d*)", self.headers.get("Range", ""))
            if not part:
                return self.reply(200, data, "video/mp4", {"Accept-Ranges": "bytes"})
            first, last = int(part[1]), min(int(part[2] or len(data) - 1), len(data) - 1)
            return self.reply(206, data[first:last + 1], "video/mp4", {
                "Accept-Ranges": "bytes", "Content-Range": f"bytes {first}-{last}/{len(data)}"})
        if path == "/library/sections":
            return self.mc(Directory=SECTIONS)
        if path.startswith("/library/sections/") and path.endswith("/all"):
            sec = path.split("/")[3]
            items = [brief(v) for v in ITEMS.values() if v.get("librarySectionID") == sec]
            if sec == "3":
                want = {"8": "artist", "9": "album", "10": "track"}.get(q.get("type"), "artist")
                items = [v for v in items if v["type"] == want]
                if "viewCount>" in q:
                    items = [v for v in items if v["ratingKey"] == "313"]
            if "actor" in q:
                items = [v for v in items if v["ratingKey"] == "101" and q["actor"] == "501"]
            if "director" in q:
                items = [v for v in items if v["ratingKey"] == "101" and q["director"] == "501"]
            return self.mc(Metadata=sorted(items, key=lambda v: v["title"]))
        if path == "/library/onDeck":
            if LIVELY:
                return self.mc(Metadata=[brief(v) for v in on_deck()])
            return self.mc(Metadata=[brief(ITEMS[k]) for k in ("101", "2112", "2121")])
        if path.startswith("/library/metadata/"):
            parts = path.split("/")
            key = parts[3]
            item = ITEMS.get(key)
            if not item:
                return self.reply(404)
            if len(parts) == 4:
                out = dict(item)
                if q.get("includeOnDeck") == "1" and item["type"] == "show" and not OFF_DECK:
                    out["OnDeck"] = {"Metadata": [brief(ITEMS["2112"])]}
                return self.mc(Metadata=[out])
            if parts[4] == "children":
                return self.mc(Metadata=[brief(v) for v in children(key)],
                               Directory=[{"key": "/library/metadata/201/allLeaves", "title": "All episodes"}]
                               if item["type"] == "show" else [])
            if parts[4] == "allLeaves":
                eps = sorted((v for v in ITEMS.values() if v.get("grandparentRatingKey") == key),
                             key=lambda v: (v["parentIndex"], v["index"]))
                return self.mc(Metadata=[brief(v) for v in eps[:int(q.get("X-Plex-Container-Size", 99))]])
            if parts[4] == "similar":
                return self.mc(Metadata=[brief(ITEMS["102"])])
        if path == "/hubs/search":
            text = q.get("query", "").lower()
            hubs = []
            for hub_type in ("movie", "show", "episode", "artist", "album", "track"):
                found = [brief(v) for v in ITEMS.values() if v["type"] == hub_type and text in v["title"].lower()]
                hubs.append({"type": hub_type, "Metadata": found})
            return self.mc(Hub=hubs)
        if path in ("/:/scrobble", "/:/unscrobble"):
            item = ITEMS[q["key"]]
            item["viewCount"] = 1 if path == "/:/scrobble" else 0
            item["viewOffset"] = 0
            if item.get("grandparentRatingKey"):
                LAST_VIEWED[item["grandparentRatingKey"]] = max(LAST_VIEWED.values()) + 1
            self.log(f"SCROBBLE {q['key']} {item['viewCount']}")
            return self.reply(200, b"")
        if path == "/:/timeline":
            self.log(f"TIMELINE {q.get('ratingKey')} {q.get('state')} {q.get('time')} {q.get('duration')}")
            if q.get("state") == "stopped" and not (LIVELY and ITEMS[q["ratingKey"]].get("viewCount")):
                ITEMS[q["ratingKey"]]["viewOffset"] = int(q.get("time", 0))
            # Like Plex: past 90%, it's watched.
            if LIVELY and int(q.get("time", 0)) >= 0.9 * int(q.get("duration") or 1e12):
                ITEMS[q["ratingKey"]].update(viewCount=1, viewOffset=0)
            if ITEMS[q["ratingKey"]].get("grandparentRatingKey"):
                LAST_VIEWED[ITEMS[q["ratingKey"]]["grandparentRatingKey"]] = max(LAST_VIEWED.values()) + 1
            return self.reply(200, b"")
        # What a browser gets (HLS), as Plex lays it out: a first playlist that
        # names a second one in a folder of its own.
        if path == "/video/:/transcode/universal/start.m3u8" and HLS:
            self.log(f"START {q.get('path')} {q.get('offset')}")
            return self.reply(200, b"#EXTM3U\n#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=2000000,RESOLUTION=640x360\n"
                                   b"session/one/base/index.m3u8\n", "application/vnd.apple.mpegurl")
        if path.startswith("/video/:/transcode/universal/session/one/base/") and HLS:
            name = os.path.join(HLS, os.path.basename(path))
            if not os.path.exists(name):
                return self.reply(404)
            with open(name, "rb") as f:
                return self.reply(200, f.read(), "application/vnd.apple.mpegurl" if name.endswith("m3u8") else "video/mp2t")
        if path == "/video/:/transcode/universal/stop":
            self.log(f"STOPTRANSCODE {q.get('session')}")
            return self.reply(200, b"")
        return self.reply(404)

    def do_GET(self):
        self.handle_any("GET")

    def do_POST(self):
        self.handle_any("POST")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=0)
    ap.add_argument("--home", action="store_true")
    ap.add_argument("--media")
    ap.add_argument("--hls", help="a folder with index.m3u8 and its pieces, for watching in a browser")
    ap.add_argument("--off-deck", action="store_true")
    ap.add_argument("--lively-deck", action="store_true", help="On Deck changes as you watch; a second show")
    args = ap.parse_args()
    global OFF_DECK
    OFF_DECK = args.off_deck
    global MEDIA, HLS
    MEDIA = args.media
    HLS = args.hls
    Handler.home = args.home
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    Handler.port = server.server_address[1]
    print(f"PORT {Handler.port}", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        sys.exit(0)


if __name__ == "__main__":
    main()
