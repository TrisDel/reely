#!/usr/bin/env bash
# Switches a box that builds reely from source (deploy/install.sh, reely in
# /usr/local) to reely's package and its updates, once. After this the box
# updates from the TV, the phone or the web page, and builds nothing.
#
#   sudo /opt/reely/deploy/switch-to-package.sh [--keep-build-tools]
#
# - adds reely's package repository (signed; its key comes with this source)
# - installs the reely package: same settings, sign-ins and Games
# - removes the source build's program (/usr/local/bin/reely)
# - removes the compilers and Qt development packages install.sh added
#   (--keep-build-tools leaves them)
# /opt/reely itself is left; delete it when all is well.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
KEYRING_SRC=$HERE/apt/reely-archive-keyring.gpg
SOURCES_SRC=$HERE/apt/reely.sources
KEYRING=${REEL_KEYRING:-/usr/share/keyrings/reely-archive-keyring.gpg}
SOURCES=${REEL_SOURCES:-/etc/apt/sources.list.d/reely.sources}
OPT=${REEL_OPT:-/opt/reely}
PREFIX=${REEL_PREFIX:-/usr/local}
APT_GET=${REEL_APT_GET:-apt-get}
APT_CACHE=${REEL_APT_CACHE:-apt-cache}
APT_MARK=${REEL_APT_MARK:-apt-mark}
DPKG_QUERY=${REEL_DPKG_QUERY:-dpkg-query}
KEEP_TOOLS=0

for arg in "$@"; do
    case "$arg" in
        --keep-build-tools) KEEP_TOOLS=1 ;;
        -h|--help) sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done
step() { echo; echo ">> $*"; }
ok() { echo "   ok: $*"; }
die() { echo "   !! $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || [ -n "${REEL_TEST:-}" ] || die "run as root: sudo $0"
[ -f "$KEYRING_SRC" ] && [ -f "$SOURCES_SRC" ] || die "this source has no deploy/apt/ (it's older than 0.19.0)"
export DEBIAN_FRONTEND=noninteractive

step "reely's package repository"
install -D -m 0644 "$KEYRING_SRC" "$KEYRING"
install -D -m 0644 "$SOURCES_SRC" "$SOURCES"
"$APT_GET" -q update || die "apt couldn't read the package lists (is the box online?)"
policy=$(LC_ALL=C "$APT_CACHE" policy reely 2>/dev/null || true)
candidate=$(sed -n 's/^ *Candidate: //p' <<<"$policy" | head -n 1)
[ -n "$candidate" ] && [ "$candidate" != "(none)" ] || die "the repository offers no reely package yet: nothing changed but the apt source"
ok "reely $candidate is offered"

step "The reely package"
"$APT_GET" -y -q -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold install reely
ok "installed (its setup ran: the service now starts /usr/bin/reely)"

step "The source build"
# A source install puts only the program there (CMakeLists.txt: install(TARGETS reely)).
if [ -e "$PREFIX/bin/reely" ] || [ -L "$PREFIX/bin/reely" ]; then
    rm -f "$PREFIX/bin/reely"
    ok "removed $PREFIX/bin/reely"
else
    ok "nothing in $PREFIX"
fi
[ "$(command -v reely || true)" = /usr/bin/reely ] || [ -n "${REEL_TEST:-}" ] || die "the reely found first isn't the package's /usr/bin/reely"

if [ "$KEEP_TOOLS" = 0 ]; then
    step "The build tools"
    # What install.sh added to build reely; apt keeps whatever else needs them.
    TOOLS=(build-essential cmake ninja-build pkg-config qt6-base-dev qt6-base-private-dev qt6-declarative-dev
           libqt6opengl6-dev libmpv-dev libva-dev qt6-httpserver-dev qt6-websockets-dev)
    installed=()
    for p in "${TOOLS[@]}"; do
        "$DPKG_QUERY" -W -f '${db:Status-Abbrev}' "$p" 2>/dev/null | grep -q '^ii' && installed+=("$p")
    done
    if [ "${#installed[@]}" -gt 0 ]; then
        "$APT_MARK" auto "${installed[@]}" > /dev/null
        "$APT_GET" -y -q autoremove --purge
        ok "removed: ${installed[*]} (and what only they needed)"
    else
        ok "none installed"
    fi
fi

echo
echo "Done. reely updates from now on: Update on the TV, the phone or the web page."
echo "When all is well, the old source can go: sudo rm -rf $OPT $OPT.previous"
