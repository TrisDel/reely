#!/usr/bin/env python3
"""Stands in for yt-dlp: three channels, videos with chapters, and (with
REEL_FAKE_FILM) an address to play. What the titles look like is what the
channels wrote in December 2026."""
import json, os, sys

args, url = sys.argv[1:], sys.argv[-1]
if log := os.environ.get("REEL_FAKE_LOG"):
    with open(log, "a") as f:
        f.write(url + "\n")
D22, D21, D20 = 1798000000, 1797913600, 1797827200       # 23, 22 and 21 December, 04:26 UTC
RECAPS = {
    "sg4bd04NB1I": ("NBA's Nightly Recap | December 22, 2026", D22, 1000, [
        (0, "Raptors at Wizards"), (200, "Pistons at Thunder"), (381, "Mavericks at Warriors"), (584, "Player of the night"),
        (710, "Top 5 plays of the night"), (801, "NBA Standings"), (833, "Post game pressers")]),
    "7VeIUJII5ys": ("NBA's Nightly Recap | December 20, 2026", D20, 1300, [
        (0, "Pistons at Celtics"), (152, "Rockets at Raptors"), (295, "Thunder at Hawks"), (427, "Jazz at Cavaliers"),
        (555, "Kings at Heat"), (687, "Spurs vs. Pelicans"), (817, "Top 10 Plays of the night"), (1000, "Player and Coach pressers")]),
}
NFL = {
    "6-o5Q5aDu08": ("Dallas Cowboys vs. Los Angeles Rams - Extended Highlights | NFL 2026 Season Week 15", 1797812000, 900),
    "cowboysRams": ("Dallas Cowboys vs. Los Angeles Rams Game Highlights | NFL 2026 Season Week 15", 1797813000, 480),
    "T1DK0XWFrQI": ("New York Jets vs Arizona Cardinals Game Highlights | 2026 NFL Season Week 15", 1797813341, 500),
    "gkGh-ljz17E": ("Denver Broncos vs Las Vegas Raiders Game Highlights | 2026 NFL Season Week 15", 1797814539, 510),
    "I6GwQb--LGA": ("Chicago Bears vs. Buffalo Bills - Extended Highlights | NFL 2026 Season Week 15", 1797742179, 700),
    "j6sqVqpSXF8": ("San Francisco 49ers vs. Los Angeles Chargers - Extended Highlights | NFL 2026 Season Week 15", 1797568818, 710),
    "PAkhv-yDP8c": ("Green Bay Packers vs. New Orleans Saints Game Highlights | NFL 2026 Season Week 13", 1796592836, 495),
    "aVuLEYcBGtQ": ("Seattle Seahawks vs. San Francisco 49ers Game Highlights | NFL 2026 Season Week 12", 1796000391, 505),
}

def entry(i, title, at, seconds, **more):
    return {"id": i, "title": title, "timestamp": at, "duration": seconds, "url": "https://www.youtube.com/watch?v=" + i, **more}

def channel(name):
    if name == "@NBA":
        yield entry("raptorsWiz1", "RAPTORS at WIZARDS | FULL GAME HIGHLIGHTS | December 22, 2026", D22, 900)
        yield entry("pistonsOKC1", "PISTONS at THUNDER | FULL GAME HIGHLIGHTS | December 22, 2026", D22, 910)
        yield entry("interview_1", "Steph Curry on his 50-point night | December 22, 2026", D22, 300)
        yield entry("shortshort1", "What a dunk | December 22, 2026", D22, 30) | {"url": "https://www.youtube.com/shorts/shortshort1"}
        for i, (title, at, seconds, _) in RECAPS.items():
            yield entry(i, title, at, seconds)
        yield entry("DufB8YCox_o", "NBA's Top 10 Plays of the Night | December 21, 2026", D21, 330)
        yield entry("sixersHorn1", "76ERS at HORNETS | FULL GAME HIGHLIGHTS | December 21, 2026", D21, 890)
        yield entry("trailBlaze1", "TRAIL BLAZERS at HORNETS | FULL GAME HIGHLIGHTS | December 21, 2026", D21, 890)
        yield entry("pistonsBos1", "PISTONS at CELTICS | FULL GAME HIGHLIGHTS | December 20, 2026", D20, 895)
    elif name == "@NFL":
        yield entry("nflOther_01", "Top plays of Week 15 | NFL 2026 Season", 1797900000, 400)
        for i, (title, at, seconds) in NFL.items():
            yield entry(i, title, at + 40000, seconds)            # a listing only knows roughly
    else:
        yield entry("mlbmlbmlb01", "Yankees vs. Red Sox Game Highlights | MLB", D22, 400)

if "--flat-playlist" in args:
    for v in channel(url.split("youtube.com/")[-1].split("/")[0]):
        print(json.dumps(v))
    sys.exit()
i = url.split("v=")[-1][:11]
if i == "gonegonegon":
    sys.exit("ERROR: [youtube] gonegonegon: Video unavailable")
title, at, seconds, chapters = RECAPS.get(i) or (*NFL.get(i, ("A video", D22, 600)), [])
ends = [c[0] for c in chapters[1:]] + [seconds]
v = entry(i, title, at, seconds, webpage_url=url, chapters=[{"title": t, "start_time": a, "end_time": b} for (a, t), b in zip(chapters, ends)] or None)
if "-f" in args:
    v["url"] = os.environ.get("REEL_FAKE_FILM", "https://film.example/" + i + ".mp4")
print(json.dumps(v))
