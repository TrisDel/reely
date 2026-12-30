#!/usr/bin/env bash
# Runs deploy/install.sh and deploy/update.sh against a fake system: a fake
# /sys tree for the hardware, stand-ins for apt, cmake, systemctl, vainfo,
# wget and friends (they log what they're asked), and a temporary folder in
# place of /opt/reely, /etc/systemd/system and /home/reely. Nothing on this
# machine is changed.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
FAILS=0
pass() { echo "PASS: $*"; }
failt() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }
expect() { if grep -qF -- "$2" "$1"; then pass "$3"; else failt "$3 (no '$2' in $(basename "$1"))"; sed 's/^/    /' "$1"; fi; }
reject() { if grep -qF -- "$2" "$1"; then failt "$3 (unexpected '$2')"; sed 's/^/    /' "$1"; else pass "$3"; fi; }
is_file() { if [ -e "$1" ]; then pass "$2"; else failt "$2 ($1 missing)"; fi; }

# --- fake hardware ----------------------------------------------------------
N=0
pci() { # root class vendor
    local d
    N=$((N + 1)); d="$1/bus/pci/devices/0000:00:$(printf %02x "$N").0"
    mkdir -p "$d"; echo "0x$2" > "$d/class"; echo "0x$3" > "$d/vendor"
}
GK41=$T/sys-gk41; pci "$GK41" 030000 8086; pci "$GK41" 040300 8086; pci "$GK41" 020000 10ec
AMD=$T/sys-amd;   pci "$AMD" 030000 1002
PI=$T/sys-pi;     mkdir -p "$PI/bus/pci/devices"; pci "$PI" 060400 14e4   # a PCIe bridge only

# --- fake system ------------------------------------------------------------
printf 'PRETTY_NAME="Debian GNU/Linux 13 (trixie)"\nID=debian\nVERSION_ID="13"\nVERSION_CODENAME=trixie\n' > "$T/debian13"
printf 'PRETTY_NAME="Ubuntu 24.04 LTS"\nID=ubuntu\nVERSION_ID="24.04"\nVERSION_CODENAME=noble\n' > "$T/ubuntu"
mkdir -p "$T/bin" "$T/dri" "$T/avahi"; touch "$T/dri/renderD128"
LOG=$T/calls.log
for cmd in apt-get systemctl useradd usermod chown; do
    printf '#!/bin/sh\necho "%s $*" >> "%s"\n' "$cmd" "$LOG" > "$T/bin/$cmd"
done
cat > "$T/bin/cmake" <<X
#!/bin/sh
echo "cmake \$*" >> "$LOG"
prev=; for a in "\$@"; do [ "\$prev" = -B ] && mkdir -p "\$a/CMakeFiles"; prev=\$a; done
[ "\$1" = --build ] && [ "\${FAKE_BUILD:-}" = fail ] && { echo "error: it broke"; exit 1; }
exit 0
X
cat > "$T/bin/apt-cache" <<'X'
#!/bin/sh
# policy PKG: available unless listed in $UNAVAILABLE. Speaks Dutch unless
# asked for LC_ALL=C, like a box set up in Dutch does.
if [ "${LC_ALL:-}" = C ]; then c=Candidate; n="(none)"; else c=Kandidaat; n="(geen)"; fi
case " ${UNAVAILABLE:-} " in *" $2 "*) echo "  $c: $n";; *) echo "  $c: 1.0-1";; esac
# More after the candidate, a moment later, as the real one writes it: a
# reader that stops early (grep -q) must not make the package look missing.
sleep 0.05; echo "  Version table:"; echo " *** 1.0-1 500"
X
cat > "$T/bin/id" <<'X'
#!/bin/sh
[ "$1" = -u ] && { echo 0; exit 0; }
[ -n "${FAKE_USER_EXISTS:-}" ] && exit 0
exit 1      # no user reely yet
X
cat > "$T/bin/install" <<'X'
#!/bin/sh
# the real install, minus owners (there's no user reely here)
args=; while [ $# -gt 0 ]; do case "$1" in -o|-g) shift ;; *) args="$args '$1'" ;; esac; shift; done
eval exec /usr/bin/install $args
X
cat > "$T/bin/runuser" <<'X'
#!/bin/sh
# Logs who it runs as and what, then runs it (as root here: no user reely).
echo "runuser $2 -- $(echo "$@" | sed 's/.* -- //' | cut -c1-60)" >> "$CALLS_LOG"
while [ "$1" != "--" ]; do shift; done; shift; exec "$@"
X
cat > "$T/bin/wget" <<'X'
#!/bin/sh
# FAKE_NET=down: no internet. A .zip URL gets deno (FAKE_DENO=broken: a
# deno that doesn't run); anything else yt-dlp.
[ "${FAKE_NET:-up}" = up ] || exit 4
out=; for a in "$@"; do [ "$prev" = -O ] && out=$a; prev=$a; url=$a; done
echo "wget $url" >> "$CALLS_LOG"
case "$url" in
    *.zip)
        d=$(mktemp -d)
        if [ "${FAKE_DENO:-}" = broken ]; then printf '#!/bin/sh\nexit 1\n' > "$d/deno"
        else printf '#!/bin/sh\necho "deno 2.5.0"\n' > "$d/deno"; fi
        chmod +x "$d/deno"
        python3 -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1], "w").write(sys.argv[2], "deno")' "$out" "$d/deno"
        rm -rf "$d" ;;
    *)  printf '#!/usr/bin/env python3\n# yt-dlp\n' > "$out" ;;
