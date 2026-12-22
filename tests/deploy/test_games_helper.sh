#!/usr/bin/env bash
# Runs deploy/reely-games-helper (the Games installer) against stand-ins for
# apt-get, apt-cache and dpkg-query that keep a fake package list, in a
# temporary state folder. Nothing on this machine is changed.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
HELPER=$REPO/deploy/reely-games-helper
T=$(mktemp -d)
trap '[ -n "${KEEP:-}" ] && echo "kept $T" || rm -rf "$T"' EXIT
FAILS=0
pass() { echo "PASS: $*"; }
failt() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }
expect() { if grep -qF -- "$2" "$1"; then pass "$3"; else failt "$3 (no '$2' in $(basename "$1"))"; sed 's/^/    /' "$1"; fi; }
reject() { if grep -qF -- "$2" "$1"; then failt "$3 (unexpected '$2')"; sed 's/^/    /' "$1"; else pass "$3"; fi; }
field() { python3 -c 'import json,sys; v=json.load(open(sys.argv[1]))[sys.argv[2]]; print(" ".join(v) if isinstance(v, list) else v)' "$T/state/status.json" "$1"; }
is() { local got; got=$(field "$1"); if [ "$got" = "$2" ]; then pass "$3"; else failt "$3 ($1 is '$got', not '$2')"; fi; }

mkdir -p "$T/bin"
cat > "$T/bin/apt-get" <<'X'
#!/usr/bin/env python3
# Installs into / removes from $FAKE_DB, reporting progress on APT::Status-Fd.
import os, sys
args, fd = [], None
it = iter(sys.argv[1:])
for a in it:
    if a == "-o":
        opt = next(it)
        if opt.startswith("APT::Status-Fd="):
            fd = int(opt.split("=", 1)[1])
    elif not a.startswith("-"):
        args.append(a)
with open(os.environ["CALLS_LOG"], "a") as log:
    log.write("apt-get " + " ".join(args) + "\n")
out = os.fdopen(fd, "w") if fd is not None else open(os.devnull, "w")
db = set(open(os.environ["FAKE_DB"]).read().split())
verb, pkgs = args[0], args[1:]
if verb == "update":
    if os.environ.get("FAKE_OFFLINE"):
        print("E: Failed to fetch http://deb.debian.org/debian/dists/trixie/InRelease")
        sys.exit(100)
elif verb == "install":
    bad = os.environ.get("FAKE_BROKEN")
    for i, p in enumerate(pkgs):
        out.write("dlstatus:%d:%.1f:Retrieving file %d\n" % (i + 1, 100.0 * (i + 1) / len(pkgs), i + 1))
        out.flush()
    for i, p in enumerate(pkgs):
        if p == bad:
            print("E: Sub-process /usr/bin/dpkg returned an error code (1)")
            sys.exit(100)
        out.write("pmstatus:%s:%.1f:Installing %s\n" % (p, 100.0 * (i + 1) / len(pkgs), p))
        db.add(p)
elif verb == "remove":
    for p in pkgs:
        out.write("pmstatus:%s:50:Removing %s\n" % (p, p))
        db.discard(p)
open(os.environ["FAKE_DB"], "w").write("\n".join(sorted(db)))
X
cat > "$T/bin/apt-cache" <<'X'
#!/usr/bin/env python3
# policy: the sources (from $FAKE_POLICY), or per package a candidate unless
# it's in $UNAVAILABLE.
import os, sys
pkgs = sys.argv[2:]
if not pkgs:
    sys.stdout.write(open(os.environ["FAKE_POLICY"]).read())
for p in pkgs:
    cand = "(none)" if p in os.environ.get("UNAVAILABLE", "").split() else "1.0-1"
    print("%s:\n  Installed: (none)\n  Candidate: %s\n  Version table:" % (p, cand))
X
cat > "$T/bin/dpkg-query" <<'X'
#!/usr/bin/env python3
import os, sys
for p in open(os.environ["FAKE_DB"]).read().split():
    if p in sys.argv:
        print(p + "\tii ")
