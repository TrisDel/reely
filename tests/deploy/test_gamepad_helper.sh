#!/usr/bin/env bash
# The gamepad helper (deploy/reely-gamepad-helper) on a socket of its own,
# with its uinput side replaced by a log (REEL_GAMEPAD_FAKE): what it accepts,
# what it refuses, and that a closed connection unplugs its pads.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d)
FAILS=0
pass() { echo "PASS: $*"; }
failt() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }
SOCK=$T/pad.sock LOG=$T/uinput.log
REEL_GAMEPAD_LISTEN=$SOCK REEL_GAMEPAD_FAKE=$LOG python3 -I "$REPO/deploy/reely-gamepad-helper" &
PID=$!
trap 'kill $PID 2>/dev/null; rm -rf "$T"' EXIT
for i in $(seq 1 50); do [ -S "$SOCK" ] && break; sleep 0.1; done

python3 - "$SOCK" "$LOG" > "$T/out" <<'PY'
import socket, sys, time
path, log = sys.argv[1], sys.argv[2]
def conn():
    s = socket.socket(socket.AF_UNIX); s.connect(path); return s, s.makefile("r")
def say(c, line):
    s, f = c; s.sendall((line + "\n").encode()); return f.readline().strip()
a = conn()
print("open1", say(a, "open 1"))
print("open1again", say(a, "open 1"))
print("set", say(a, "set 1 17"))          # up + A
print("same", say(a, "set 1 17"))         # nothing changes: no events
print("release", say(a, "set 1 0"))
print("big", say(a, "set 1 99999"))       # bits outside the 12 buttons ignored
print("bad", say(a, "rm -rf /"))
print("badid", say(a, "open 0"))
print("notopen", say(a, "set 7 1"))
for n in (2, 3, 4):
    say(a, "open %d" % n)
print("fifth", say(a, "open 5"))
print("close", say(a, "close 4"))
print("fifthnow", say(a, "open 5"))
a[1].close(); a[0].close()                 # reely gone: every pad unplugged
time.sleep(0.3)
b = conn()
print("after", say(b, "open 9"))
PY
cat "$T/out"
check() { if grep -qxF -- "$1" "$T/out"; then pass "$2"; else failt "$2 (no '$1')"; fi; }
check "open1 ok 1" "a pad is made"
check "open1again err 1 is open" "not twice"
check "set ok 1" "buttons pressed"
check "bad err what?" "anything else refused"
check "badid err what?" "pad 0 refused"
check "notopen err 7 isn't open" "unknown pad"
check "fifth err 5: four pads already" "four pads at most"
check "fifthnow ok 5" "a fifth after one closed"
check "after ok 9" "a new connection starts fresh"
grep -qx "0x220=1 0x131=1" "$LOG" && pass "up and A go down together" || failt "events: $(cat "$LOG")"
grep -qx "0x220=0 0x131=0" "$LOG" && pass "and come up" || failt "release"
[ "$(grep -c '^create' "$LOG")" = 6 ] && pass "six pads made in all" || failt "creates: $(grep -c '^create' "$LOG")"
# one closed by hand, four with the connection, the last when the test ends
[ "$(grep -c '^destroy' "$LOG")" = 6 ] && pass "closing the connection unplugged its four" || failt "destroys: $(grep -c '^destroy' "$LOG")"
# the "big" mask: only the twelve buttons' codes ever go out
if grep -o '0x[0-9a-f]*=' "$LOG" | sort -u | grep -vqE '^0x(22[0-3]|13[01347ab])=$'; then failt "unknown buttons sent"
else pass "only known buttons"; fi

if [ "$FAILS" = 0 ]; then echo "all gamepad helper tests passed"; else echo "$FAILS gamepad helper test(s) failed."; exit 1; fi
