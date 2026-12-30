#!/usr/bin/env bash
# Runs deploy/reely-update-helper (the updater) against a stand-in apt-get,
# dpkg-query and systemctl, and a local notes.json: what it reports after a
# check (a newer reely, its notes, Debian updates, a new kernel), that
# installing runs apt's full-upgrade with its progress, what it refuses, and
# that a failed install says why. Nothing on this machine changes.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
HELPER=$REPO/deploy/reely-update-helper
T=$(mktemp -d)
NOTES_PID=
cleanup() { [ -n "$NOTES_PID" ] && kill "$NOTES_PID" 2>/dev/null; [ -n "${KEEP:-}" ] && echo "kept $T" || rm -rf "$T"; }
trap cleanup EXIT
FAILS=0
pass() { echo "PASS: $*"; }
failt() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }
field() { python3 -c 'import json,sys; v=json.load(open(sys.argv[1])).get(sys.argv[2], ""); print(json.dumps(v) if isinstance(v,(list,bool)) else v)' "$T/state/status.json" "$1"; }
is() { local got; got=$(field "$1"); if [ "$got" = "$2" ]; then pass "$3"; else failt "$3 ($1 is '$got', not '$2')"; fi; }

command -v dpkg >/dev/null || { echo "SKIP: needs dpkg (for comparing versions)"; exit 0; }
mkdir -p "$T/bin" "$T/state/inbox" "$T/boot" "$T/www"
chmod 0755 "$T/state"
touch "$T/boot/vmlinuz-6.12.9-amd64"

# apt-get: "update", "-s full-upgrade" (what it would do), "full-upgrade"
# (with progress on APT::Status-Fd); FAKE_PENDING lists "pkg version" lines.
cat > "$T/bin/apt-get" <<'X'
#!/bin/bash
echo "apt-get $*" >> "$CALLS"
fd=
for a in "$@"; do case "$a" in APT::Status-Fd=*) fd=${a#APT::Status-Fd=} ;; esac; done
case " $* " in
  *" update "*) [ -n "${FAKE_OFFLINE:-}" ] && { echo "E: Failed to fetch https://example/apt/InRelease"; exit 100; }; exit 0 ;;
  *" -s "*" full-upgrade "*)
     while read -r p v; do [ -n "$p" ] && echo "Inst $p [0.0] ($v Debian:13/stable [amd64])"; done <<<"${FAKE_PENDING:-}"
     exit 0 ;;
  *" full-upgrade "*)
     [ -n "${FAKE_BREAK:-}" ] && { echo "E: Sub-process /usr/bin/dpkg returned an error code (1)"; exit 100; }
     if [ -n "$fd" ]; then
       echo "dlstatus:1:50:Downloading" >&$fd; echo "dlstatus:2:100:Downloaded" >&$fd
       echo "pmstatus:reely:50:Installing reely" >&$fd; echo "pmstatus:reely:100:Installed reely" >&$fd
     fi
     [ -n "${FAKE_NEW_KERNEL:-}" ] && touch "$BOOT/vmlinuz-6.12.10-amd64"
     echo "$FAKE_AFTER" > "$T/reely-version"
     exit 0 ;;
  *) exit 0 ;;
esac
X
cat > "$T/bin/dpkg-query" <<'X'
#!/bin/sh
echo "ii  $(cat "$T/reely-version")"
X
REAL_DPKG=$(command -v dpkg)
cat > "$T/bin/dpkg" <<X
#!/bin/sh
[ "\$1" = --compare-versions ] && exec "$REAL_DPKG" "\$@"
echo "dpkg \$*" >> "\$CALLS"
X
cat > "$T/bin/systemctl" <<'X'
#!/bin/sh
echo "systemctl $*" >> "$CALLS"
X
chmod +x "$T/bin/"*
echo "0.18.0" > "$T/reely-version"

