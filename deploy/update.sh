#!/usr/bin/env bash
# Updates reely to a newer release and reinstalls it:
#
#   sudo /opt/reely/deploy/update.sh reely-X.Y.Z.tar.gz [install.sh options]
#
# Takes a release as a .tar.gz (the source folder) or a git .bundle. It is
# unpacked in a temporary folder and handed to that release's own
# install.sh, which builds it and only then replaces /opt/reely and the
# installed reely. If the build fails, the current reely keeps running.
# The release before is kept in /opt/reely.previous.
set -euo pipefail
OPT=${REEL_OPT:-/opt/reely}
die() { echo "update: $*" >&2; exit 1; }

[ $# -ge 1 ] || die "usage: sudo $0 reely-X.Y.Z.tar.gz [install.sh options]"
release=$(realpath "$1"); shift              # before anything changes directory
[ -f "$release" ] || die "no such file: $release"
[ "$(id -u)" = 0 ] || die "run as root: sudo $0 $release"

version_of() { sed -n 's/^project(reely VERSION \([0-9.]*\).*/\1/p' "$1/CMakeLists.txt" 2>/dev/null; }
before=$(version_of "$OPT"); before=${before:-none}

tmp=$(mktemp -d "${TMPDIR:-/var/tmp}/reely-update.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

case "$release" in
    *.tar.gz|*.tgz)
        tar -xzf "$release" -C "$tmp" || die "couldn't unpack $release" ;;
    *.bundle)
        command -v git >/dev/null || die "git is needed for a .bundle (apt install git)"
        git clone -q "$release" "$tmp/reely" || die "couldn't read $release" ;;
    *)  die "expected a .tar.gz or a .bundle: $release" ;;
esac

# The release's top folder (reely/, reely-0.7.0/, ...), or the archive's root.
src=
for d in "$tmp" "$tmp"/*/; do
    d=${d%/}
    if grep -qs '^project(reely ' "$d/CMakeLists.txt"; then src=$d; break; fi
done
[ -n "$src" ] || die "$release doesn't contain reely's source"
[ -x "$src/deploy/install.sh" ] || chmod +x "$src/deploy/install.sh"

echo ">> reely $before -> $(version_of "$src")"
bash "$src/deploy/install.sh" "$@"
