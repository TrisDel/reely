#!/usr/bin/env python3
"""A tiny fake Jellyfin server for reely's tests.

Serves the endpoints reely uses with a small, stateful library: one movie
library, one TV library with a 2-season series, watched/favorite state that
POST/DELETE actually change, and playback reports. Prints the port it
listens on as the first line of stdout ("PORT 12345").

    python3 tests/fake_jellyfin.py [--port N] [--media DIR]

With --media, video streams are served from DIR for running the real app
against it: /Videos/ID/stream is DIR/ID.mkv (with Range requests), and a
transcode (/videos/ID/master.m3u8 and its segments) comes from DIR/ID/.
"""
import json
import os
import re
import struct
import sys
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

USER = {"Id": "u1", "Name": "tester", "Configuration": {
    "AudioLanguagePreference": "eng", "SubtitleLanguagePreference": "nld",
    "SubtitleMode": "Smart", "PlayDefaultAudioTrack": False}}
TOKEN = "tok123"
TICKS = 10_000_000


def picture(size=64):
    """A plain orange PNG, made here (no files)."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    row = b"\x00" + bytes([232, 163, 61]) * size
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(row * size)) + chunk(b"IEND", b""))


def ud(item_id):
    """The live, mutable user data for an item."""
    return STATE.setdefault(item_id, {"Played": False, "IsFavorite": False, "PlaybackPositionTicks": 0})


def ud_dto(item_id):
    s = ud(item_id)
    runtime = ITEMS.get(item_id, {}).get("RunTimeTicks", 0)
    pct = 100.0 * s["PlaybackPositionTicks"] / runtime if runtime else 0
    return {**s, "PlayedPercentage": pct}


ITEMS = {}
STATE = {}


def add(item):
    ITEMS[item["Id"]] = item
    return item


add({"Id": "lib-movies", "Name": "Movies", "Type": "CollectionFolder", "CollectionType": "movies",
     "ImageTags": {"Primary": "t"}})
add({"Id": "lib-shows", "Name": "Shows", "Type": "CollectionFolder", "CollectionType": "tvshows",
     "ImageTags": {"Primary": "t"}})
add({"Id": "lib-music", "Name": "Music", "Type": "CollectionFolder", "CollectionType": "music"})
add({"Id": "ar1", "Name": "Mira Vale", "Type": "MusicArtist", "ImageTags": {"Primary": "t"}})
for _al, _name, _year, _songs in (("al1", "Harbour Lights", 2019, ("First Ferry", "Salt & Glass")), ("al2", "Winter Rooms", 2023, ("Frost",))):
    add({"Id": _al, "Name": _name, "Type": "MusicAlbum", "ParentId": "lib-music", "AlbumArtist": "Mira Vale",
         "AlbumArtists": [{"Id": "ar1", "Name": "Mira Vale"}], "ProductionYear": _year, "ChildCount": len(_songs),
         "ImageTags": {"Primary": "t"} if _al == "al1" else {}})
    for _i, _song in enumerate(_songs, 1):
        add({"Id": f"{_al}-{_i}", "Name": _song, "Type": "Audio", "ParentId": _al, "Album": _name, "AlbumId": _al,
             "AlbumArtist": "Mira Vale", "AlbumArtists": [{"Id": "ar1", "Name": "Mira Vale"}], "Artists": ["Mira Vale"],
             "IndexNumber": _i, "ParentIndexNumber": 1, "RunTimeTicks": 6 * TICKS,
             **({"AlbumPrimaryImageTag": "t"} if _al == "al1" else {})})
add({"Id": "lib-saver", "Name": "Screensaver", "Type": "CollectionFolder", "CollectionType": "homevideos"})
# Screensaver clips: an hour-long compilation with a chapter per scene (AV1,
# so the server converts it unless the GPU decodes AV1) and a short clip.
add({"Id": "v1", "Name": "Aerials", "Type": "Video", "ParentId": "lib-saver", "RunTimeTicks": 3600 * 10_000_000,
     "Chapters": [{"StartPositionTicks": t * 10_000_000, "Name": f"Scene {t // 120 + 1}"} for t in range(0, 3600, 120)],
     "MediaStreams": [{"Type": "Video", "Codec": "av1", "BitDepth": 10, "Width": 3840, "Height": 2160}]})
add({"Id": "v2", "Name": "Waves", "Type": "Video", "ParentId": "lib-saver", "RunTimeTicks": 95 * 10_000_000,
     "MediaStreams": [{"Type": "Video", "Codec": "h264", "Width": 1920, "Height": 1080}]})

add({"Id": "m1", "Name": "Arrival", "Type": "Movie", "ParentId": "lib-movies", "ProductionYear": 2016,
     "OfficialRating": "PG-13", "CommunityRating": 7.9, "Genres": ["Drama", "Sci-Fi", "Mystery", "Extra"],
     "RunTimeTicks": 116 * 60 * TICKS, "Overview": "A linguist works with the military.",
     "ImageTags": {"Primary": "p", "Logo": "l"}, "BackdropImageTags": ["b"],
     "MediaStreams": [
         {"Type": "Video", "Codec": "hevc", "BitDepth": 10, "Width": 3840, "Height": 1608, "VideoRange": "HDR", "VideoRangeType": "DOVIWithHDR10"},
         {"Type": "Audio", "Channels": 8, "Profile": "Dolby TrueHD + Dolby Atmos", "IsDefault": True},
     ],
     "MediaSources": [{"Id": "src-m1", "MediaStreams": [
         {"Type": "Video", "Index": 0},
         {"Type": "Subtitle", "Index": 2, "Codec": "subrip", "Language": "eng", "IsExternal": False},
         {"Type": "Subtitle", "Index": 3, "Codec": "subrip", "Language": "nld", "IsExternal": True, "Title": "Netflix"},
         {"Type": "Subtitle", "Index": 4, "Codec": "ass", "Language": "eng", "IsExternal": True, "IsForced": True},
     ]}]})
add({"Id": "m2", "Name": "Heat", "Type": "Movie", "ParentId": "lib-movies", "ProductionYear": 1995,
     "RunTimeTicks": 170 * 60 * TICKS, "ImageTags": {"Primary": "p"},
     "MediaStreams": [{"Type": "Video", "Codec": "h264", "BitDepth": 8, "Width": 1920, "Height": 1080},
                      {"Type": "Audio", "Channels": 6, "IsDefault": True}]})

# A codec no client plays directly: always transcoded.
add({"Id": "m3", "Name": "Studio Master", "Type": "Movie", "ParentId": "lib-movies", "ProductionYear": 2020,
     "RunTimeTicks": 90 * 60 * TICKS, "ImageTags": {"Primary": "p"},
     "MediaStreams": [{"Type": "Video", "Codec": "prores", "BitDepth": 10, "Width": 3840, "Height": 2160},
                      {"Type": "Audio", "Codec": "pcm_s24le", "Channels": 2, "IsDefault": True},
                      {"Type": "Subtitle", "Index": 2, "Codec": "subrip", "Language": "eng", "IsExternal": False}]})
# People and similar titles.
ITEMS["m1"]["People"] = [
    {"Id": "p1", "Name": "Amy Adams", "Role": "Louise Banks", "Type": "Actor", "PrimaryImageTag": "pa"},
    {"Id": "p2", "Name": "Jeremy Renner", "Role": "Ian Donnelly", "Type": "Actor"},
    {"Id": "p3", "Name": "Denis Villeneuve", "Type": "Director", "PrimaryImageTag": "pd"},
    {"Id": "p4", "Name": "Some Producer", "Type": "Producer"},
]
ENCODINGS_STOPPED = []

add({"Id": "s1", "Name": "Severance", "Type": "Series", "ParentId": "lib-shows", "ProductionYear": 2022,
     "OfficialRating": "TV-MA", "CommunityRating": 8.7, "Genres": ["Drama", "Thriller"],
     "Overview": "Office workers have their memories surgically divided.",
     "ImageTags": {"Primary": "p", "Logo": "l"}, "BackdropImageTags": ["b"]})
for sn in (1, 2):
    add({"Id": f"s1-season{sn}", "Name": f"Season {sn}", "Type": "Season", "SeriesId": "s1",
         "IndexNumber": sn, "ImageTags": {"Primary": "p"}})
    for en in range(1, 4):
        add({"Id": f"s1-e{sn}{en}", "Name": f"Episode {sn}.{en}", "Type": "Episode",
             "SeriesId": "s1", "SeriesName": "Severance", "SeasonId": f"s1-season{sn}",
             "ParentIndexNumber": sn, "IndexNumber": en, "RunTimeTicks": 50 * 60 * TICKS,
             "Overview": f"Episode {en} of season {sn}.", "ImageTags": {"Primary": "p"},
             "SeriesPrimaryImageTag": "sp", "ParentLogoItemId": "s1", "ParentLogoImageTag": "l",
             "ParentBackdropItemId": "s1", "ParentBackdropImageTags": ["b"]})

# Specials (season 0) for s1: unwatched extras.
add({"Id": "s1-season0", "Name": "Specials", "Type": "Season", "SeriesId": "s1", "IndexNumber": 0,
     "ImageTags": {"Primary": "p"}})
add({"Id": "s1-e01", "Name": "Behind the Scenes", "Type": "Episode", "SeriesId": "s1", "SeriesName": "Severance",
     "SeasonId": "s1-season0", "ParentIndexNumber": 0, "IndexNumber": 1, "RunTimeTicks": 20 * 60 * TICKS,
     "ImageTags": {"Primary": "p"}})

# A series nobody started, with specials too.
add({"Id": "s2", "Name": "Andor", "Type": "Series", "ParentId": "lib-shows", "ImageTags": {"Primary": "p"},
     "BackdropImageTags": ["b"]})
add({"Id": "s2-season0", "Name": "Specials", "Type": "Season", "SeriesId": "s2", "IndexNumber": 0})
add({"Id": "s2-season1", "Name": "Season 1", "Type": "Season", "SeriesId": "s2", "IndexNumber": 1})
add({"Id": "s2-e01", "Name": "Trailer", "Type": "Episode", "SeriesId": "s2", "SeriesName": "Andor",
     "SeasonId": "s2-season0", "ParentIndexNumber": 0, "IndexNumber": 1, "RunTimeTicks": 3 * 60 * TICKS})
for en in range(1, 3):
    add({"Id": f"s2-e1{en}", "Name": f"Andor {en}", "Type": "Episode", "SeriesId": "s2", "SeriesName": "Andor",
         "SeasonId": "s2-season1", "ParentIndexNumber": 1, "IndexNumber": en, "RunTimeTicks": 40 * 60 * TICKS})

# Season 1 watched, S2:E1 half way: next up is S2:E1.
for en in range(1, 4):
    ud(f"s1-e1{en}")["Played"] = True
ud("s1-e21")["PlaybackPositionTicks"] = 25 * 60 * TICKS
ud("m2")["PlaybackPositionTicks"] = 60 * 60 * TICKS

LOG = []
MEDIA = [None]  # --media DIR
NAME = ["Fake Jellyfin"]  # --name NAME


def dto(item_id):
    item = dict(ITEMS[item_id])
    item["UserData"] = ud_dto(item_id)
    if item["Type"] in ("Series", "Season"):
        eps = [i for i in ITEMS.values() if i["Type"] == "Episode"
               and (i["SeriesId"] == item_id or i.get("SeasonId") == item_id)]
        unplayed = sum(1 for e in eps if not ud(e["Id"])["Played"])
        item["UserData"] = {**ud_dto(item_id), "UnplayedItemCount": unplayed, "Played": unplayed == 0}
    return item


def episodes(series_id, season_id=None):
    eps = [i for i in ITEMS.values() if i["Type"] == "Episode" and i["SeriesId"] == series_id
           and (season_id is None or i["SeasonId"] == season_id)]
    return sorted(eps, key=lambda e: (e["ParentIndexNumber"], e["IndexNumber"]))


def next_up(series_id=None):
    out = []
    for s in [i for i in ITEMS.values() if i["Type"] == "Series"]:
        if series_id and s["Id"] != series_id:
            continue
        eps = [e for e in episodes(s["Id"]) if e["ParentIndexNumber"] != 0]
        nxt = next((e for e in eps if not ud(e["Id"])["Played"]), None)
        if nxt:
            out.append(dto(nxt["Id"]))
    return out


SESSION_COUNTER = [0]


def playback_info(item_id, req):
    """Roughly what Jellyfin does: direct play if the DeviceProfile allows the
    video codec (and bit depth), else a transcode URL."""
    item = ITEMS[item_id]
    SESSION_COUNTER[0] += 1
    session = f"ps{SESSION_COUNTER[0]}"
    profile = req.get("DeviceProfile", {})
    video = next((s for s in item.get("MediaStreams", []) if s["Type"] == "Video"), {})
    codecs = []
    for p in profile.get("DirectPlayProfiles", []):
        codecs += [c for c in p.get("VideoCodec", "").split(",") if c]
    ok = video.get("Codec") in codecs
    for cp in profile.get("CodecProfiles", []):
        if cp.get("Codec") == video.get("Codec"):
            for c in cp.get("Conditions", []):
                if c["Property"] == "VideoBitDepth" and c["Condition"] == "LessThanEqual" \
                        and video.get("BitDepth", 8) > int(c["Value"]):
                    ok = False
    direct = ok and req.get("EnableDirectPlay", True)
    src = {"Id": f"src-{item_id}", "SupportsDirectPlay": direct, "SupportsDirectStream": direct,
           "MediaStreams": []}
    streams = item.get("MediaSources", [{}])[0].get("MediaStreams") or item.get("MediaStreams", [])
    for s in streams:
        s = dict(s)
        if s["Type"] == "Subtitle":
            if s.get("IsExternal") or not direct:  # transcode: text subs extracted
                s["DeliveryMethod"] = "External"
                s["DeliveryUrl"] = f"/Videos/{item_id}/src-{item_id}/Subtitles/{s['Index']}/0/Stream.srt?ApiKey=x"
            else:
                s["DeliveryMethod"] = "Embed"
        src["MediaStreams"].append(s)
    if not direct:
        src["TranscodingUrl"] = f"/videos/{item_id}/master.m3u8?MediaSourceId=src-{item_id}&PlaySessionId={session}"
        src["TranscodeReasons"] = ["VideoCodecNotSupported"] if not ok else ["DirectPlayError"]
    return {"MediaSources": [src], "PlaySessionId": session}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def reply(self, obj, code=200):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def serve_media(self, path):
        m = re.fullmatch(r"/Videos/([\w-]+)/stream", path)
        h = re.fullmatch(r"/videos/([\w-]+)/([\w.-]+)", path)
        if m:
            file = os.path.join(MEDIA[0], m.group(1) + ".mkv")
        elif h:
            file = os.path.join(MEDIA[0], h.group(1), h.group(2))
        else:
            return False
        if not os.path.isfile(file):
            return False
        size = os.path.getsize(file)
        start, end = 0, size - 1
        rng = re.fullmatch(r"bytes=(\d*)-(\d*)", self.headers.get("Range", ""))
        if rng and rng.group(1):
            start = int(rng.group(1))
            end = int(rng.group(2)) if rng.group(2) else end
        self.send_response(206 if rng else 200)
        ctype = "application/vnd.apple.mpegurl" if file.endswith(".m3u8") else "video/mp2t" if file.endswith(".ts") else "video/x-matroska"
        self.send_header("Content-Type", ctype)
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(end - start + 1))
        if rng:
            self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        self.end_headers()
        with open(file, "rb") as f:
            f.seek(start)
            left = end - start + 1
            try:
                while left > 0:
                    chunk = f.read(min(left, 1 << 16))
                    if not chunk:
                        break
                    self.wfile.write(chunk)
                    left -= len(chunk)
            except (BrokenPipeError, ConnectionResetError):
                pass
        return True

    def authed(self):
        return f'Token="{TOKEN}"' in self.headers.get("Authorization", "")

    def sent_token(self):
        m = re.search(r'Token="([^"]*)"', self.headers.get("Authorization", ""))
        return m.group(1) if m else "-"

    def route(self, method):
        url = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        path = url.path
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if length else b""
        LOG.append((method, path, q))
        print(f"REQ {method} {path} {json.dumps(q, sort_keys=True)} TOKEN {self.sent_token()}", flush=True)

        if MEDIA[0] and method == "GET" and self.serve_media(path):
            return
        # Pictures (no sign-in, like Jellyfin): a small orange square.
        if method == "GET" and re.fullmatch(r"/Items/[^/]+/Images/\w+", path):
            body = picture()
            self.send_response(200)
            self.send_header("Content-Type", "image/png")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if method == "GET" and path == "/System/Info/Public":
            return self.reply({"ServerName": NAME[0], "Id": "srv-" + TOKEN, "Version": "10.10.7"})
        if method == "POST" and path == "/Users/AuthenticateByName":
            creds = json.loads(body or b"{}")
            if creds.get("Username") == "tester" and creds.get("Pw") == "secret":
                return self.reply({"AccessToken": TOKEN, "User": USER})
            return self.reply({}, 401)
        if not self.authed():
            return self.reply({}, 401)
        m = re.fullmatch(r"/Audio/([^/]+)/stream", path)
        if m and m.group(1) in ITEMS:   # six quiet seconds
            pcm = b"".join(struct.pack("<h", (i * 440 // 16) % 6000 - 3000) for i in range(16000 * 6))
            wav = (b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 16000, 32000, 2, 16)
                   + b"data" + struct.pack("<I", len(pcm)) + pcm)
            self.send_response(200)
            self.send_header("Content-Type", "audio/wav")
            self.send_header("Content-Length", str(len(wav)))
            self.end_headers()
            self.wfile.write(wav)
            return

        m = re.fullmatch(r"/Items/([^/]+)/PlaybackInfo", path)
        if m and method == "POST" and m.group(1) in ITEMS:
            return self.reply(playback_info(m.group(1), json.loads(body or b"{}")))
        m = re.fullmatch(r"/Items/([^/]+)/Similar", path)
        if m:
            return self.reply({"Items": [dto(i) for i in ("m2", "m3") if i != m.group(1)]})
        if path == "/Videos/ActiveEncodings" and method == "DELETE":
            ENCODINGS_STOPPED.append(q.get("playSessionId"))
            print(f"ENCODING STOPPED {q.get('playSessionId')}", flush=True)
            self.send_response(204)
            self.end_headers()
            return
        if path == "/Users/Me":
            return self.reply(USER)
        m = re.fullmatch(r"/Videos/([^/]+)/([^/]+)/Subtitles/(\d+)/Stream\.(\w+)", path)
        if m:
            body = b"1\n00:00:00,500 --> 00:00:03,000\nHallo vanaf de server\n"
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if path == "/UserViews":
            return self.reply({"Items": [dto(i) for i in ("lib-movies", "lib-shows", "lib-music", "lib-saver")]})
        if path == "/UserItems/Resume":
            types = q.get("includeItemTypes")
            items = [dto(i) for i, s in STATE.items() if s["PlaybackPositionTicks"] > 0 and not s["Played"]
                     and (not types or ITEMS[i]["Type"] in types.split(","))]
            return self.reply({"Items": items})
        if path == "/Shows/NextUp":
            return self.reply({"Items": next_up(q.get("seriesId"))[: int(q.get("limit", 50))]})
        if path == "/Items/Latest":
            parent = q.get("parentId")
            items = [dto(i["Id"]) for i in ITEMS.values()
                     if i.get("ParentId") == parent and i["Type"] in ("Movie", "Series")]
            return self.reply(items)  # bare array, like the real server
        if path == "/Artists/AlbumArtists":
            return self.reply({"Items": [dto("ar1")]})
        if path == "/Items" and "albumArtistIds" in q:
            return self.reply({"Items": [dto(i["Id"]) for i in ITEMS.values() if i["Type"] == q.get("includeItemTypes")
                                         and i.get("AlbumArtist") == "Mira Vale" and q["albumArtistIds"] == "ar1"]})
        if path == "/Items":
            parent = q.get("parentId")
            types = (q.get("includeItemTypes") or "Movie,Series").split(",")
            items = [i for i in ITEMS.values() if i["Type"] in types
                     and (parent is None or i.get("ParentId") == parent)]
            if q.get("imageTypes") == "Backdrop":
                items = [i for i in items if i.get("BackdropImageTags")]
            if q.get("searchTerm"):   # like the server: in the name, any case
                items = [i for i in items if q["searchTerm"].lower() in i["Name"].lower()]
                if q.get("recursive") != "true":
                    items = []
            return self.reply({"Items": [dto(i["Id"]) for i in items]})
        m = re.fullmatch(r"/Items/([^/]+)", path)
        if m and m.group(1) in ITEMS:
            return self.reply(dto(m.group(1)))
        m = re.fullmatch(r"/Shows/([^/]+)/Seasons", path)
        if m:
            seasons = sorted((i for i in ITEMS.values() if i["Type"] == "Season" and i["SeriesId"] == m.group(1)),
                             key=lambda s: s["IndexNumber"])
            return self.reply({"Items": [dto(s["Id"]) for s in seasons]})
        m = re.fullmatch(r"/Shows/([^/]+)/Episodes", path)
        if m:
            return self.reply({"Items": [dto(e["Id"]) for e in episodes(m.group(1), q.get("seasonId"))]})
        m = re.fullmatch(r"/UserPlayedItems/([^/]+)", path)
        if m and method in ("POST", "DELETE"):
            target = m.group(1)
            ids = [target] + [e["Id"] for e in ITEMS.values()
                              if e["Type"] == "Episode" and target in (e["SeriesId"], e.get("SeasonId"))]
            for i in ids:
                ud(i)["Played"] = method == "POST"
                if method == "POST":
                    ud(i)["PlaybackPositionTicks"] = 0
            return self.reply(ud_dto(target))
        m = re.fullmatch(r"/UserFavoriteItems/([^/]+)", path)
        if m and method in ("POST", "DELETE"):
            ud(m.group(1))["IsFavorite"] = method == "POST"
            return self.reply(ud_dto(m.group(1)))
        if path.startswith("/Sessions/Playing"):
            data = json.loads(body or b"{}")
            print(f"REPORT {path} {data.get('PlayMethod')} {data.get('PlaySessionId')}", flush=True)
            if path.endswith("/Stopped") and data.get("ItemId") in ITEMS:
                item = ITEMS[data["ItemId"]]
                pos = data.get("PositionTicks", 0)
                if item.get("RunTimeTicks") and pos >= 0.9 * item["RunTimeTicks"]:
                    ud(item["Id"])["Played"] = True
                    ud(item["Id"])["PlaybackPositionTicks"] = 0
                else:
                    ud(item["Id"])["PlaybackPositionTicks"] = pos
            self.send_response(204)
            self.end_headers()
            return
        if path == "/Sessions/Logout":
            self.send_response(204)
            self.end_headers()
            return
        return self.reply({"error": "not found"}, 404)

    def do_GET(self):
        self.route("GET")

    def do_POST(self):
        self.route("POST")

    def do_DELETE(self):
        self.route("DELETE")


def main():
    port = 0
    if "--port" in sys.argv:
        port = int(sys.argv[sys.argv.index("--port") + 1])
    if "--media" in sys.argv:
        MEDIA[0] = sys.argv[sys.argv.index("--media") + 1]
    if "--name" in sys.argv:
        NAME[0] = sys.argv[sys.argv.index("--name") + 1]
    if "--token" in sys.argv:
        global TOKEN
        TOKEN = sys.argv[sys.argv.index("--token") + 1]
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    print(f"PORT {server.server_address[1]}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