# notes.json, served like the repository's.
cat > "$T/www/notes.json" <<'X'
{"0.20.0": "Too new: not in this update.", "0.19.0": "Updates from the TV.", "0.18.1": "A fix.", "0.18.0": "Already installed."}
X
PORT=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
(cd "$T/www" && exec python3 -m http.server "$PORT" --bind 127.0.0.1 >/dev/null 2>&1) & NOTES_PID=$!
printf 'Types: deb\nURIs: http://127.0.0.1:%s/\nSuites: ./\n' "$PORT" > "$T/reely.sources"
for _ in 1 2 3 4 5 6 7 8 9 10; do python3 -c "import urllib.request; urllib.request.urlopen('http://127.0.0.1:$PORT/notes.json')" 2>/dev/null && break; sleep 0.3; done

run() { # [--check | request-json] ; env FAKE_* passes through
    if [ "$1" = --check ]; then args=(--check); else printf '%s' "$1" > "$T/state/inbox/request"; args=(); fi
    env PATH="$T/bin:$PATH" T="$T" CALLS="$T/calls" BOOT="$T/boot" REEL_UPDATE_STATE="$T/state" \
        REEL_UPDATE_SOURCES="$T/reely.sources" REEL_BOOT="$T/boot" REEL_KERNEL=6.12.9-amd64 \
        REEL_ASOUND="$T/asound" REEL_ASOUND_CONF="$T/asound.conf" REEL_HOMES="$T/homes" \
        REEL_USERADD="$T/bin/useradd" REEL_CHPASSWD="$T/bin/chpasswd" REEL_GETENT="$T/bin/getent" \
        REEL_SYS="$T/sys" REEL_ETHTOOL="$T/bin/ethtool" REEL_CLOCK="$T/slept" REEL_SLEEP_WAIT=1 REEL_TTY="$T/no-console" \
        python3 -I "$HELPER" "${args[@]}" > "$T/out" 2>&1 || true
}
said() { python3 -c 'import json,sys; a=json.load(open(sys.argv[1])); print(a.get(sys.argv[2]))' "$T/state/answer.json" "$1"; }

# ---- The daily check
FAKE_PENDING=$'reely 0.19.0\nlibc6 2.41-12\nlinux-image-6.12.10-amd64 6.12.10-1' run --check
is state done "the daily check finishes"
is available "0.19.0" "a newer reely found"
is current "0.18.0" "the installed one"
is others "2" "two Debian updates"
is kernel "true" "a new kernel among them"
is reboot "false" "no restart needed yet"
notes=$(field notes)
case "$notes" in
  *"reely 0.19.0"*"Updates from the TV."*"reely 0.18.1"*"A fix."*) pass "notes: what's new since 0.18.0, newest first" ;;
  *) failt "notes: $notes" ;;
esac
case "$notes" in *"Too new"*|*"Already installed"*) failt "notes include other versions" ;; *) pass "notes only between the two" ;; esac
grep -q "apt-get -q -o DPkg::Lock::Timeout=120 update" "$T/calls" && pass "apt's lists refreshed" || failt "no apt-get update"
! grep -q " full-upgrade" <(grep -v " -s " "$T/calls") && pass "the check installs nothing" || failt "the check installed"

# ---- Nothing new
: > "$T/calls"
FAKE_PENDING= run '{"id":"c2","action":"check"}'
is available "" "up to date: no newer reely"
is others "0" "up to date: no other updates"
is id "c2" "the request's id"

# ---- Installing
: > "$T/calls"
FAKE_PENDING=$'reely 0.19.0\nlibc6 2.41-12\nlinux-image-6.12.10-amd64 6.12.10-1' FAKE_AFTER=0.19.0 FAKE_NEW_KERNEL=1 \
    run '{"id":"i1","action":"install"}'
