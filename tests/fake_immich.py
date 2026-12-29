#!/usr/bin/env python3
"""A stand-in Immich for reely's tests and the test TV: two years of photos
and videos at home (Utrecht), a trip to Lake Garda, a day at the beach, some
near-copies, people and albums. Its pictures are drawn on the fly.

    python3 tests/fake_immich.py [--port N] [--media FILE] [--old] [--known FILE]

Sign in with test@example.org / reely, or the API key "key-for-reely".
--oauth-only answers like an Immich with password sign-in turned off. --old answers as Immich before 1.133
did: buckets need size=MONTH, and a bucket is a list of assets.
"""
import datetime
import hashlib
import io
import json
import random
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

MEDIA = sys.argv[sys.argv.index("--media") + 1] if "--media" in sys.argv else None
OLD = "--old" in sys.argv
OAUTH_ONLY = "--oauth-only" in sys.argv
SLOW = float(sys.argv[sys.argv.index("--slow") + 1]) if "--slow" in sys.argv else 0   # seconds per picture
API_KEY = "key-for-reely"
# SHA-1s (hex) of files Immich has already, one a line: for bulk-upload-check.
KNOWN = set(open(sys.argv[sys.argv.index("--known") + 1]).read().split()) if "--known" in sys.argv else set()
TOKEN = "token-for-reely"
random.seed(7)

HOME = ("Utrecht", "Netherlands", 52.09, 5.12)
PLACES = {
    "garda": ("Riva del Garda", "Italy", 45.88, 10.84),
    "malcesine": ("Malcesine", "Italy", 45.76, 10.81),
    "beach": ("Zandvoort", "Netherlands", 52.37, 4.53),
}
PEOPLE = [{"id": "aaaaaaaa-0000-4000-8000-000000000001", "name": "Emma"}, {"id": "aaaaaaaa-0000-4000-8000-000000000002", "name": "Noah"},
          {"id": "aaaaaaaa-0000-4000-8000-000000000003", "name": ""}]


def uid(n):
    return f"00000000-0000-4000-8000-{n:012d}"


ASSETS = []


def add(when, place, video=False, people=()):
    n = len(ASSETS) + 1
    city, country, lat, lon = place
    ASSETS.append({"id": uid(n), "at": when, "video": video, "city": city, "country": country, "lat": lat + random.uniform(-0.01, 0.01),
                   "lon": lon + random.uniform(-0.01, 0.01), "people": list(people), "seconds": random.randint(8, 150) if video else 0,
                   "ratio": 0.75 if n % 7 == 0 else 1.5, "hue": n * 37 % 360})


today = datetime.date.today()
garda = datetime.date(today.year - 1 if today.month < 9 else today.year, 8, 3)
beach = garda + datetime.timedelta(days=30)
# At home: a few a week, for two years, and every year around today (not on
# the beach day, which the tests count: whether one falls on it depends on
# today's date). The same number of them, so the other counts stay.
for d in range(0, 730, 3):
    day = today - datetime.timedelta(days=d + 1)
    if day == beach:
        day -= datetime.timedelta(days=1)       # the same photos, the day before
    for k in range(random.randint(1, 3)):
        add(datetime.datetime(day.year, day.month, day.day, 9 + k * 3, 15), HOME, video=k == 2, people=[PEOPLE[d % 2]["id"]])
for years in (1, 2, 3):
    day = today.replace(year=today.year - years)
    for k in range(5):
        add(datetime.datetime(day.year, day.month, day.day, 10 + k, 0), HOME, video=k == 4, people=[PEOPLE[0]["id"]])
# Lake Garda, last August: six days.
for d in range(6):
    day = garda + datetime.timedelta(days=d)
    for k in range(6):
        add(datetime.datetime(day.year, day.month, day.day, 9 + k * 2, 30), PLACES["malcesine" if d == 1 else "garda"], video=k == 5,
            people=[PEOPLE[0]["id"], PEOPLE[1]["id"]])
# A day at the beach.
for k in range(14):
    add(datetime.datetime(beach.year, beach.month, beach.day, 11, k * 3), PLACES["beach"])
