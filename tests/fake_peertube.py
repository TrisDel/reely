#!/usr/bin/env python3
"""Stand-in PeerTube sites and Sepia Search for reely's tests, all behind one
address: http://127.0.0.1:N/<site>/api/v1/...  (REEL_PEERTUBE points here)

    python3 tests/fake_peertube.py [--port N] [--media FILE] [--hls ADDRESS]
"""
import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

MEDIA = sys.argv[sys.argv.index("--media") + 1] if "--media" in sys.argv else None
HLS = sys.argv[sys.argv.index("--hls") + 1] if "--hls" in sys.argv else None    # an address with master.m3u8
PORT = [0]


def uuid(n):
    return f"0000000{n}-aaaa-4bbb-8ccc-00000000000{n}"


def video(n, name, site="tube.example.org", channel="slow_rails", shown="Slow Rails", where="", **more):
    """where: the site that lists it ('' = the search, with whole addresses)."""
    pictures = {"previewPath": f"/lazy-static/{n}.jpg"} if where else {"previewUrl": f"https://{site}/lazy-static/{n}.jpg"}
    return {"uuid": uuid(n), "name": name, "url": f"https://{site}/videos/watch/{uuid(n)}", "duration": 600 + n, "isLive": False,
            "nsfw": False, "publishedAt": f"2026-12-{10 + n}T10:00:00.000Z", "state": {"id": 1, "label": "Published"},
            "channel": {"name": channel, "host": site, "displayName": shown}, **pictures, **more}


SEARCH = [video(1, "Night train"), video(2, "Bread in one bowl", "video.other.net", "bench", "Bench Notes"),
          video(3, "Not for everyone", nsfw=True), video(4, "Live from the yard", isLive=True, duration=0),
          video(5, "At home", "box.local"), video(6, "")]


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, body, code=200, ctype="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        site, _, path = url.path.lstrip("/").partition("/")
        print(f"REQ {site} /{path} {json.dumps(q, sort_keys=True, ensure_ascii=False)}", flush=True)
        if path == "media.mp4" and MEDIA:
            with open(MEDIA, "rb") as f:
                return self.reply(f.read(), 200, "video/mp4")
        if site == "sepiasearch.org" and path == "api/v1/search/videos":
            if q["search"] == "nothere":
                return self.reply({"total": 0, "data": []})
            if q["search"] == "broken":
                return self.reply(b"<html>busy</html>", 502, "text/html")
            return self.reply({"total": 6, "data": SEARCH})
        if site == "framatube.org" and path == "api/v1/videos":
            return self.reply({"total": 1, "data": [video(7, "What is PeerTube?", site, "joinpeertube", "JoinPeerTube", where=site)]})
        if path == "api/v1/video-channels/slow_rails/videos":
            return self.reply({"total": 2, "data": [video(1, "Night train", site, where=site), video(8, "Day train", site, where=site)]})
        if path == f"api/v1/videos/{uuid(1)}":
            here = f"http://127.0.0.1:{PORT[0]}/{site}/media.mp4"
            return self.reply({**video(1, "Night train", site, where=site), "files": [
                {"resolution": {"id": 2160}, "fileUrl": here + "?h=2160"}, {"resolution": {"id": 720}, "fileUrl": here + "?h=720"},
                {"resolution": {"id": 1080}, "fileUrl": here + "?h=1080"}], "streamingPlaylists": []})
        # As most sites have them now: only a playlist, its files in pieces, the sound apart.
        if path == f"api/v1/videos/{uuid(8)}" and HLS:
            piece = lambda h, size, **more: {"resolution": {"id": h}, "size": size, "fileUrl": f"{HLS}/x-{h}-fragmented.mp4", **more}
            return self.reply({**video(8, "Day train", site, where=site), "duration": 1200, "files": [], "streamingPlaylists": [
                {"playlistUrl": HLS + "/master.m3u8", "files": [piece(2160, 1200000000, hasAudio=False, hasVideo=True),
                 piece(1080, 75000000, hasAudio=False, hasVideo=True), piece(0, 9000000, hasAudio=True, hasVideo=False)]}]})
        if path == f"api/v1/videos/{uuid(2)}":
            return self.reply({"files": [], "streamingPlaylists": [{"playlistUrl": "file:///etc/passwd", "files": []}]})
        return self.reply({"title": "Not Found", "status": 404}, 404)


server = ThreadingHTTPServer(("127.0.0.1", int(sys.argv[sys.argv.index("--port") + 1]) if "--port" in sys.argv else 0), Handler)
PORT[0] = server.server_address[1]
print(f"PORT {PORT[0]}", flush=True)
server.serve_forever()