is state done "install finishes"
is step installed "and says so"
is current "0.19.0" "the new reely is installed"
is available "" "nothing left to install"
is reboot "true" "a new kernel: restart the box"
grep -q "full-upgrade" <(grep -v " -s " "$T/calls" | grep "Status-Fd") && pass "apt's full-upgrade, with progress" || failt "no full-upgrade: $(cat "$T/calls")"
grep -q "force-confold" "$T/calls" && pass "keeps changed settings files" || failt "no --force-confold"
[ -n "$(field installedAt)" ] && pass "when, for reely's 'Updated' note" || failt "no installedAt"

# ---- A failing install says why
: > "$T/calls"
rm -f "$T/boot/vmlinuz-6.12.10-amd64"
echo "0.19.0" > "$T/reely-version"
FAKE_PENDING=$'libc6 2.41-13' FAKE_BREAK=1 run '{"id":"i2","action":"install"}'
is state failed "a broken install fails"
case "$(field message)" in *"dpkg returned an error"*) pass "with apt's reason" ;; *) failt "message: $(field message)" ;; esac
grep -q "dpkg --configure -a" "$T/calls" && pass "finishes dpkg's half-done work before trying again" || failt "no dpkg --configure -a"

# ---- Offline
FAKE_OFFLINE=1 run '{"id":"o1","action":"check"}'
is state failed "offline: the check fails"
case "$(field message)" in *"Failed to fetch"*) pass "saying it couldn't fetch" ;; *) failt "message: $(field message)" ;; esac

# ---- Restart
: > "$T/calls"
run '{"id":"r1","action":"reboot"}'
grep -q "systemctl --no-block reboot" "$T/calls" && pass "restart asks systemd" || failt "no reboot"

# ---- Shut down
: > "$T/calls"
run '{"id":"p1","action":"poweroff"}'
grep -q "systemctl --no-block poweroff" "$T/calls" && pass "shut down asks systemd" || failt "no poweroff"
is step shutting-down "and says so"

# ---- Sound to another output (Sound check on the web page)
mkdir -p "$T/asound" "$T/homes"
printf ' 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n                      HDA Intel PCH at 0xa1210000 irq 131\n' > "$T/asound/cards"
printf '00-00: ALC233 Analog : ALC233 Analog : playback 1 : capture 1\n00-03: HDMI 0 : HDMI 0 : playback 1\n00-07: HDMI 1 : HDMI 1 : playback 1\n' > "$T/asound/pcm"
cp "$T/state/status.json" "$T/before.json"
run '{"id":"s1","action":"sound","card":"PCH","dev":7}'
grep -q 'pcm "hw:CARD=PCH,DEV=7"' "$T/asound.conf" && pass "sound: asound.conf points at HDMI 1" || failt "sound: $(cat "$T/asound.conf" 2>&1)"
[ "$(said ok)" = True ] && pass "sound: answered ok ($(said message))" || failt "sound answer: $(cat "$T/state/answer.json")"
cmp -s "$T/before.json" "$T/state/status.json" && pass "sound: the update status is left alone" || failt "sound touched status.json"
cp "$T/asound.conf" "$T/asound.before"
run '{"id":"s2","action":"sound","card":"PCH","dev":9}'
[ "$(said ok)" = False ] && cmp -s "$T/asound.before" "$T/asound.conf" && pass "sound: an output that isn't there is refused" || failt "sound: dev 9 accepted"
for bad in '{"id":"s3","action":"sound","card":"PCH\"; rm","dev":3}' '{"id":"s4","action":"sound","card":"PCH","dev":"3"}' \
           '{"id":"s5","action":"sound","card":"PCH","dev":true}'; do
    rm -f "$T/state/answer.json"
    run "$bad"
    [ ! -e "$T/state/answer.json" ] && cmp -s "$T/asound.before" "$T/asound.conf" && pass "sound refused: ${bad:0:44}" || failt "sound accepted: $bad"
done

# ---- An admin login (web page)
cat > "$T/bin/getent" <<'X'
#!/bin/sh
case "$1 $2" in
  "passwd pat") [ -f "$T/passwd-pat" ] && cat "$T/passwd-pat" || exit 2 ;;
  "passwd svc") echo "svc:x:999:999::/var/lib/svc:/usr/sbin/nologin" ;;
  "group sudo"|"group audio") echo "$2:x:27:" ;;
  *) exit 2 ;;
