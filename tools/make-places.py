#!/usr/bin/env python3
"""Makes data/places.qz: every place with 1000 or more people, from
GeoNames (cities1000, CC BY 4.0, https://www.geonames.org), as it comes with
the reverse_geocoder package. Moments uses it to name the places of photos
from a shared folder, without asking anyone on the internet.

    pip download --no-deps reverse_geocoder && python3 tools/make-places.py rg_cities1000.csv

Each line: latitude, longitude (4 decimals, about 10 m), name, country code.
"""
import csv, struct, sys, zlib
rows = []
with open(sys.argv[1], encoding="utf-8") as f:
    for r in csv.DictReader(f):
        name = r["name"].strip()
        if not name or "\t" in name:
            continue
        rows.append(f'{float(r["lat"]):.4f}\t{float(r["lon"]):.4f}\t{name}\t{r["cc"].strip()}\n')
rows.sort()
# Qt's own packing (qUncompress): the length, then zlib.
raw = "".join(rows).encode()
with open("data/places.qz", "wb") as out:
    out.write(struct.pack(">I", len(raw)) + zlib.compress(raw, 9))
print(len(rows), "places")