esac
X
# The boot: Plymouth is there; rebuilding the boot files only logs.
# FAKE_BOOT_FAIL=1: update-grub fails. FAKE_ALTERNATIVES=1: Ubuntu-style
# theme choice through update-alternatives.
printf '#!/bin/sh\nexit 0\n' > "$T/bin/plymouth"
printf '#!/bin/sh\necho "update-initramfs $*" >> "$CALLS_LOG"\n' > "$T/bin/update-initramfs"
printf '#!/bin/sh\necho "update-grub $*" >> "$CALLS_LOG"\n[ -z "${FAKE_BOOT_FAIL:-}" ]\n' > "$T/bin/update-grub"
cat > "$T/bin/update-alternatives" <<'X'
#!/bin/sh
[ -n "${FAKE_ALTERNATIVES:-}" ] || exit 2
# "empty": no theme registered yet (a minimal Ubuntu): asking finds none.
[ "$FAKE_ALTERNATIVES" = empty ] && [ "$1" = --query ] && exit 2
echo "update-alternatives $*" >> "$CALLS_LOG"
X
chmod +x "$T/bin/plymouth" "$T/bin/update-initramfs" "$T/bin/update-grub" "$T/bin/update-alternatives"
cat > "$T/bin/ss" <<'X'
#!/bin/sh
[ -n "${FAKE_PORT_TAKEN:-}" ] && echo 'LISTEN 0 50 *:8080 *:* users:(("java",pid=7,fd=9))'
exit 0
X
cat > "$T/bin/dpkg" <<'X'
#!/bin/sh
# dpkg -s PKG: installed only when listed in $FAKE_INSTALLED
[ "$1" = -s ] || exit 0
case " ${FAKE_INSTALLED:-} " in *" $2 "*) exit 0 ;; *) exit 1 ;; esac
X
# /proc/asound as on real boxes. The GK41: the ES8336 analog codec on
# device 0 (ALSA's default), HDMI 1-3 on 5-7, a Sony TV on the first.
A=$T/asound-gk41; mkdir -p "$A/card0"
printf ' 0 [sofessx8336    ]: sof-essx8336 - sof-essx8336\n                      BESSTARTech-GK41-Defaultstring-GB7\n' > "$A/cards"
printf '00-00: ES8336 (*) :  : playback 1 : capture 1\n00-05: HDMI 1 (*) :  : playback 1\n00-06: HDMI 2 (*) :  : playback 1\n00-07: HDMI 3 (*) :  : playback 1\n00-31: DeepBuffer (*) :  : playback 1\n' > "$A/pcm"
printf 'monitor_present\t\t1\neld_valid\t\t1\nmonitor_name\t\tSONY TV  *00\n' > "$A/card0/eld#2.0"
for i in 1 2 3 4 5 6 7 8; do printf 'monitor_present\t\t0\neld_valid\t\t0\n' > "$A/card0/eld#2.$i"; done
# A common Intel board: analog first, HDMI on 3, 7, 8; no TV reported.
A=$T/asound-pch; mkdir -p "$A/card0"
printf ' 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n' > "$A/cards"
printf '00-00: ALC269VC Analog : ALC269VC Analog : playback 1 : capture 1\n00-03: HDMI 0 : HDMI 0 : playback 1\n00-07: HDMI 1 : HDMI 1 : playback 1\n00-08: HDMI 2 : HDMI 2 : playback 1\n' > "$A/pcm"
# A card whose outputs are all HDMI (ALSA's default is HDMI already), and
# one with analog only.
A=$T/asound-hdmionly; mkdir -p "$A/card0"
printf ' 0 [HDMI           ]: HDA-Intel - HDA ATI HDMI\n' > "$A/cards"
printf '00-03: HDMI 0 : HDMI 0 : playback 1\n' > "$A/pcm"
A=$T/asound-analog; mkdir -p "$A/card0"
printf ' 0 [Generic        ]: HDA-Intel - HD-Audio Generic\n' > "$A/cards"
printf '00-00: ALC887 Analog : ALC887 Analog : playback 1 : capture 1\n' > "$A/pcm"
A=$T/asound-none; mkdir -p "$A"; echo "--- no soundcards ---" > "$A/cards"
cat > "$T/bin/vainfo" <<'X'
#!/bin/sh
# FAKE_VAINFO: ihd (works), i965 (only with LIBVA_DRIVER_NAME=i965), none
case "${FAKE_VAINFO:-ihd}" in
    ihd) ;; i965) [ "${LIBVA_DRIVER_NAME:-}" = i965 ] || exit 1 ;; *) exit 1 ;;
