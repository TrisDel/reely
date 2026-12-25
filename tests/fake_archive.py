#!/usr/bin/env python3
"""A tiny Internet Archive: its search, a film's files, pictures and the film.

    fake_archive.py [--port 18095] [--media FILE.mp4]
"""
import argparse
import json
import re
import struct
import time
import urllib.parse
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

FILMS = [("Nosferatu", 1922, "horror"), ("The General", 1926, "comedy"), ("Metropolis", 1927, "science fiction"),
         ("Safety Last!", 1923, "comedy"), ("The Kid", 1921, "comedy"), ("Sherlock Jr.", 1924, "comedy"),
         ("The Gold Rush", 1925, "adventure"), ("The Lost World", 1925, "adventure"), ("Häxan", 1922, "horror"),
         ("The Phantom of the Opera", 1925, "horror"), ("Sunrise", 1927, "drama"), ("Broken Blossoms", 1919, "drama")]
ARGS = None


def ident(title):
    return re.sub(r"[^A-Za-z]", "", title)


def picture(title):
    c = zlib.crc32(title.encode())
    rgb = bytes((40 + (c >> s) % 90) for s in (0, 8, 16))
    raw = b"".join(b"\0" + bytes(int(v * (1.4 - y / 270)) for v in rgb) * 180 for y in range(270))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 180, 270, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def reply(self, body, code=200, kind="application/json", more=()):
        body = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        for k, v in (("Content-Type", kind), ("Content-Length", str(len(body))), *more):
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        url = urllib.parse.urlsplit(self.path)
        q = urllib.parse.parse_qs(url.query)
        path = urllib.parse.unquote(url.path)
        print("GET", path, q.get("q", [""])[0], self.headers.get("Range", ""), flush=True)
        if path == "/advancedsearch.php":
            text = q["q"][0]
            if "title:slow" in text:
                time.sleep(60)
            subject = re.search(r"AND subject:(\(.*?\)|\".*?\")", text)
            words = re.findall(r"title:(\w+)\*", text)
            docs = [{"identifier": ident(t), "title": f"{t} ({y}) [HD]", "year": str(y)} for t, y, s in FILMS
                    if (not subject or s in subject[1]) and all(w in t.lower() for w in words)]
            return self.reply({"response": {"numFound": len(docs), "docs": docs}})
        m = re.fullmatch(r"/metadata/(\w+)", path)
        if m:
            for t, y, s in FILMS:
                if ident(t) == m[1]:
                    return self.reply({"metadata": {"title": f"{t} ({y})", "date": f"{y}-03-01", "creator": ["Studio"], "subject": ["film", s],
                                                    "description": f"<p>What happens in {t} &amp; after.</p><p>A second line.</p>"},
                                       "files": [{"name": "small.ogv", "length": "4680", "height": "240"},
                                                 {"name": "part 1/film #1.mp4", "length": "1:18:00", "height": "720"},
                                                 {"name": "trailer.mp4", "length": "90", "height": "1080"}]})
            return self.reply({})
        if path.startswith("/services/img/"):
            return self.reply(picture(path), kind="image/png")
        if path.endswith("/part 1/film #1.mp4") and ARGS.media:
            with open(ARGS.media, "rb") as f:
                data = f.read()
            part = re.match(r"bytes=(\d+)-(\d*)", self.headers.get("Range", ""))
            if not part:
                return self.reply(data, 200, "video/mp4", [("Accept-Ranges", "bytes")])
            a, b = int(part[1]), min(int(part[2] or len(data) - 1), len(data) - 1)
            return self.reply(data[a:b + 1], 206, "video/mp4", [("Content-Range", f"bytes {a}-{b}/{len(data)}")])
        self.reply({}, 404)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--port", type=int, default=0)
    p.add_argument("--media")
    ARGS = p.parse_args()
    server = ThreadingHTTPServer(("127.0.0.1", ARGS.port), Handler)
    print("PORT", server.server_address[1], flush=True)
    server.serve_forever()