# Near-copies: three of the beach photos are one.
DUPLICATES = [[a["id"] for a in ASSETS[-14:-11]]]
ASSETS.sort(key=lambda a: a["at"], reverse=True)
BY_ID = {a["id"]: a for a in ASSETS}
ALBUMS = [{"id": "bbbbbbbb-0000-4000-8000-000000000001", "albumName": "Lake Garda", "ids": [a["id"] for a in ASSETS if a["country"] == "Italy"]}]


def utc(a):
    return (a["at"] - datetime.timedelta(hours=2 if a["country"] == "Italy" else 1)).isoformat()


def picture(hue, w, h, words="", kind="JPEG"):
    from PIL import Image, ImageDraw
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    import colorsys
    for y in range(h):
        r, g, b = colorsys.hsv_to_rgb(((hue + y * 40 / h) % 360) / 360, 0.45, 0.95 - 0.4 * y / h)
        d.line([(0, y), (w, y)], fill=(int(r * 255), int(g * 255), int(b * 255)))
    d.ellipse([w * 0.66, h * 0.16, w * 0.8, h * 0.16 + w * 0.14], fill=(255, 236, 190))
    d.polygon([(0, h), (w * 0.35, h * 0.55), (w * 0.7, h)], fill=(30, 36, 50))
    d.polygon([(w * 0.45, h), (w * 0.75, h * 0.62), (w, h * 0.85), (w, h)], fill=(44, 52, 70))
    if words:
        d.text((w * 0.05, h * 0.06), words, fill=(255, 255, 255))
    out = io.BytesIO()
    im.save(out, kind, quality=80)
    return out.getvalue()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, body, kind="application/json", code=200):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return json.loads(self.rfile.read(n) or b"{}")

    def signed_in(self):
        if self.headers.get("Authorization") != "Bearer " + TOKEN and self.headers.get("x-api-key") != API_KEY:
            self.send({"message": "Authentication required"}, code=401)
            return False
        return True

    def do_POST(self):
        u = urlparse(self.path)
        if u.path == "/api/auth/login":
            b = self.body()
            if OAUTH_ONLY:
                return self.send({"message": "Password login has been disabled", "error": "Unauthorized", "statusCode": 401}, code=401)
            if b.get("email") == "test@example.org" and b.get("password") == "reely":
                return self.send({"accessToken": TOKEN, "userId": "u1", "userEmail": b["email"], "name": "Sam"}, code=201)
            return self.send({"message": "Incorrect email or password"}, code=401)
        if not self.signed_in():
            return
        if u.path == "/api/assets/bulk-upload-check":
            return self.send({"results": [{"id": a["id"], "action": "reject", "reason": "duplicate", "assetId": uid(1)} if a["checksum"] in KNOWN
                                          else {"id": a["id"], "action": "accept"} for a in self.body().get("assets", [])]})
        if u.path == "/api/search/metadata":
            b = self.body()
            person = (b.get("personIds") or [""])[0]
            items = [{"id": a["id"]} for a in ASSETS if person in a["people"]]
            # Like Immich: a page at a time, nextPage as a string or null.
            # Small pages here, so the paging is tested.
            size = min(int(b.get("size", 250)), 100)
            page = int(b.get("page", 1))
            these = items[(page - 1) * size:page * size]
            more = page * size < len(items)
            return self.send({"assets": {"items": these, "total": len(these), "count": len(these), "nextPage": str(page + 1) if more else None}})
        self.send({"message": "not here"}, code=404)

    def do_GET(self):
        u = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(u.query).items()}
        if not self.signed_in():
            return
        if u.path == "/api/users/me":
            return self.send({"id": "u1", "email": "test@example.org", "name": "Sam"})
        if u.path == "/api/timeline/buckets":
            if OLD and q.get("size") != "MONTH":
                return self.send({"message": ["size must be one of DAY, MONTH"]}, code=400)
            if not OLD and "size" in q:
                return self.send({"message": ["property size should not exist"]}, code=400)
            months = {}
            for a in ASSETS:
                key = a["at"].strftime("%Y-%m-01")
                months[key] = months.get(key, 0) + 1
            return self.send([{"timeBucket": k + ("T00:00:00.000Z" if OLD else ""), "count": n} for k, n in sorted(months.items(), reverse=True)])
        if u.path == "/api/timeline/bucket":
            month = q["timeBucket"][:7]
            these = [a for a in ASSETS if a["at"].strftime("%Y-%m") == month]
            if OLD:
                return self.send([{"id": a["id"], "type": "VIDEO" if a["video"] else "IMAGE", "fileCreatedAt": utc(a) + ".000Z",
                                   "localDateTime": a["at"].isoformat() + ".000Z", "duration": f"0:00:{a['seconds']:02d}.000" if a["video"] else "0:00:00.00000",
                                   "isArchived": False, "isTrashed": False,
                                   "exifInfo": {"city": a["city"], "country": a["country"], "latitude": a["lat"], "longitude": a["lon"],
                                                "exifImageWidth": 1500 if a["ratio"] > 1 else 750, "exifImageHeight": 1000}} for a in these])
            off = [2.0 if a["country"] == "Italy" else 1.0 for a in these]
            return self.send({"id": [a["id"] for a in these], "isImage": [not a["video"] for a in these], "fileCreatedAt": [utc(a) for a in these],
                              "localOffsetHours": off, "duration": [f"00:{a['seconds'] // 60:02d}:{a['seconds'] % 60:02d}.000" if a["video"] else None for a in these],
                              "city": [a["city"] for a in these], "country": [a["country"] for a in these], "latitude": [a["lat"] for a in these],
                              "longitude": [a["lon"] for a in these], "ratio": [a["ratio"] for a in these], "visibility": ["timeline"] * len(these),
                              "isTrashed": [False] * len(these), "isFavorite": [False] * len(these), "ownerId": ["u1"] * len(these),
                              "thumbhash": [""] * len(these), "livePhotoVideoId": [None] * len(these), "projectionType": [None] * len(these)})
        if u.path == "/api/people":
            return self.send({"total": 3, "hidden": 0, "people": [{"id": p["id"], "name": p["name"], "isHidden": False} for p in PEOPLE]})
        if u.path.startswith("/api/people/") and u.path.endswith("/thumbnail"):
            return self.send(picture(200 + len(u.path) * 13, 300, 300, "face"), "image/jpeg")
        if u.path == "/api/albums":
            return self.send([{"id": a["id"], "albumName": a["albumName"], "assetCount": len(a["ids"]), "albumThumbnailAssetId": a["ids"][0],
                               "endDate": "2026-08-08T00:00:00.000Z"} for a in ALBUMS])
        if u.path.startswith("/api/albums/"):
            a = next((x for x in ALBUMS if x["id"] == u.path.rsplit("/", 1)[1]), None)
            return self.send({"id": a["id"], "albumName": a["albumName"], "assets": [{"id": i} for i in a["ids"]]}) if a else self.send({}, code=404)
        if u.path == "/api/duplicates":
            return self.send([{"duplicateId": f"d{i}", "assets": [{"id": x} for x in g]} for i, g in enumerate(DUPLICATES)])
        if u.path.startswith("/api/assets/"):
            parts = u.path.split("/")
            a = BY_ID.get(parts[3])
            if not a:
                return self.send({"message": "Not found"}, code=404)
            if len(parts) == 5 and parts[4] == "thumbnail":
                big = q.get("size") == "preview"
                if SLOW:
                    import time
                    time.sleep(SLOW)
                w, h = (1440, 960) if big else (360, 240)
                if a["ratio"] < 1:
                    w, h = h, w
                # Like Immich: small thumbnails are WebP, previews JPEG.
                kind = "JPEG" if big else "WEBP"
                return self.send(picture(a["hue"], w, h, a["at"].strftime("%d %b %Y %H:%M") + "  " + a["city"], kind), "image/" + kind.lower())
            if len(parts) == 6 and parts[4] == "video":
                return self.send(open(MEDIA, "rb").read() if MEDIA else b"", "video/mp4")
            return self.send({"id": a["id"], "originalFileName": f"IMG_{int(hashlib.md5(a['id'].encode()).hexdigest()[:4], 16)}.jpg",
                              "exifInfo": {"make": "Google", "model": "Pixel 8", "city": a["city"], "state": "", "country": a["country"]},
                              "people": [{"name": p["name"]} for p in PEOPLE if p["id"] in a["people"] and p["name"]]})
        self.send({"message": "not here"}, code=404)


def main():
    port = int(sys.argv[sys.argv.index("--port") + 1]) if "--port" in sys.argv else 0
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    print(f"PORT {server.server_address[1]}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
