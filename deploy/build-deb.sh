#!/usr/bin/env bash
# Builds reely as a Debian 13 package, on any Linux machine with Docker or
# Podman (a Mac or Windows PC with Docker Desktop works too):
#
#   deploy/build-deb.sh [--no-tests]      ->  dist/reely_X.Y.Z_amd64.deb
#
# The build runs in a Debian 13 (trixie) container, so the package matches
# the box's libraries exactly and the box itself never needs compilers or
# Qt's development packages. The tests run first (--no-tests skips them).
#
# Then copy the .deb to the box and install it there:
#
#   sudo apt install ./reely_X.Y.Z_amd64.deb
#
# apt brings in what reely needs to run (cage, Qt, mpv's library...), and
# the package's setup creates the user and service, sets the web password,
# fetches yt-dlp and Deno and starts reely. An update is the same command
# with the newer .deb. REEL_CONTAINER=docker|podman picks the engine.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/.." && pwd)
die() { echo "build-deb: $*" >&2; exit 1; }

TESTS=1
for arg in "$@"; do
    case "$arg" in
        --no-tests) TESTS=0 ;;
        -h|--help) sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $arg" ;;
    esac
done

ENGINE=${REEL_CONTAINER:-}
if [ -z "$ENGINE" ]; then
    for e in podman docker; do command -v "$e" >/dev/null && { ENGINE=$e; break; }; done
fi
[ -n "$ENGINE" ] || die "needs Docker or Podman (apt install podman, or docker.io)"

mkdir -p "$REPO/dist"
echo ">> building in a Debian 13 container with $ENGINE (10-20 minutes the first time)"
# :z lets the container read the folder on SELinux systems (Fedora); a
# no-op elsewhere. The source is mounted read-only; only dist/ is written.
"$ENGINE" run --rm --platform linux/amd64 \
    -v "$REPO:/src:ro,z" -v "$REPO/dist:/out:z" \
    -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -e REEL_TESTS="$TESTS" \
    docker.io/library/debian:trixie bash /src/deploy/deb/build-inside.sh
ls -l "$REPO"/dist/reely_*.deb | tail -n 1