esac
printf 'vainfo: Driver version: Intel iHD driver - 25.2.3\n      VAProfileHEVCMain10 : VAEntrypointVLD\n'
X
chmod +x "$T/bin"/*

# A copy of the source, as it would be unpacked from a release.
mkdir -p "$T/src"
tar -C "$REPO" --exclude=./build --exclude=./.git -cf - . | tar -C "$T/src" -xf -
SRC=$T/src

reset_box() {
    rm -rf "$T/opt" "$T/units" "$T/home" "$T/state" "$T/localbin" "$T/prefix" "$T/asound.conf" "$T/games-state" "$T/boot"
    mkdir -p "$T/opt" "$T/units" "$T/localbin" "$T/prefix/bin"
    printf '#!/bin/sh\n' > "$T/prefix/bin/reely"; chmod +x "$T/prefix/bin/reely"   # "cmake --install"
}
run() { # name sysfs os [env...] -- [script] args
    local name=$1 sys=$2 os=$3; shift 3
    local envs=() script=$SRC/deploy/install.sh
    while [ "$1" != "--" ]; do envs+=("$1"); shift; done; shift
    case "${1:-}" in */*.sh) script=$1; shift ;; esac
    : > "$LOG"
    set +e
    env PATH="$T/bin:$PATH" REEL_SYSFS="$sys" REEL_OS_RELEASE="$os" REEL_DRI="$T/dri" \
        REEL_OPT="$T/opt/reely" REEL_UNIT_DIR="$T/units" REEL_STATE="$T/state" \
        REEL_HOME="$T/home/reely" REEL_PANEL_CONF="$T/panel.conf" TMPDIR="$T" REEL_GAMES_STATE="$T/games-state" \
        REEL_BIN_DIR="$T/localbin" REEL_PREFIX="$T/prefix" CALLS_LOG="$LOG" \
        REEL_SYSTEMD_RUN="$T" REEL_ASOUND="$T/asound-gk41" REEL_ASOUND_CONF="$T/asound.conf" \
        REEL_PLYMOUTH="$T/bin/plymouth" REEL_PLYMOUTH_THEMES="$T/boot/themes" REEL_PLYMOUTH_CONF="$T/boot/plymouthd.conf" \
        REEL_GRUB_DROPIN="$T/boot/grub.d/reely.cfg" REEL_LOGIND_DROPIN="$T/logind.d/reely.conf" REEL_BOOT_STAMP="$T/boot/stamp" \
        REEL_UPDATE_INITRAMFS="$T/bin/update-initramfs" REEL_UPDATE_GRUB="$T/bin/update-grub" \
        REEL_UPDATE_ALTERNATIVES="$T/bin/update-alternatives" REEL_PLYMOUTH_HOOK="$T/plymouth-hook" REEL_AVAHI_SERVICES="$T/avahi" "${envs[@]}" \
        bash "$script" "$@" > "$T/$name.out" 2>&1
    echo "rc=$?" > "$T/$name.rc"
    set -e
    cp "$LOG" "$T/$name.calls"
}
CONF=$T/home/reely/.config/reely/reely.conf

# 1. Only look.
reset_box; run check "$GK41" "$T/debian13" -- --check
expect "$T/check.rc" "rc=0" "check: succeeds"
expect "$T/check.out" "Intel graphics" "check: Intel graphics found"
expect "$T/check.out" "intel-media-va-driver-non-free" "check: Intel driver planned"
reject "$T/check.calls" "apt-get" "check: changes nothing"

