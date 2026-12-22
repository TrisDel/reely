#!/usr/bin/env bash
# deploy/switch-to-package.sh against stand-in apt tools: the repository
# added, the package installed, the source build's program removed, the
# build tools marked for removal (or kept), and nothing done when the
# repository offers no reely.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
FAILS=0
pass() { echo "PASS: $*"; }
failt() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }

mkdir -p "$T/bin" "$T/local/bin"
cat > "$T/bin/apt-get" <<'X'
#!/bin/sh
echo "apt-get $*" >> "$CALLS"
X
cat > "$T/bin/apt-cache" <<'X'
#!/bin/sh
printf 'reely:\n  Installed: (none)\n  Candidate: %s\n' "${FAKE_CANDIDATE:-(none)}"
X
cat > "$T/bin/apt-mark" <<'X'
#!/bin/sh
echo "apt-mark $*" >> "$CALLS"
X
cat > "$T/bin/dpkg-query" <<'X'
#!/bin/sh
case "$*" in *cmake*|*qt6-base-dev*|*libmpv-dev*) printf 'ii ' ;; *) exit 1 ;; esac
X
chmod +x "$T/bin/"*

run() {
    : > "$T/calls"
    touch "$T/local/bin/reely"
    rm -f "$T/keyring.gpg" "$T/reely.sources"
    env PATH="$T/bin:$PATH" CALLS="$T/calls" REEL_TEST=1 REEL_KEYRING="$T/keyring.gpg" REEL_SOURCES="$T/reely.sources" \
        REEL_OPT="$T/opt" REEL_PREFIX="$T/local" REEL_APT_GET=apt-get REEL_APT_CACHE=apt-cache REEL_APT_MARK=apt-mark \
        REEL_DPKG_QUERY=dpkg-query bash "$REPO/deploy/switch-to-package.sh" "$@" > "$T/out" 2>&1
}

FAKE_CANDIDATE=0.19.0 run && pass "switches" || failt "failed: $(tail -3 "$T/out")"
cmp -s "$T/keyring.gpg" "$REPO/deploy/apt/reely-archive-keyring.gpg" && pass "the repository's key" || failt "no key"
grep -q "trisdel.github.io/reely/apt/" "$T/reely.sources" && pass "the repository's apt source" || failt "no source"
grep -q "apt-get -q update" "$T/calls" && pass "apt's lists refreshed" || failt "no update"
grep -q "install reely" "$T/calls" && pass "the package installed" || failt "no install"
[ ! -e "$T/local/bin/reely" ] && pass "the source build's program removed" || failt "program left"
grep -q "apt-mark auto cmake qt6-base-dev libmpv-dev" "$T/calls" && pass "build tools marked for removal" || failt "marks: $(grep mark "$T/calls")"
grep -q "autoremove --purge" "$T/calls" && pass "and removed" || failt "no autoremove"

FAKE_CANDIDATE=0.19.0 run --keep-build-tools
! grep -q "apt-mark\|autoremove" "$T/calls" && pass "--keep-build-tools keeps them" || failt "removed tools anyway"

if FAKE_CANDIDATE="(none)" run; then failt "went on without a package"; else
    ! grep -q "install reely" "$T/calls" && [ -e "$T/local/bin/reely" ] && pass "no package offered: stops, the source build stays" \
        || failt "changed things without a package"
fi

echo
[ "$FAILS" = 0 ] && echo "all passed" || { echo "$FAILS failed"; exit 1; }
