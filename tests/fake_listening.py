#!/usr/bin/env python3
"""Stand-in Radio Browser, Apple's podcast search and a podcast's feed for
reely's tests, all behind one address (REEL_RADIO and REEL_APPLE point here):

    /json/stations/search?...      stations, with what reely has to leave out
    /json/stations/byuuid/<uuid>   one of them
    /search?term=...               podcasts
    /lookup?id=...                 where a podcast's feed is
    /feed/<id>.xml                 the feed
    /sound/<name>.mp3              something to play: --media FILE, or a few bytes

    python3 tests/fake_listening.py [--port N] [--media FILE] [--art FILE]
"""
import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

MEDIA = sys.argv[sys.argv.index("--media") + 1] if "--media" in sys.argv else None
ART = sys.argv[sys.argv.index("--art") + 1] if "--art" in sys.argv else None
PORT = [0]


def at(path):
    return f"http://127.0.0.1:0{path}"


def station(n, name, country="Netherlands", code="NL", tags="jazz,smooth", **more):
    return {"stationuuid": f"0000000{n}-1111-4222-8333-00000000000{n}", "name": name, "url_resolved": at(f"/sound/station{n}.mp3"),
            "favicon": at(f"/art/station{n}.png"), "tags": tags, "country": country, "countrycode": code, "clickcount": 100 - n, **more}


STATIONS = [
    station(1, "Night Jazz"),
    station(2, "Night Jazz", tags="jazz"),                                   # the same name again: once
    station(3, "Radio at Home", url_resolved="http://10.0.0.20/stream"),    # at home: never
    station(4, "Classic Hour", "Belgium", "BE", "classical"),
    station(5, "News Now", "United Kingdom", "GB", "news,talk", favicon="ftp://x/logo.png"),
]

PODCASTS = [{"collectionId": 1001, "collectionName": "Slow Trains", "artistName": "Rail Notes", "artworkUrl600": at("/art/slow.jpg"),
             "feedUrl": at("/feed/1001.xml")},
            {"collectionId": 1002, "collectionName": "Nowhere", "artistName": "X", "feedUrl": "http://10.0.0.7/feed.xml"}]

FEED = """<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
<channel>
  <title>Slow Trains</title>
  <description><![CDATA[<p>Trains that take their time.<br/>Every week.</p>]]></description>
  <itunes:image href="{art}"/>
  <item><title>The night train to Vienna</title><guid>ep-3</guid><pubDate>Fri, 18 Dec 2026 06:00:00 +0000</pubDate>
    <itunes:duration>1:02:03</itunes:duration><enclosure url="{ep3}" type="audio/mpeg" length="1"/></item>
  <item><title><![CDATA[Bread & coffee on board]]></title><guid>ep-2</guid><pubDate>Fri, 11 Dec 2026 06:00:00 +0000</pubDate>
    <itunes:duration>2723</itunes:duration><itunes:image href="{art2}"/><enclosure url="{ep2}" type="audio/mpeg" length="1"/></item>
  <item><title>From home</title><guid>ep-x</guid><enclosure url="http://10.0.0.5/ep.mp3" type="audio/mpeg"/></item>
  <item><title>The first one</title><guid>ep-1</guid><pubDate>Fri, 04 Dec 2026 06:00:00 +0000</pubDate>
    <itunes:duration>40:00</itunes:duration><enclosure url="{ep1}" type="audio/mpeg" length="1"/></item>
</channel>
</rss>
"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, body, kind="application/json", code=200):
        data = body if isinstance(body, bytes) else (json.dumps(body) if not isinstance(body, str) else body).encode()
        # The lists were made before the port was known.
        data = data.replace(b"127.0.0.1:0/", f"127.0.0.1:{PORT[0]}/".encode())
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        u = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(u.query).items()}
        if u.path == "/json/stations/search":
            found = STATIONS
            if "name" in q:
                found = [s for s in STATIONS if q["name"].lower() in s["name"].lower()]
            if "tag" in q:
                found = [s for s in STATIONS if q["tag"] in s["tags"].split(",")]
            if "countrycode" in q:
                found = [s for s in STATIONS if s["countrycode"] == q["countrycode"]]
            return self.send(found[: int(q.get("limit", 100))])
        if u.path.startswith("/json/stations/byuuid/"):
            return self.send([s for s in STATIONS if s["stationuuid"] == u.path.rsplit("/", 1)[1]])
        if u.path == "/search":
            return self.send({"resultCount": 2, "results": PODCASTS if "train" in q.get("term", "").lower() or "no" in q.get("term", "") else []})
        if u.path == "/lookup":
            return self.send({"results": [p for p in PODCASTS if str(p["collectionId"]) == q.get("id")]})
        if u.path == "/feed/1001.xml":
            return self.send(FEED.format(art=at("/art/slow.jpg"), art2=at("/art/ep2.jpg"), ep1=at("/sound/ep1.mp3"), ep2=at("/sound/ep2.mp3"),
                                         ep3=at("/sound/ep3.mp3")), "application/rss+xml")
        if u.path.startswith("/sound/"):
            return self.send(open(MEDIA, "rb").read() if MEDIA else b"ID3" + bytes(1021), "audio/mpeg")
        if u.path.startswith("/art/"):
            return self.send(open(ART, "rb").read() if ART else b"\x89PNG\r\n\x1a\n" + bytes(64), "image/jpeg" if ART else "image/png")
        self.send({"error": "not here"}, code=404)


def main():
    port = int(sys.argv[sys.argv.index("--port") + 1]) if "--port" in sys.argv else 0
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    PORT[0] = server.server_address[1]
    print(f"PORT {PORT[0]}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