# 2. A full install on a GK41.
reset_box; run full "$GK41" "$T/debian13" --
expect "$T/avahi/reely.service" "<type>_reely._tcp</type>" "full: announced for the phone app"
expect "$T/avahi/reely.service" "<port>8080</port>" "full: on the web page's port"
expect "$T/full.rc" "rc=0" "full: succeeds"
expect "$T/full.calls" "intel-media-va-driver-non-free" "full: non-free Intel driver when Debian has it"
reject "$T/full.calls" "intel-media-va-driver " "full: not also the free one (they conflict)"
reject "$T/full.calls" "retroarch" "full: no Games unless asked"
expect "$T/full.calls" "cage" "full: packages found though apt speaks Dutch"
expect "$T/full.out" "Build reely 0." "full: its own version in the build step"
reject "$T/full.out" "trixie) (several" "full: not Debian's version"
expect "$T/units/reely.service" "ExecStart=/usr/bin/cage -d -s -- $T/prefix/bin/reely" "full: unit points at the built reely"
expect "$T/full.calls" "cmake --install $T/opt/reely.new/build" "full: built and installed"
is_file "$T/opt/reely/CMakeLists.txt" "full: source kept in /opt/reely"
is_file "$T/opt/reely/deploy/update.sh" "full: update.sh in /opt/reely"
[ ! -e "$T/opt/reely.new" ] && pass "full: no staging folder left" || failt "full: staging folder left"
[ ! -e "$T/opt/reely/build" ] && pass "full: build folder removed" || failt "full: build folder left"
expect "$T/units/reely.service" "PAMName=login" "full: service installed"
expect "$T/full.calls" "useradd --create-home --home-dir $T/home/reely --shell /usr/sbin/nologin reely" "full: user created"
expect "$T/full.calls" "systemctl enable reely.service" "full: starts at boot"
expect "$T/units/reely-games.path" "PathExists=$T/games-state/inbox/request" "full: Games installer waits for reely"
expect "$T/units/reely-games.service" "ExecStart=$T/opt/reely/deploy/reely-games-helper" "full: Games installer runs the helper"
expect "$T/full.calls" "systemctl enable reely-games.path" "full: Games installer on at boot"
expect "$T/units/reely-gamepad.socket" "SocketGroup=reely" "full: gamepad socket only for reely"
expect "$T/units/reely-gamepad.service" "ExecStart=$T/opt/reely/deploy/reely-gamepad-helper" "full: gamepad helper"
expect "$T/full.calls" "systemctl enable reely-gamepad.socket" "full: gamepad socket on at boot"
[ -d "$T/games-state/inbox" ] && pass "full: Games inbox made" || failt "full: Games inbox made"
expect "$T/full.calls" "systemctl restart reely.service" "full: started now"
reject "$T/full.calls" "set-default" "full: default boot target untouched"
expect "$T/full.calls" "update-grub" "full: boot menu set up for reely (see the boot tests)"
expect "$CONF" "[web]" "full: web settings written"
pw=$(sed -n 's/^password=//p' "$CONF")
[ "${#pw}" = 12 ] && pass "full: random 12-character web password" || failt "full: web password '$pw'"
expect "$T/full.out" "password $pw" "full: password shown"
[ "$(stat -c %a "$CONF")" = 600 ] && pass "full: settings file private" || failt "full: settings mode $(stat -c %a "$CONF")"
is_file "$T/home/reely/.local/share/reely/reely/yt-dlp" "full: yt-dlp seeded"
expect "$T/full.out" "VA-API works" "full: hardware decoding checked"
expect "$T/full.calls" "deno-x86_64-unknown-linux-gnu.zip" "full: deno fetched for this architecture"
[ -x "$T/localbin/deno" ] && pass "full: deno installed" || failt "full: deno not installed"
expect "$T/full.calls" "python3" "full: python3 for yt-dlp"
expect "$T/full.calls" "firmware-sof-signed" "full: Intel audio firmware"
expect "$T/full.out" "sound card: sof-essx8336" "full: sound card found"
# The sound goes to HDMI 1 (the TV), through the mixer with a large buffer.
expect "$T/full.out" "sound to HDMI 1 of sofessx8336 (SONY TV)" "full: says where the sound goes"
expect "$T/asound.conf" 'pcm "hw:CARD=sofessx8336,DEV=5"' "full: HDMI 1 in asound.conf"
expect "$T/asound.conf" "type dmix" "full: through the mixer"
expect "$T/asound.conf" "buffer_size 16384" "full: with the large buffer"
expect "$T/asound.conf" "pcm.!default" "full: as the default"
# Again: the file is there (perhaps edited): left alone.
echo "# my own" >> "$T/asound.conf"
run again2 "$GK41" "$T/debian13" --
expect "$T/again2.out" "is there already, left as it is" "asound.conf: an existing one is kept"
expect "$T/asound.conf" "# my own" "asound.conf: not overwritten"
rm -f "$T/asound.conf"
run pch "$GK41" "$T/debian13" REEL_ASOUND="$T/asound-pch" --
expect "$T/asound.conf" 'pcm "hw:CARD=PCH,DEV=3"' "pch: first HDMI output when no TV is reported"
rm -f "$T/asound.conf"
run hdmionly "$AMD" "$T/debian13" REEL_ASOUND="$T/asound-hdmionly" --
[ ! -e "$T/asound.conf" ] && pass "hdmi-only card: nothing to change" || failt "hdmi-only card: wrote asound.conf"
run analog "$AMD" "$T/debian13" REEL_ASOUND="$T/asound-analog" --
[ ! -e "$T/asound.conf" ] && pass "analog only: nothing to change" || failt "analog only: wrote asound.conf"
# Everything in reely's home is written as reely: root never follows a link
# planted there.
expect "$T/full.calls" "runuser reely -- sh /" "full: reely.conf written as reely"
expect "$T/full.calls" "runuser reely -- sh -c mkdir" "full: yt-dlp put in place as reely"
reject "$T/full.calls" "chown" "full: nothing in reely's home changed by root"
# The summary comes before the start (a start can end a console session).
if grep -n "Phone remote and settings:" "$T/full.out" | cut -d: -f1 | { read -r a; b=$(grep -n ">> Start" "$T/full.out" | cut -d: -f1); [ "$a" -lt "$b" ]; }; then
    pass "full: web address shown before reely starts"; else failt "full: summary after the start"; fi