esac
X
cat > "$T/bin/useradd" <<'X'
#!/bin/sh
echo "useradd $*" >> "$CALLS"
for last; do :; done
mkdir -p "$T/homes/$last"
echo "$last:x:1001:1001::$T/homes/$last:/bin/bash" > "$T/passwd-$last"
X
cat > "$T/bin/chpasswd" <<'X'
#!/bin/sh
cat > "$T/chpasswd-in"
echo "chpasswd" >> "$CALLS"
X
chmod +x "$T/bin/getent" "$T/bin/useradd" "$T/bin/chpasswd"
KEY="ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIExampleExampleExampleExampleExample pat@laptop"
: > "$T/calls"
run '{"id":"a1","action":"admin","name":"pat","password":"secret12","key":"'"$KEY"'"}'
grep -q "useradd --create-home --shell /bin/bash --groups sudo,audio pat" "$T/calls" && pass "admin: login made, in sudo" || failt "admin useradd: $(cat "$T/calls")"
[ "$(cat "$T/chpasswd-in")" = "pat:secret12" ] && pass "admin: password set" || failt "admin chpasswd: $(cat "$T/chpasswd-in")"
grep -qxF "$KEY" "$T/homes/pat/.ssh/authorized_keys" && pass "admin: SSH key added" || failt "admin key"
grep -q "systemctl enable --now ssh" "$T/calls" && pass "admin: SSH switched on" || failt "admin: ssh not enabled"
[ "$(said ok)" = True ] && ! grep -q secret12 "$T/state/answer.json" "$T/state/last-system.log" && pass "admin: answered, without the password" || failt "admin answer: $(cat "$T/state/answer.json")"
run '{"id":"a2","action":"admin","name":"pat","key":"'"$KEY"'"}'
[ "$(grep -c "" "$T/homes/pat/.ssh/authorized_keys")" = 1 ] && pass "admin: the same key isn't added twice" || failt "admin: key twice"
for bad in '{"id":"a3","action":"admin","name":"root","password":"secret12"}' \
           '{"id":"a4","action":"admin","name":"svc","password":"secret12"}' \
           '{"id":"a5","action":"admin","name":"bob","password":"abc"}' \
           '{"id":"a6","action":"admin","name":"bob","key":"not a key"}' \
           '{"id":"a7","action":"admin","name":"Bob;rm","password":"secret12"}' \
           '{"id":"a8","action":"admin","name":"bob"}'; do
    : > "$T/calls"; rm -f "$T/chpasswd-in"
    run "$bad"
    [ "$(said ok)" = False ] && ! grep -q "useradd" "$T/calls" && [ ! -e "$T/chpasswd-in" ] && pass "admin refused: ${bad:20:40}" || failt "admin accepted: $bad"
done

