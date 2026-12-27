#!/usr/bin/env bash
# Installs reely on Debian 13 and starts it full-screen on the TV at boot.
#
#   sudo ./deploy/install.sh [--check] [--no-start] [--games] [--keep-boot] [--force]
#
#   --check      only show what it finds and what it would install
#   --no-start   install, but don't (re)start reely now (it starts at boot)
#   --keep-boot  leave how the box starts as it is (no reely picture, boot
#                menu as it was)
#   --games      also install RetroArch and its cores (the Games app)
#   --force      try anyway on something that isn't Debian 13
#
# This builds reely ON the box, so it installs compilers and Qt's
# development packages there. To keep a box free of those, build a package
# on another machine instead (deploy/build-deb.sh) and install that.
#
# Run it from an unpacked reely source folder. It copies that folder to
# /opt/reely, builds it there and installs /usr/local/bin/reely, then runs
# deploy/reely-setup. Running it again is safe; deploy/update.sh does exactly
# that with a newer release. If the build fails, the installed reely stays.
#
# Outside reely itself it changes only how the box starts (reely's picture
# instead of text, the boot menu hidden; see --keep-boot). No apt sources, no
# network or firewall settings. Logs of the running app: sudo journalctl -t reely -f
set -euo pipefail

SRC=$(cd "$(dirname "$0")/.." && pwd)
OPT=${REEL_OPT:-/opt/reely}                  # tests point these elsewhere
STATE=${REEL_STATE:-/var/lib/reely}
SYS=${REEL_SYSFS:-/sys}
OS_RELEASE=${REEL_OS_RELEASE:-/etc/os-release}

CHECK=0 START=1 FORCE=0 FIRSTBOOT=0 GAMES=0 KEEP_BOOT=0
PREFIX=${REEL_PREFIX:-/usr/local}
usage() { sed -n '2,25p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }
for arg in "$@"; do
    case "$arg" in
        --check) CHECK=1 ;;
        --no-start) START=0 ;;
        --force) FORCE=1 ;;
        --games) GAMES=1 ;;
        --keep-boot) KEEP_BOOT=1 ;;
        --firstboot) FIRSTBOOT=1 ;;      # used by the USB installer's first boot
        -h|--help) usage ;;
        *) echo "unknown option: $arg" >&2; usage 1 ;;
    esac
done

if [ -t 1 ]; then B=$'\e[1m' G=$'\e[32m' Y=$'\e[33m' R=$'\e[31m' N=$'\e[0m'; else B='' G='' Y='' R='' N=''; fi
step() { echo; echo "${B}>> $*${N}"; }
ok()   { echo "   ${G}✓${N} $*"; }
warn() { echo "   ${Y}!${N} $*"; }
die()  { echo "${R}install: $*${N}" >&2; exit 1; }

# In a chroot (the Debian installer, a container build) nothing can start.
in_chroot() {
    [ -n "${REEL_ASSUME_CHROOT:-}" ] && return 0
    [ -r /proc/1/root ] || return 1
    [ "$(stat -c %d:%i /)" != "$(stat -c %d:%i /proc/1/root/. 2>/dev/null)" ]
}

# ---------------------------------------------------------------------------
step "System"

[ -f "$SRC/CMakeLists.txt" ] && grep -q '^project(reely ' "$SRC/CMakeLists.txt" \
    || die "$SRC is not a reely source folder"
REELY_VERSION=$(sed -n 's/^project(reely VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")
ok "reely $REELY_VERSION from $SRC"

# Read in a subshell: os-release sets VERSION, NAME, ID... for whoever sources it.
# shellcheck disable=SC1090
IFS='|' read -r OS_ID OS_VERSION_ID OS_CODENAME OS_PRETTY <<< "$(
    . "$OS_RELEASE"; echo "${ID:-}|${VERSION_ID:-}|${VERSION_CODENAME:-}|${PRETTY_NAME:-unknown system}")"