reject "$T/full.out" "panel" "full: no panel notes without the panel"
reject "$T/full.out" "already listens" "full: no port warning"

# 3. Again: password kept, the release before kept as .previous.
echo "marker" > "$T/opt/reely/OLD"
run again "$GK41" "$T/debian13" --
expect "$T/again.rc" "rc=0" "again: succeeds"
expect "$CONF" "password=$pw" "again: password kept"
reject "$T/again.out" "password $pw" "again: password not shown again"
is_file "$T/opt/reely.previous/OLD" "again: previous release kept"
[ "$(grep -c '^password=' "$CONF")" = 1 ] && pass "again: one password line" || failt "again: password lines"

# 3b. The user reely exists already (a re-run on a box): no useradd.
run exists "$GK41" "$T/debian13" FAKE_USER_EXISTS=1 --
reject "$T/exists.calls" "useradd" "exists: user not created again"
expect "$T/exists.calls" "usermod -aG video reely" "exists: groups still made sure of"

# 3b2. No sound card (the GK41 without its audio firmware).
run nosound "$GK41" "$T/debian13" REEL_ASOUND="$T/asound-none" --
expect "$T/nosound.out" "sudo apt install firmware-sof-signed && sudo reboot" "no sound: says how to fix it"
expect "$T/nosound.rc" "rc=0" "no sound: still installed"
run nosound2 "$GK41" "$T/debian13" REEL_ASOUND="$T/asound-none" FAKE_INSTALLED=firmware-sof-signed --
expect "$T/nosound2.out" "loads at the next boot" "no sound, firmware there: says reboot"
run nosound3 "$AMD" "$T/debian13" REEL_ASOUND="$T/asound-none" --
expect "$T/nosound3.out" "reely will play without sound" "no sound on AMD: plain warning"

# 3c. Run on the TV's own console: not started from there (it would end
# the session before the password is read).
run console "$GK41" "$T/debian13" REEL_TTY=/dev/tty1 --
expect "$T/console.rc" "rc=0" "console: installs"
reject "$T/console.calls" "systemctl restart reely" "console: not started from tty1"
expect "$T/console.out" "reboot, or run" "console: says how to start it"

# 3d. An old deno on PATH (yt-dlp needs 2.3+): replaced; a new one: kept.
mkdir -p "$T/olddeno"; printf '#!/bin/sh\necho "deno 1.46.3 (stable)"\n' > "$T/olddeno/deno"; chmod +x "$T/olddeno/deno"
reset_box; run olddeno "$GK41" "$T/debian13" "PATH=$T/bin:$T/olddeno:$PATH" --
[ -x "$T/localbin/deno" ] && pass "deno: an old one is replaced" || failt "deno: old one kept"
printf '#!/bin/sh\necho "deno 2.5.1 (stable)"\n' > "$T/olddeno/deno"
reset_box; run newdeno "$GK41" "$T/debian13" "PATH=$T/bin:$T/olddeno:$PATH" --
[ ! -e "$T/localbin/deno" ] && pass "deno: a new enough one is kept" || failt "deno: replaced a good one"

# 3e. Run from the build area of a failed build: refused, nothing deleted.
mkdir -p "$T/opt/reely.new"; tar -C "$SRC" -cf - . | tar -C "$T/opt/reely.new" -xf -
run fromnew "$GK41" "$T/debian13" -- "$T/opt/reely.new/deploy/install.sh"
expect "$T/fromnew.rc" "rc=1" "from .new: refused"
is_file "$T/opt/reely.new/CMakeLists.txt" "from .new: its source not deleted"
rm -rf "$T/opt/reely.new"

# 4. The build fails: what's installed stays as it was.
echo "marker" > "$T/opt/reely/OLD"
run broken "$GK41" "$T/debian13" FAKE_BUILD=fail --
expect "$T/broken.rc" "rc=1" "broken: fails"
expect "$T/broken.out" "the installed reely is unchanged" "broken: says so"
expect "$T/broken.out" "error: it broke" "broken: shows the build error"
is_file "$T/opt/reely/OLD" "broken: /opt/reely untouched"
reject "$T/broken.calls" "cmake --install" "broken: nothing installed"
reject "$T/broken.calls" "systemctl restart" "broken: nothing restarted"

