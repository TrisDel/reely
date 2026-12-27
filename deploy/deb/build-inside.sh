#!/usr/bin/env bash
# Runs inside the Debian 13 container started by deploy/build-deb.sh (or any
# Debian 13 machine): builds reely from /src and writes /out/reely_X.Y.Z_ARCH.deb.
set -euo pipefail
SRC=${REEL_SRC:-/src}
OUT=${REEL_OUT:-/out}
W=$(mktemp -d)
export DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8

echo ">> build tools (inside the container only)"
apt-get update -q
apt-get install -y -q --no-install-recommends \
    build-essential cmake ninja-build pkg-config dpkg-dev file ca-certificates \
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev libqt6opengl6-dev \
    libmpv-dev libva-dev qt6-httpserver-dev qt6-websockets-dev \
    qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-templates \
    qml6-module-qtquick-window qml6-module-qtquick-effects qml6-module-qtqml-workerscript \
    qml6-module-qtqml qml6-module-qtqml-models qt6-qpa-plugins python3 unzip \
    dbus-daemon dbus-bin > "$W/apt.log" \
    || { tail -n 20 "$W/apt.log"; exit 1; }

VERSION=$(sed -n 's/^project(reely VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")
ARCH=$(dpkg --print-architecture)
echo ">> reely $VERSION for $ARCH"
mkdir -p "$W/src"
tar -C "$SRC" --exclude=./build --exclude='./build-*' --exclude=./dist --exclude=./.git -cf - . | tar -C "$W/src" -xf -

TESTS_FLAG=OFF
[ "${REEL_TESTS:-1}" = 1 ] && TESTS_FLAG=ON
cmake -S "$W/src" -B "$W/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/usr -DREEL_BUILD_TESTS=$TESTS_FLAG > "$W/cmake.log" \
    || { tail -n 30 "$W/cmake.log"; exit 1; }
cmake --build "$W/build" > "$W/build.log" 2>&1 || { tail -n 40 "$W/build.log"; exit 1; }
if [ "$TESTS_FLAG" = ON ]; then
    # The tests of the locks around apps from outside reely need Deno (they
    # are skipped without it, but a release has to have run them). Not on the
    # PATH: the installer's tests are about a box without one.
    if [ -z "${REEL_DENO:-}" ] && [ "$ARCH" = amd64 ]; then
        apt-get install -y -q --no-install-recommends curl >> "$W/apt.log"
        if curl -fsSL -m 180 --retry 3 -o "$W/deno.zip" https://github.com/denoland/deno/releases/latest/download/deno-x86_64-unknown-linux-gnu.zip; then
            unzip -q -o "$W/deno.zip" deno -d "$W" && export REEL_DENO="$W/deno"
        elif [ -n "${CI:-}" ]; then
            echo "couldn't fetch Deno, which the tests need"; exit 1
        fi
    fi
    echo ">> tests"
    (cd "$W/build" && QT_QPA_PLATFORM=offscreen ctest --output-on-failure -LE slow) \
        || { echo "the tests failed: no package made (--no-tests to make one anyway)"; exit 1; }
fi

echo ">> package"
P=$W/pkg
DESTDIR=$P cmake --install "$W/build" > /dev/null
# The setup and its service template; the service points at /usr/bin/reely.
install -D -m 0755 "$SRC/deploy/reely-setup" "$P/usr/sbin/reely-setup"
sed -i -e 's#^BIN=${REEL_BIN:-/usr/local/bin/reely}#BIN=${REEL_BIN:-/usr/bin/reely}#' \
       -e 's#^UNIT_TEMPLATE=.*#UNIT_TEMPLATE=${REEL_UNIT_TEMPLATE:-/usr/share/reely/reely.service}#' \
       -e 's#^GAMES_HELPER=.*#GAMES_HELPER=${REEL_GAMES_HELPER:-/usr/libexec/reely/reely-games-helper}#' \
       -e 's#^GAMEPAD_HELPER=.*#GAMEPAD_HELPER=${REEL_GAMEPAD_HELPER:-/usr/libexec/reely/reely-gamepad-helper}#' \
       -e 's#^UPDATE_HELPER=.*#UPDATE_HELPER=${REEL_UPDATE_HELPER:-/usr/libexec/reely/reely-update-helper}#' \
       -e 's#^SHARE_HELPER=.*#SHARE_HELPER=${REEL_SHARE_HELPER:-/usr/libexec/reely/reely-share-helper}#' \
       -e 's#^UPDATE_HINT=.*#UPDATE_HINT=${REEL_UPDATE_HINT:-on the TV (Update tile), the phone or the web page}#' \
       -e 's#^SPLASH_THEME=.*#SPLASH_THEME=${REEL_SPLASH_THEME:-/usr/share/reely/plymouth}#' \
       "$P/usr/sbin/reely-setup"
grep -q '^GAMES_HELPER=${REEL_GAMES_HELPER:-/usr/libexec/reely/' "$P/usr/sbin/reely-setup" \
    && grep -q '^GAMEPAD_HELPER=${REEL_GAMEPAD_HELPER:-/usr/libexec/reely/' "$P/usr/sbin/reely-setup" \
    && grep -q '^UPDATE_HELPER=${REEL_UPDATE_HELPER:-/usr/libexec/reely/' "$P/usr/sbin/reely-setup" \
    && grep -q '^BIN=${REEL_BIN:-/usr/bin/reely}' "$P/usr/sbin/reely-setup" \
    && grep -q '^SPLASH_THEME=${REEL_SPLASH_THEME:-/usr/share/reely/plymouth}' "$P/usr/sbin/reely-setup" \
    || { echo "internal: setup paths not set"; exit 1; }
install -D -m 0644 "$SRC/deploy/reely.service" "$P/usr/share/reely/reely.service"
for f in reely.plymouth reely.script splash.png; do
    install -D -m 0644 "$SRC/deploy/plymouth/reely/$f" "$P/usr/share/reely/plymouth/$f"
done
install -D -m 0755 "$SRC/deploy/reely-games-helper" "$P/usr/libexec/reely/reely-games-helper"
install -D -m 0755 "$SRC/deploy/reely-gamepad-helper" "$P/usr/libexec/reely/reely-gamepad-helper"
install -D -m 0755 "$SRC/deploy/reely-update-helper" "$P/usr/libexec/reely/reely-update-helper"
install -D -m 0755 "$SRC/deploy/reely-share-helper" "$P/usr/libexec/reely/reely-share-helper"
install -D -m 0755 "$SRC/deploy/reely-voice" "$P/usr/libexec/reely/reely-voice"
# Updates: reely's signed repository (its key, and the source apt reads).
install -D -m 0644 "$SRC/deploy/apt/reely-archive-keyring.gpg" "$P/usr/share/keyrings/reely-archive-keyring.gpg"
install -D -m 0644 "$SRC/deploy/apt/reely.sources" "$P/etc/apt/sources.list.d/reely.sources"
install -D -m 0644 "$SRC/README.md" "$P/usr/share/doc/reely/README.md"
install -D -m 0644 "$SRC/CHANGELOG.md" "$P/usr/share/doc/reely/CHANGELOG.md"
install -D -m 0755 "$SRC/tools/split-scenes.sh" "$P/usr/share/reely/split-scenes.sh"
strip --strip-unneeded "$P/usr/bin/reely"

# Libraries from the binary itself (dpkg-shlibdeps wants a debian/control).
mkdir -p "$W/shl/debian"
printf 'Source: reely\n\nPackage: reely\nArchitecture: any\n' > "$W/shl/debian/control"
SHLIBS=$(cd "$W/shl" && dpkg-shlibdeps -O -e"$P/usr/bin/reely" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
[ -n "$SHLIBS" ] || { echo "internal: no library dependencies found"; exit 1; }

mkdir -p "$P/DEBIAN"
cat > "$P/DEBIAN/control" <<CONTROL
Package: reely
Version: $VERSION
Architecture: $ARCH
Maintainer: reely <reely@localhost>
Section: video
Priority: optional
Installed-Size: $(du -sk "$P" | cut -f1)
Depends: $SHLIBS, cage, qt6-wayland, qml6-module-qtquick, qml6-module-qtquick-controls,
 qml6-module-qtquick-templates, qml6-module-qtquick-window, qml6-module-qtquick-effects,
 qml6-module-qtqml-workerscript, qml6-module-qtqml, qml6-module-qtqml-models,
 wlr-randr, fonts-inter, python3, wget, unzip, ca-certificates, openssl, passwd, adduser, ethtool, bluez, cifs-utils,
 qt6-image-formats-plugins
Recommends: intel-media-va-driver-non-free | intel-media-va-driver | mesa-va-drivers, vainfo,
 firmware-sof-signed, plymouth, plymouth-label, firmware-realtek, firmware-iwlwifi
Suggests: retroarch, libretro-nestopia, libretro-snes9x, libretro-genesisplusgx,
 libretro-gambatte, libretro-mgba
Description: TV front end for Jellyfin, with NBA/MLB highlights
 Full-screen on the TV at boot (cage), driven by a remote. Plays your
 Jellyfin library with hardware video decoding, NBA and MLB game recaps
 from YouTube, and (with RetroArch) retro games. Managed from a phone
 browser on port 8080.
CONTROL
for f in postinst prerm postrm; do install -m 0755 "$SRC/deploy/deb/$f" "$P/DEBIAN/$f"; done
echo /etc/apt/sources.list.d/reely.sources > "$P/DEBIAN/conffiles"

mkdir -p "$OUT"
DEB=$OUT/reely_${VERSION}_${ARCH}.deb
dpkg-deb --root-owner-group --build "$P" "$DEB" > /dev/null
[ -n "${HOST_UID:-}" ] && chown "$HOST_UID:${HOST_GID:-$HOST_UID}" "$DEB"
echo ">> $DEB"
dpkg-deb --info "$DEB" | sed -n '/Depends/,/Description/p' | head -n 8