if [ "$OS_ID" = debian ] && [ "$OS_VERSION_ID" = 13 ]; then
    ok "Debian 13 ($OS_CODENAME)"
elif [ "$FORCE" = 1 ] || [ "$CHECK" = 1 ]; then
    warn "$OS_PRETTY: made for Debian 13, continuing anyway"
else
    die "this is $OS_PRETTY; reely is made for Debian 13 (--force to try anyway)"
fi
[ "$CHECK" = 1 ] || [ "$(id -u)" = 0 ] || die "run as root: sudo $0 $*"

# The panel (a router/NAS manager) on the same machine: reely leaves its
# network, firewall and boot settings alone; see the notes at the end.
PANEL=0
[ -e "${REEL_PANEL_CONF:-/etc/panel/panel.conf}" ] && PANEL=1 && ok "the panel is installed here; its settings are left alone"

# ---------------------------------------------------------------------------
step "Graphics"
# Straight from the PCI device list, so it works before any driver is in.
GPU=none
for dev in "$SYS"/bus/pci/devices/*; do
    [ -e "$dev/class" ] || continue
    case "$(cat "$dev/class")" in 0x03*) ;; *) continue ;; esac
    case "$(cat "$dev/vendor")" in
        0x8086) GPU=intel ;;
        0x1002) [ "$GPU" = intel ] || GPU=amd ;;
        *)      [ "$GPU" = none ] && GPU=other ;;
    esac
done
case "$GPU" in
    intel) ok "Intel graphics: hardware video decoding (VA-API)" ;;
    amd)   ok "AMD graphics: hardware video decoding (VA-API)" ;;
    other) warn "graphics without VA-API: the CPU decodes, or Jellyfin converts" ;;
    none)  warn "no PCI graphics found (a Raspberry Pi?): the CPU decodes, or Jellyfin converts" ;;
esac

# ---------------------------------------------------------------------------
PKGS=(
    # to build reely (and to update it later)
    build-essential cmake ninja-build pkg-config git
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev libqt6opengl6-dev
    libmpv-dev libva-dev qt6-httpserver-dev qt6-websockets-dev
    # to run it
    cage qt6-wayland wlr-randr fonts-inter vainfo alsa-utils wget ca-certificates openssl
    # Wake-on-LAN: the phone app switches the box on (reely-wol.service)
    ethtool
    # Bluetooth controllers, remotes and keyboards
    bluez
    # reely's picture while the box starts (the setup's "Boot picture"); the
    # label add-on too: without it Plymouth 24's script themes crash
    plymouth plymouth-label
    # the highlights apps: yt-dlp is a Python program; deno comes below
    python3 unzip
    qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-templates
    qml6-module-qtquick-window qml6-module-qtquick-effects qml6-module-qtqml-workerscript
    # Moments: Immich's thumbnails are WebP
    qt6-image-formats-plugins
)
# The Games app (--games): the emulator and one core per system (a system
# without its core simply doesn't show; some cores are in Debian's non-free).
[ "$GAMES" = 1 ] && PKGS+=(retroarch libretro-nestopia libretro-snes9x libretro-genesisplusgx
                           libretro-gambatte libretro-mgba)
case "$GPU" in
    # The non-free Intel driver when this Debian offers it, else the free one.
    # firmware-sof-signed: recent Intel audio (Gemini Lake on) has no sound
    # card at all without it, HDMI included.
    intel) PKGS+=(intel-media-va-driver-non-free intel-media-va-driver i965-va-driver firmware-intel-graphics
                  firmware-sof-signed) ;;
    amd)   PKGS+=(mesa-va-drivers firmware-amd-graphics) ;;
esac

if [ "$CHECK" = 1 ]; then
    step "Would install"
    echo "${PKGS[*]}" | fold -s -w 76 | sed 's/^/   /'
    exit 0
fi

step "Packages"
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
# Only what this Debian has: apt sources aren't touched, so a package from
# a component that isn't enabled (non-free) is left out rather than added.
# (In English whatever the system's language: "Candidate:" is matched.)
# (Captured first: piped into grep -q, apt-cache dies of SIGPIPE when grep
# stops reading, and pipefail then calls every package missing.)
has_candidate() {
    local policy
    policy=$(LC_ALL=C apt-cache policy "$1" 2>/dev/null) || return 1
    grep -q '^ *Candidate: [^(]' <<<"$policy"
}
AVAILABLE=() MISSING=()
for p in "${PKGS[@]}"; do
    if [ "$p" = intel-media-va-driver ] && has_candidate intel-media-va-driver-non-free; then
        continue    # the two conflict; the non-free one is already in the list
    fi
    if has_candidate "$p"; then AVAILABLE+=("$p"); else MISSING+=("$p"); fi
done
[ "${#AVAILABLE[@]}" -gt 0 ] || die "apt offers none of reely's packages: check 'apt-get update' and your apt sources"
apt-get install -y -q --no-install-recommends "${AVAILABLE[@]}"
ok "installed what reely needs"
for p in "${MISSING[@]}"; do
    case "$p" in
        intel-media-va-driver-non-free) ;;   # the free driver is used instead
        libretro-*|retroarch) warn "$p isn't available (Debian's contrib/non-free?): its games system is hidden" ;;
        *) warn "$p isn't available here, skipped" ;;
    esac
done

# ---------------------------------------------------------------------------
# Build a copy of the source next to the installed one, so a failed build
# leaves the running reely and its source untouched.

step "Build reely $REELY_VERSION (several minutes)"
NEW="$OPT.new"
[ "$SRC" != "$NEW" ] || die "run this from an unpacked release, not from $NEW (a build area)"
rm -rf "$NEW"
mkdir -p "$NEW"
tar -C "$SRC" --exclude=./build --exclude=./.git -cf - . | tar -C "$NEW" -xf -
cmake -S "$NEW" -B "$NEW/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX="$PREFIX" -DREEL_BUILD_TESTS=OFF > "$NEW/build.log" 2>&1 \
    && cmake --build "$NEW/build" >> "$NEW/build.log" 2>&1 \
    || { tail -n 30 "$NEW/build.log" >&2; command -v cmake >/dev/null || warn "cmake isn't installed: see the package step above"
         die "the build failed (log: $NEW/build.log); the installed reely is unchanged"; }
cmake --install "$NEW/build" > /dev/null || die "couldn't install the new build (log: $NEW/build.log)"
rm -rf "$NEW/build"
# The new source becomes /opt/reely; the one before is kept as .previous.
rm -rf "$OPT.previous"
if [ -d "$OPT" ]; then mv "$OPT" "$OPT.previous"; fi
mv "$NEW" "$OPT"
ok "installed /usr/local/bin/reely; source in $OPT"

# ---------------------------------------------------------------------------
if [ "$FIRSTBOOT" = 1 ]; then
    mkdir -p "$STATE"
    touch "$STATE/installed"
    systemctl disable reely-firstboot.service >/dev/null 2>&1 || true
fi

# The rest (user, service, password, yt-dlp, Deno, the decoding check, the
# start) is what the reely package does too: deploy/reely-setup.
SETUP_ARGS=()
[ "$START" = 0 ] && SETUP_ARGS+=(--no-start)
[ "$FIRSTBOOT" = 1 ] && SETUP_ARGS+=(--firstboot)
[ "$KEEP_BOOT" = 1 ] && SETUP_ARGS+=(--keep-boot)
REEL_BIN="$PREFIX/bin/reely" REEL_UNIT_TEMPLATE="$OPT/deploy/reely.service" \
REEL_UPDATE_HINT="switch to the package once: sudo $OPT/deploy/switch-to-package.sh" \
    exec bash "$OPT/deploy/reely-setup" "${SETUP_ARGS[@]}"