# 5. No non-free in the apt sources: free driver, games without some cores.
reset_box; run free "$GK41" "$T/debian13" "UNAVAILABLE=intel-media-va-driver-non-free libretro-snes9x firmware-intel-graphics" --
expect "$T/free.rc" "rc=0" "free: succeeds"
reset_box; run games "$GK41" "$T/debian13" "UNAVAILABLE=libretro-snes9x" -- --games
expect "$T/games.calls" "retroarch" "games: emulator with --games"
expect "$T/games.out" "libretro-snes9x isn't available" "games: says which system is hidden"
expect "$T/free.calls" "intel-media-va-driver " "free: free Intel driver"
expect "$T/free.out" "firmware-intel-graphics isn't available" "free: missing firmware mentioned"
reject "$T/free.out" "intel-media-va-driver-non-free" "free: no noise about the non-free driver"

# 6. Older Intel graphics: the i965 driver for the service.
reset_box; run old "$GK41" "$T/debian13" FAKE_VAINFO=i965 --
expect "$T/old.out" "older Intel driver (i965)" "old: i965 used"
expect "$T/units/reely.service.d/vaapi.conf" "LIBVA_DRIVER_NAME=i965" "old: service told to use i965"

# 7. No VA-API, a Pi, AMD.
reset_box; run none "$GK41" "$T/debian13" FAKE_VAINFO=none --
expect "$T/none.out" "VA-API doesn't work" "none: warned"
expect "$T/none.rc" "rc=0" "none: still installed"
run pi "$PI" "$T/debian13" -- --check
expect "$T/pi.out" "no PCI graphics found" "pi: no VA-API graphics"
reject "$T/pi.out" "intel-media" "pi: no Intel driver"
run amd "$AMD" "$T/debian13" -- --check
expect "$T/amd.out" "mesa-va-drivers" "amd: Mesa driver planned"

# 8. Inside the USB installer (chroot): nothing started.
reset_box; run chroot "$GK41" "$T/debian13" REEL_ASSUME_CHROOT=1 --
expect "$T/chroot.out" "checked on the first start" "chroot: decode check deferred"
reject "$T/chroot.calls" "systemctl restart" "chroot: nothing started"
reset_box; run nosystemd "$GK41" "$T/debian13" REEL_SYSTEMD_RUN="$T/nowhere" --
reject "$T/nosystemd.calls" "systemctl restart" "no systemd running: nothing started"
expect "$T/nosystemd.rc" "rc=0" "no systemd running: still succeeds"

# 9. First boot from the USB installer: the source is already /opt/reely.
reset_box; mkdir -p "$T/opt/reely"; tar -C "$SRC" -cf - . | tar -C "$T/opt/reely" -xf -
run first "$GK41" "$T/debian13" -- "$T/opt/reely/deploy/install.sh" --firstboot
expect "$T/first.rc" "rc=0" "firstboot: succeeds"
expect "$T/first.calls" "systemctl disable reely-firstboot.service" "firstboot: runs once"
expect "$T/first.calls" "systemctl --no-block start reely.service" "firstboot: starts reely"
is_file "$T/state/installed" "firstboot: marked done"
is_file "$T/opt/reely/CMakeLists.txt" "firstboot: source still in /opt/reely"

# 10. Not Debian 13; not online.
reset_box; run ubuntu "$GK41" "$T/ubuntu" --
expect "$T/ubuntu.rc" "rc=1" "ubuntu: refused"
expect "$T/ubuntu.out" "made for Debian 13" "ubuntu: says why"
reset_box; run offline "$GK41" "$T/debian13" FAKE_NET=down --
expect "$T/offline.out" "reely fetches it on first use" "offline: yt-dlp later"
expect "$T/offline.rc" "rc=0" "offline: still installed"
expect "$T/offline.out" "couldn't install deno" "offline: deno later"
reset_box; run baddeno "$GK41" "$T/debian13" FAKE_DENO=broken --
[ ! -e "$T/localbin/deno" ] && pass "deno: one that doesn't run isn't installed" || failt "deno: broken one installed"
expect "$T/baddeno.rc" "rc=0" "deno: a failed download isn't fatal"

# 11. The panel on the same machine; port 8080 taken.
reset_box; touch "$T/panel.conf"
run panel "$GK41" "$T/debian13" FAKE_PORT_TAKEN=1 --
rm -f "$T/panel.conf"
expect "$T/panel.out" "the panel is installed here" "panel: noticed"
expect "$T/panel.out" "allow TCP 8080" "panel: firewall note"
expect "$T/panel.out" "http://127.0.0.1:8096" "panel: Jellyfin on this machine"
expect "$T/panel.out" "something else already listens on port 8080" "panel: port clash warned"