# ---- Standby
S=$T/sys
usb() { # path, then its interfaces as class:subclass:protocol
    local d=$S/devices/pci0000:00/0000:00:14.0/$1; shift
    mkdir -p "$d/power"; echo disabled > "$d/power/wakeup"; echo 0 > "$d/power/wakeup_count"; ln -s "$d" "$S/bus/usb/devices/$(basename "$d")"
    local n=0 c; for c in "$@"; do mkdir -p "$d/$(basename "$d"):1.$n"; IFS=: read -r a b p <<<"$c"
        echo "$a" > "$d/$(basename "$d"):1.$n/bInterfaceClass"; echo "$b" > "$d/$(basename "$d"):1.$n/bInterfaceSubClass"; echo "$p" > "$d/$(basename "$d"):1.$n/bInterfaceProtocol"; n=$((n+1)); done
}
mkdir -p "$S/power" "$S/class/rtc/rtc0" "$S/bus/usb/devices" "$S/class/net/enp1s0/device/power" "$S/class/net/wlan0/device" "$S/class/net/wlan0/wireless"
echo "freeze mem disk" > "$S/power/state"; echo "[s2idle] deep" > "$S/power/mem_sleep"; echo 1 | tee "$S/class/net/enp1s0/type" > "$S/class/net/wlan0/type"
echo 3 > "$S/class/net/enp1s0/device/power/wakeup_count"; : > "$S/class/rtc/rtc0/wakealarm"
# The network card is a PCI device; it and the power button are wakeup sources.
mkdir -p "$S/devices/pci0000:00/0000:01:00.0"; mv "$S/class/net/enp1s0/device/power" "$S/devices/pci0000:00/0000:01:00.0/"
rmdir "$S/class/net/enp1s0/device"; ln -s "$S/devices/pci0000:00/0000:01:00.0" "$S/class/net/enp1s0/device"
for w in 0:0000:01:00.0 1:PNP0C0C:00 2:0000:00:14.0; do mkdir -p "$S/class/wakeup/wakeup${w%%:*}"; echo "${w#*:}" > "$S/class/wakeup/wakeup${w%%:*}/name"; echo 5 > "$S/class/wakeup/wakeup${w%%:*}/event_count"; done
usb usb1; mkdir -p "$S/devices/pci0000:00/0000:00:14.0/power"; echo disabled > "$S/devices/pci0000:00/0000:00:14.0/power/wakeup"
usb usb1/1-2 09:00:00; usb usb1/1-2/1-2.1 03:01:01 03:01:02; usb usb1/1-3 03:01:02; usb usb1/1-4 e0:01:01 e0:01:01; usb usb1/1-5 01:01:00 03:00:00
U=$S/devices/pci0000:00/0000:00:14.0/usb1
mkdir -p "$U/1-5/1-5:1.1/input/input9/capabilities"; echo "7fdb000000000000 0 0 0 0" > "$U/1-5/1-5:1.1/input/input9/capabilities/key"
cat > "$T/bin/ethtool" <<'X'
#!/bin/sh
echo "ethtool $*" >> "$CALLS"
X
cat > "$T/bin/systemctl" <<'X'
#!/bin/sh
echo "systemctl $*" >> "$CALLS"
[ "$1" = suspend ] || exit 0
[ -n "$FAKE_NO_SLEEP" ] && exit 0
cp "$T/sys/class/rtc/rtc0/wakealarm" "$T/alarm-was"
[ -n "$FAKE_WAKER" ] && echo 9 > "$FAKE_WAKER"
[ -n "$FAKE_EVENT" ] && echo 6 > "$FAKE_EVENT"
echo "${FAKE_SLEPT:-20.4}" > "$T/slept"
X
chmod +x "$T/bin/ethtool" "$T/bin/systemctl"
nap() { : > "$T/calls"; echo 0 > "$T/slept"; echo 0 > "$U/1-2/1-2.1/power/wakeup_count"
       for w in "$S"/class/wakeup/*; do echo 5 > "$w/event_count"; done; run "$1"; }
nap '{"id":"n1","action":"sleep","wake":20}'
[ "$(said ok) $(said by) $(said slept)" = "True clock 20.4" ] && pass "standby: slept, and the clock woke it" || failt "standby: $(cat "$T/state/answer.json") $(cat "$T/out")"
grep -q "systemctl suspend -i" "$T/calls" && [ "$(cat "$T/alarm-was")" = "+20" ] && [ "$(cat "$S/class/rtc/rtc0/wakealarm")" = 0 ] && pass "standby: the clock set before, and cleared after" || failt "standby alarm: $(cat "$T/calls")"
[ "$(cat "$S/power/mem_sleep")" = deep ] && pass "standby: the deep kind" || failt "standby: mem_sleep"
on=; for d in 1-2/1-2.1 1-2 . ../ 1-3 1-4 1-5; do on="$on $(cat "$U/$d/power/wakeup")"; done
[ "$on" = " enabled enabled enabled enabled disabled disabled disabled" ] && pass "standby: a remote may wake it, a mouse, Bluetooth and a controller may not" || failt "standby wakers:$on"
[ "$(grep ethtool "$T/calls")" = "ethtool -s enp1s0 wol g" ] && pass "standby: the wired network may wake it" || failt "standby ethtool: $(cat "$T/calls")"
FAKE_SLEPT=12 FAKE_WAKER="$U/1-2/1-2.1/power/wakeup_count" nap '{"id":"n2","action":"sleep","wake":60}'
[ "$(said by)" = usb ] && pass "standby: woken by the remote" || failt "standby by: $(said by)"
FAKE_SLEPT=14 FAKE_WAKER="$U/1-4/power/wakeup_count" nap '{"id":"n7","action":"sleep","wake":60,"bluetooth":true}'
[ "$(cat "$U/1-4/power/wakeup")$(cat "$U/1-3/power/wakeup")" = enableddisabled ] && [ "$(said by)" = bluetooth ] && pass "standby: Bluetooth wakes it when reely says it may" || failt "standby bluetooth: $(cat "$T/state/answer.json")"
nap '{"id":"n8","action":"sleep","wake":20}'
[ "$(cat "$U/1-4/power/wakeup")" = disabled ] && pass "standby: and else it doesn't" || failt "standby: bluetooth still on"
FAKE_SLEPT=500 FAKE_WAKER="$S/class/net/enp1s0/device/power/wakeup_count" nap '{"id":"n3","action":"sleep","wake":0}'
[ "$(said by)" = network ] && [ "$(cat "$T/alarm-was")" = 0 ] && pass "standby: woken over the network, no clock" || failt "standby by: $(said by)"
# The light kind: the card doesn't count in its own wakeup_count, but as a wakeup source.
FAKE_SLEPT=700 FAKE_EVENT="$S/class/wakeup/wakeup0/event_count" nap '{"id":"n9","action":"sleep","wake":0}'
[ "$(said by)" = network ] && pass "standby: woken over the network (counted as a wakeup source)" || failt "standby by: $(said by)"
FAKE_SLEPT=700 FAKE_EVENT="$S/class/wakeup/wakeup1/event_count" nap '{"id":"n10","action":"sleep","wake":0}'
[ "$(said by)" = button ] && pass "standby: woken by its power button" || failt "standby by: $(said by)"
FAKE_SLEPT=700 nap '{"id":"n11","action":"sleep","wake":0}'
[ "$(said by)" = "" ] && pass "standby: nothing known, nothing said" || failt "standby by: $(said by)"
# Not behind the daily check (it holds the lock), but not in the middle of an install.
cp "$T/state/status.json" "$T/status-was.json"
echo '{"state":"working","action":"check"}' > "$T/state/status.json"
python3 -c 'import fcntl,sys,time; f=open(sys.argv[1],"w"); fcntl.flock(f,fcntl.LOCK_EX); time.sleep(6)' "$T/state/lock" & HOLD=$!
sleep 0.5
FAKE_SLEPT=30 nap '{"id":"n12","action":"sleep","wake":0}'
[ "$(said id) $(said ok)" = "n12 True" ] && pass "standby: doesn't wait for the daily check" || failt "standby behind the check: $(cat "$T/state/answer.json")"
echo '{"state":"working","action":"install"}' > "$T/state/status.json"
nap '{"id":"n13","action":"sleep","wake":0}'
[ "$(said id) $(said ok)" = "n13 False" ] && ! grep -q suspend "$T/calls" && pass "standby: not during an install" || failt "standby during an install: $(cat "$T/state/answer.json")"
kill $HOLD 2>/dev/null; wait $HOLD 2>/dev/null || true; mv "$T/status-was.json" "$T/state/status.json"
FAKE_NO_SLEEP=1 nap '{"id":"n4","action":"sleep","wake":20}'
[ "$(said ok)" = False ] && said message | grep -q "didn't go to sleep" && pass "standby: said when it didn't sleep" || failt "standby: $(cat "$T/state/answer.json")"
rm "$S/class/rtc/rtc0/wakealarm"; rmdir "$S/class/rtc/rtc0"
nap '{"id":"n5","action":"sleep","wake":20}'
[ "$(said ok)" = False ] && ! grep -q suspend "$T/calls" && pass "standby: no test without a clock to wake it" || failt "standby: slept without a clock"
echo freeze > "$S/power/state"
nap '{"id":"n6","action":"sleep","wake":0}'
[ "$(said ok)" = False ] && ! grep -q suspend "$T/calls" && pass "standby: not on a box without it" || failt "standby: tried anyway"

# ---- Bluetooth that's blocked in software
nap '{"id":"r1","action":"bluetooth"}'
[ "$(said ok)" = False ] && pass "bluetooth: nothing to unblock" || failt "bluetooth: $(cat "$T/state/answer.json")"
for i in 0 1; do mkdir -p "$S/class/rfkill/rfkill$i"; echo 1 > "$S/class/rfkill/rfkill$i/soft"; done
echo wlan > "$S/class/rfkill/rfkill0/type"; echo bluetooth > "$S/class/rfkill/rfkill1/type"
nap '{"id":"r2","action":"bluetooth"}'
[ "$(said ok)$(cat "$S/class/rfkill/rfkill0/soft")$(cat "$S/class/rfkill/rfkill1/soft")" = True10 ] && pass "bluetooth: unblocked, Wi-Fi left alone" || failt "bluetooth: $(cat "$T/state/answer.json")"

cat > "$T/bin/journalctl" <<'X'
#!/bin/sh
echo "usb 1-4: new full-speed USB device"
echo "Bluetooth: Core ver 2.22"
echo "Bluetooth: hci0: RTL: firmware file rtl_bt/rtl8761bu_fw.bin not found"
echo "Bluetooth: hci0: hardware error from 00:1A:7D:DA:71:13"
X
chmod +x "$T/bin/journalctl"; echo 0bda > "$U/1-4/idVendor"; echo 8771 > "$U/1-4/idProduct"; echo "Bluetooth Radio" > "$U/1-4/product"
nap '{"id":"r3","action":"bluetooth-report"}'
said message > "$T/said"
grep -q "Dongle: 0bda:8771 Bluetooth Radio" "$T/said" && grep -q "not found" "$T/said" && ! grep -qE "Core ver|full-speed|71:13" "$T/said" && pass "bluetooth: a report, without addresses" || failt "bluetooth report: $(cat "$T/said")"

# ---- Requests it refuses
cp "$T/state/status.json" "$T/before.json"
for bad in '{"id":"../x","action":"check"}' '{"id":"b","action":"install-everything"}' 'nope' \
           '{"id":"b","action":"sleep","wake":5}' '{"id":"b","action":"sleep"}' '{"id":"b","action":"sleep","wake":true}' '{"id":"b","action":"sleep","wake":20,"bluetooth":1}' \
           '{"id":"b","action":"install","packages":["evil"]}x'; do
    : > "$T/calls"
    run "$bad"
    if cmp -s "$T/before.json" "$T/state/status.json" && [ ! -s "$T/calls" ]; then pass "refused: ${bad:0:50}"; else failt "accepted: $bad"; fi
done
ln -s /etc/passwd "$T/state/inbox/request"
env PATH="$T/bin:$PATH" T="$T" CALLS="$T/calls" REEL_UPDATE_STATE="$T/state" python3 -I "$HELPER" >/dev/null 2>&1 || true
[ ! -L "$T/state/inbox/request" ] && pass "a link as the request: removed, not followed" || failt "link request"

chmod 0777 "$T/state"
run '{"id":"x","action":"check"}'
grep -q "only root can write" "$T/out" && pass "insecure state folder refused" || failt "ran with an insecure folder"

echo
[ "$FAILS" = 0 ] && echo "all passed" || { echo "$FAILS failed"; exit 1; }
