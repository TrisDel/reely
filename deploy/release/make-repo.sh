#!/usr/bin/env bash
# Builds reely's apt repository (the folder GitHub Pages serves as /apt/):
# the packages, their index, signed, and notes.json (what's new in each
# version, from CHANGELOG.md) for the boxes' Update screen.
#
#   deploy/release/make-repo.sh REPO_DIR NEW.deb [KEEP]
#
# REPO_DIR holds the repository as published so far (or nothing). NEW.deb
# is added; the newest KEEP versions (default 3) stay, for going back.
# Signs with the GPG key in GNUPGHOME whose ID is in REELY_KEY_ID.
# Needs: apt-ftparchive (apt-utils), gpg, dpkg, python3.
set -euo pipefail
REPO=$1 NEW=$2 KEEP=${3:-3}
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$(cd "$HERE/../.." && pwd)
die() { echo "make-repo: $*" >&2; exit 1; }
[ -f "$NEW" ] || die "no such package: $NEW"
[ -n "${REELY_KEY_ID:-}" ] || die "REELY_KEY_ID isn't set"
mkdir -p "$REPO"

cp "$NEW" "$REPO/"
# Only the newest KEEP versions.
mapfile -t debs < <(cd "$REPO" && ls reely_*_amd64.deb 2>/dev/null \
    | sed 's/^reely_\(.*\)_amd64\.deb$/\1/' | sort -V -r)
for old in "${debs[@]:$KEEP}"; do rm -f "$REPO/reely_${old}_amd64.deb"; done

cd "$REPO"
apt-ftparchive packages . > Packages
gzip -9 -n -k -f Packages
apt-ftparchive -o APT::FTPArchive::Release::Origin=reely -o APT::FTPArchive::Release::Label=reely \
    -o APT::FTPArchive::Release::Suite=stable -o APT::FTPArchive::Release::Codename=stable \
    -o APT::FTPArchive::Release::Architectures=amd64 \
    -o APT::FTPArchive::Release::Description="reely, a TV front end for Jellyfin and Plex" \
    release . > Release
rm -f InRelease Release.gpg
gpg --batch --yes --default-key "$REELY_KEY_ID" --clearsign -o InRelease Release
gpg --batch --yes --default-key "$REELY_KEY_ID" --armor --detach-sign -o Release.gpg Release
gpg --batch --verify InRelease >/dev/null 2>&1 || die "the signature doesn't verify"

# What's new per version: the CHANGELOG's "## X.Y.Z" sections.
python3 - "$SRC/CHANGELOG.md" > notes.json <<'PY'
import json, re, sys
notes, version, lines = {}, None, []
for line in open(sys.argv[1], encoding="utf-8"):
    m = re.match(r"## (\d+\.\d+\.\d+)\s*$", line)
    if m:
        if version: notes[version] = "".join(lines).strip()
        version, lines = m.group(1), []
    elif version:
        lines.append(line)
if version: notes[version] = "".join(lines).strip()
# Plain text on the TV: no markdown code marks.
notes = {v: t.replace("`", "") for v, t in notes.items()}
json.dump(dict(list(notes.items())[:30]), sys.stdout, ensure_ascii=False, indent=1)
PY
ls -la