# 12. Settings already there: the password goes into the existing [web].
reset_box; mkdir -p "$(dirname "$CONF")"
printf '[General]\nserver=http://127.0.0.1:8096\n\n[web]\nport=8090\n\n[home]\nrecentlyAdded=true\n' > "$CONF"
run existing "$GK41" "$T/debian13" --
expect "$CONF" "server=http://127.0.0.1:8096" "existing: other settings kept"
if awk '/^\[/{s=$0} /^password=/{print s}' "$CONF" | grep -qx '\[web\]'; then
    pass "existing: password in [web]"; else failt "existing: password not in [web]"; cat "$CONF"; fi
[ "$(grep -c '^\[web\]' "$CONF")" = 1 ] && pass "existing: one [web] section" || failt "existing: [web] twice"
expect "$T/existing.out" ":8090" "existing: configured port shown"

# 12b. How QSettings writes and reads it: "password = mine" counts, CRLF
# lines too; an empty password doesn't (it's replaced, not kept).
reset_box; mkdir -p "$(dirname "$CONF")"
printf '[web]\npassword = mine\n' > "$CONF"
run spaced "$GK41" "$T/debian13" --
expect "$CONF" "password = mine" "spaced: own password kept"
reject "$T/spaced.out" "write it down" "spaced: no new password shown"
printf '[web]\r\nport=8090\r\n' > "$CONF"
run crlf "$GK41" "$T/debian13" --
[ "$(grep -c '^\[web\]' "$CONF")" = 1 ] && pass "crlf: one [web] section" || { failt "crlf: [web] twice"; cat -A "$CONF"; }
expect "$CONF" "port=8090" "crlf: other settings kept"
printf '[web]\npassword=\nuser=reely\n' > "$CONF"
run emptypw "$GK41" "$T/debian13" --
[ "$(grep -c '^password=' "$CONF")" = 1 ] && pass "emptypw: one password line" || failt "emptypw: password lines"
grep -q '^password=.\{12\}$' "$CONF" && pass "emptypw: empty password replaced" || { failt "emptypw: still empty"; cat "$CONF"; }

# 13. update.sh with a .tar.gz and a .bundle.
reset_box; run base "$GK41" "$T/debian13" --
mkdir -p "$T/rel/reely"; tar -C "$SRC" -cf - . | tar -C "$T/rel/reely" -xf -
sed -i 's/^project(reely VERSION [0-9.]*/project(reely VERSION 9.9.9/' "$T/rel/reely/CMakeLists.txt"
tar -C "$T/rel" -czf "$T/reely-9.9.9.tar.gz" reely
run upd "$GK41" "$T/debian13" -- "$T/opt/reely/deploy/update.sh" "$T/reely-9.9.9.tar.gz"
expect "$T/upd.rc" "rc=0" "update: succeeds"
expect "$T/upd.out" "-> 9.9.9" "update: says what to"
expect "$T/opt/reely/CMakeLists.txt" "VERSION 9.9.9" "update: new source in /opt/reely"
expect "$CONF" "password=" "update: password kept"
[ -z "$(ls "$T" | grep reely-update)" ] && pass "update: temporary folder removed" || failt "update: temporary folder left"
if command -v git >/dev/null; then
    ( cd "$T/rel/reely" && sed -i 's/VERSION 9.9.9/VERSION 9.9.10/' CMakeLists.txt \
      && git init -q && git add -A && git -c user.email=t@t -c user.name=t commit -qm r \
      && git bundle create -q "$T/reely-9.9.10.bundle" HEAD )
    run updb "$GK41" "$T/debian13" -- "$T/opt/reely/deploy/update.sh" "$T/reely-9.9.10.bundle"
    expect "$T/updb.out" "9.9.9 -> 9.9.10" "update: from a bundle"
fi
echo "not a release" > "$T/junk.tar.gz"
run junk "$GK41" "$T/debian13" -- "$T/opt/reely/deploy/update.sh" "$T/junk.tar.gz"
expect "$T/junk.rc" "rc=1" "update: junk refused"
expect "$T/opt/reely/CMakeLists.txt" "VERSION 9.9" "update: junk changed nothing"

echo
# An empty asound.conf (left by an earlier install) is replaced.
reset_box; : > "$T/asound.conf"; run emptyconf "$GK41" "$T/debian13" --
expect "$T/asound.conf" 'pcm "hw:CARD=sofessx8336,DEV=5"' "empty asound.conf: written anew"

# The Protectli FW2B (Braswell): analog first, HDMI 0-2 on 3, 7, 8; the TV
# on the third HDMI pin, which Intel hands the first HDMI device.
A=$T/asound-fw2b; mkdir -p "$A/card0"
printf ' 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n' > "$A/cards"
printf '00-00: ALC662 rev3 Analog : ALC662 rev3 Analog : playback 1 : capture 1\n00-03: HDMI 0 : HDMI 0 : playback 1\n00-07: HDMI 1 : HDMI 1 : playback 1\n00-08: HDMI 2 : HDMI 2 : playback 1\n' > "$A/pcm"
printf 'monitor_present\t\t0\n' > "$A/card0/eld#2.0"; printf 'monitor_present\t\t0\n' > "$A/card0/eld#2.1"
printf 'monitor_present\t\t1\neld_valid\t\t1\nmonitor_name\t\tSONY TV  *00\n' > "$A/card0/eld#2.2"
reset_box; run fw2b "$GK41" "$T/debian13" REEL_ASOUND="$A" --
expect "$T/asound.conf" 'pcm "hw:CARD=PCH,DEV=3"' "fw2b: the TV's HDMI"
expect "$T/fw2b.out" "(SONY TV)" "fw2b: names the TV"