X
chmod +x "$T/bin"/*

# apt's view of a box with Debian main only (a local mirror).
cat > "$T/policy-main" <<'X'
Package files:
 100 /var/lib/dpkg/status
     release a=now
 500 http://ftp.nl.debian.org/debian trixie-updates/main amd64 Packages
     release v=13-updates,o=Debian,a=stable-updates,n=trixie-updates,l=Debian,c=main,b=amd64
     origin ftp.nl.debian.org
 500 http://security.debian.org/debian-security trixie-security/main amd64 Packages
     release v=13,o=Debian,a=stable-security,n=trixie-security,l=Debian-Security,c=main,b=amd64
     origin security.debian.org
 500 http://ftp.nl.debian.org/debian trixie/main amd64 Packages
     release v=13.1,o=Debian,a=stable,n=trixie,l=Debian,c=main,b=amd64
     origin ftp.nl.debian.org
 500 https://repo.jellyfin.org/debian trixie/main amd64 Packages
     release o=Jellyfin,a=trixie,n=trixie,l=Jellyfin,c=main,b=amd64
     origin repo.jellyfin.org
Pinned packages:
X
sed 's#trixie/main amd64#trixie/non-free amd64#; s#c=main,b=amd64#c=non-free,b=amd64#' "$T/policy-main" > "$T/nonfree-part"
{ cat "$T/policy-main"; grep -A2 'ftp.nl.debian.org/debian trixie/non-free' "$T/nonfree-part";
  sed -n '/ftp.nl.debian.org\/debian trixie\/non-free/{s/non-free/contrib/g;p;n;s/non-free/contrib/g;p}' "$T/nonfree-part"; } > "$T/policy-all"
printf 'PRETTY_NAME="Debian GNU/Linux 13 (trixie)"\nID=debian\nVERSION_CODENAME=trixie\n' > "$T/debian13"
printf 'ID=ubuntu\nVERSION_CODENAME=noble\n' > "$T/ubuntu"

reset() {
    rm -rf "$T/state" "$T/sources"
    mkdir -p "$T/state/inbox" "$T/sources"
    chmod 0755 "$T/state"
    : > "$T/db"; : > "$T/calls"
}
request() { printf '%s' "$1" > "$T/state/inbox/request"; }
helper() { # [env...]
    env PATH="$T/bin:$PATH" REEL_GAMES_STATE="$T/state" REEL_GAMES_SOURCES="$T/sources/reely-games.sources" \
        REEL_OS_RELEASE="$T/debian13" REEL_DEBIAN_KEYRING="$T/nokeyring" FAKE_DB="$T/db" CALLS_LOG="$T/calls" \
        FAKE_POLICY="$T/policy-main" "$@" python3 -I "$HELPER" > "$T/out" 2>&1 && echo "rc=0" > "$T/rc" || echo "rc=$?" > "$T/rc"
}

# --- setting up four consoles on a box with only Debian main
reset; request '{"id":"a1","consoles":["snes","nes","gb","gba"]}'
helper
expect "$T/rc" "rc=0" "setup: succeeds"
is state done "setup: done"
is id a1 "setup: answers the request it was given"
is percent 100 "setup: at 100%"
is consoles "nes snes gb gba" "setup: the four consoles, in order"
[ ! -e "$T/state/inbox/request" ] && pass "setup: request taken" || failt "setup: request taken"
S=$T/sources/reely-games.sources
expect "$S" "URIs: http://ftp.nl.debian.org/debian" "sources: the box's own mirror"
expect "$S" "Suites: trixie trixie-updates" "sources: the release and its updates"
expect "$S" "URIs: http://security.debian.org/debian-security" "sources: the security mirror"
expect "$S" "Components: contrib non-free" "sources: contrib and non-free"
reject "$S" "jellyfin" "sources: other repositories left alone"
expect "$T/calls" "apt-get update" "setup: apt updated"
expect "$T/calls" "apt-get install retroarch libretro-nestopia libretro-snes9x libretro-gambatte libretro-mgba" "setup: emulator and cores"
reject "$T/calls" "genesisplusgx" "setup: only what was asked"
expect "$T/state/last.log" "reely Games: nes snes gb gba" "setup: logged"
perm=$(stat -c %a "$T/state/status.json"); [ "$perm" = 644 ] && pass "status: readable by reely" || failt "status: mode $perm"

# --- changing consoles: Mega Drive in, Game Boy out
request '{"id":"a2","consoles":["nes","snes","gba","genesis"]}'
helper
is state done "change: done"
expect "$T/calls" "apt-get remove libretro-gambatte" "change: Game Boy removed"
expect "$T/calls" "libretro-genesisplusgx" "change: Mega Drive installed"
reject "$T/db" "libretro-gambatte" "change: gambatte gone"

# --- removing Games
request '{"id":"a3","consoles":[]}'
helper
is state done "remove: done"
is step removed "remove: says removed"
[ ! -s "$T/db" ] && pass "remove: everything gone" || { failt "remove: left $(cat "$T/db")"; }
is_there=$(ls "$T/sources"); [ -n "$is_there" ] && pass "remove: sources file kept" || failt "remove: sources kept"

# --- contrib and non-free already on: no file of our own
reset; request '{"id":"b1","consoles":["nes"]}'
helper FAKE_POLICY="$T/policy-all"
is state done "already on: done"
[ ! -e "$T/sources/reely-games.sources" ] && pass "already on: no extra sources file" || failt "already on: wrote a file"

# --- not Debian: sources left alone
reset; request '{"id":"b2","consoles":["nes"]}'
helper REEL_OS_RELEASE="$T/ubuntu"
is state done "ubuntu: done"
[ ! -e "$T/sources/reely-games.sources" ] && pass "ubuntu: sources untouched" || failt "ubuntu: wrote a file"

# --- a core apt doesn't have
reset; request '{"id":"c1","consoles":["nes","snes"]}'
helper UNAVAILABLE="libretro-snes9x"
is state done "missing core: still done"
is missing snes "missing core: reported"
is consoles nes "missing core: the others installed"

# --- no RetroArch at all
reset; request '{"id":"c2","consoles":["nes"]}'
helper UNAVAILABLE="retroarch"
is state failed "no retroarch: fails"
expect "$T/state/status.json" "RetroArch isn't available" "no retroarch: says why"

# --- offline
reset; request '{"id":"c3","consoles":["nes"]}'
helper FAKE_OFFLINE=1
is state failed "offline: fails"
expect "$T/state/status.json" "Is the box online?" "offline: says why"
reject "$T/calls" "apt-get install" "offline: nothing installed"

# --- dpkg breaks halfway
reset; request '{"id":"c4","consoles":["nes","gba"]}'
helper FAKE_BROKEN=libretro-mgba
is state failed "broken: fails"
expect "$T/state/status.json" "dpkg returned an error code" "broken: apt's error shown"

# --- requests it refuses: nothing runs, the file still goes
for bad in '{"id":"x","consoles":["nes","doom"]}' '{"id":"../x","consoles":[]}' 'not json' '{"id":"x"}' '["nes"]'; do
    reset; request "$bad"
    helper
    [ ! -e "$T/state/status.json" ] && [ ! -s "$T/calls" ] && [ ! -e "$T/state/inbox/request" ] \
        && pass "refused: $bad" || failt "refused: $bad"
done
reset; ln -s /etc/hostname "$T/state/inbox/request"; helper
[ ! -e "$T/state/status.json" ] && [ ! -L "$T/state/inbox/request" ] && pass "refused: a link" || failt "refused: a link"
reset; head -c 5000 /dev/zero | tr '\0' ' ' > "$T/state/inbox/request"; helper
[ ! -e "$T/state/status.json" ] && pass "refused: too large" || failt "refused: too large"
reset; mkdir "$T/state/inbox/request"; helper
[ ! -e "$T/state/inbox/request" ] && pass "refused: a folder, removed" || failt "refused: a folder"

# --- a state folder others can write to: refuses to run at all
reset; chmod 0777 "$T/state"; request '{"id":"d1","consoles":["nes"]}'; helper
expect "$T/rc" "rc=1" "unsafe state folder: refused"
reject "$T/calls" "apt-get" "unsafe state folder: nothing done"

if [ "$FAILS" = 0 ]; then echo "all Games installer tests passed"; else echo "$FAILS Games installer test(s) failed."; exit 1; fi