# The start-up screen: reely's picture, the boot menu hidden, the boot files
# rebuilt once (and again only when something changed).
reset_box; run boot "$GK41" "$T/debian13" --
is_file "$T/boot/themes/reely/splash.png" "boot: reely's picture in place"
is_file "$T/boot/themes/reely/reely.script" "boot: its script in place"
expect "$T/boot/plymouthd.conf" "Theme=reely" "boot: reely's picture chosen"
expect "$T/boot/grub.d/reely.cfg" "GRUB_TIMEOUT_STYLE=hidden" "boot: menu hidden"
expect "$T/logind.d/reely.conf" "HandlePowerKey=ignore" "power button: a short press is reely's"
expect "$T/logind.d/reely.conf" "HandlePowerKeyLongPress=poweroff" "power button: held down, it shuts down"
expect "$T/boot/grub.d/reely.cfg" 'GRUB_CMDLINE_LINUX_DEFAULT="$GRUB_CMDLINE_LINUX_DEFAULT quiet splash' "boot: quiet, the box's own kernel options kept"
expect "$T/boot/grub.d/reely.cfg" "i915.fastboot=1" "boot: Intel keeps the firmware's screen mode"
expect "$T/boot.calls" "update-initramfs -u" "boot: initramfs rebuilt"
expect "$T/boot.calls" "update-grub" "boot: boot menu rebuilt"
reject "$T/boot.calls" "update-alternatives" "boot: Debian: no alternatives"
expect "$T/boot.out" "Esc while starting" "boot: says how to reach the menu"
run boot2 "$GK41" "$T/debian13" --
reject "$T/boot2.calls" "update-grub" "boot again: nothing rebuilt when nothing changed"
expect "$T/boot2.out" "(unchanged)" "boot again: says so"
reset_box; run bootamd "$AMD" "$T/debian13" --
reject "$T/boot/grub.d/reely.cfg" "i915" "boot amd: no Intel option"
reset_box; run bootubuntu "$GK41" "$T/debian13" FAKE_ALTERNATIVES=1 --
expect "$T/bootubuntu.calls" "update-alternatives --quiet --set default.plymouth $T/boot/themes/reely/reely.plymouth" "boot: Ubuntu-style theme choice"
# A minimal Ubuntu: no theme registered, but its start-up files take the
# theme from the alternative only, so reely registers its own.
echo 'THEME_PATH="$(update-alternatives --query default.plymouth 2>/dev/null)"' > "$T/plymouth-hook"
reset_box; run bootubuntu2 "$GK41" "$T/debian13" FAKE_ALTERNATIVES=empty --
expect "$T/bootubuntu2.calls" "update-alternatives --quiet --install $T/boot/themes/default.plymouth default.plymouth" "boot: minimal Ubuntu: theme registered"
rm -f "$T/plymouth-hook"
reset_box; run bootfail "$GK41" "$T/debian13" FAKE_BOOT_FAIL=1 --
expect "$T/bootfail.rc" "rc=0" "boot fail: install still succeeds"
expect "$T/bootfail.out" "couldn't rebuild the boot files" "boot fail: says so"
[ ! -e "$T/boot/stamp" ] && pass "boot fail: tried again next time" || failt "boot fail: marked done"
reset_box; run keepboot "$GK41" "$T/debian13" -- --keep-boot
[ ! -e "$T/boot/grub.d/reely.cfg" ] && pass "keep-boot: boot menu untouched" || failt "keep-boot: boot menu changed"
expect "$T/keepboot.out" "left as it is (--keep-boot)" "keep-boot: says so"
reset_box; touch "$T/panel.conf"; run bootpanel "$GK41" "$T/debian13" --; rm -f "$T/panel.conf"
[ ! -e "$T/boot/grub.d/reely.cfg" ] && pass "panel: boot left alone" || failt "panel: boot changed"
reset_box; run noplymouth "$GK41" "$T/debian13" REEL_PLYMOUTH=no-such-plymouth --
expect "$T/noplymouth.out" "plymouth isn't installed" "no plymouth: says what to install"
expect "$T/noplymouth.rc" "rc=0" "no plymouth: install still succeeds"
expect "$T/full.calls" "plymouth" "full: plymouth installed with reely"

if [ "$FAILS" = 0 ]; then echo "All install tests passed."; else echo "$FAILS install test(s) failed."; exit 1; fi
