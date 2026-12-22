#!/usr/bin/env bash
# shellcheck disable=SC2015 # "check && ok || bad": ok never fails
# deploy/usb/build-usb.sh end to end, on a stand-in for Debian's netinst
# (tests/deploy/make_fake_netinst.sh): download + checksum from a local
# "mirror", the files on the image, and both boot menus booted in QEMU
# (UEFI and BIOS), checking the installer gets the preseed on its boot line.
# Takes a minute or two (no KVM needed).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
for t in xorriso qemu-system-x86_64 grub-mkstandalone mformat busybox; do
    command -v "$t" >/dev/null || { echo "SKIP: needs $t"; exit 0; }
done
git -C "$REPO" rev-parse --git-dir >/dev/null 2>&1 || { echo "SKIP: $REPO isn't a git checkout"; exit 0; }
T=$(mktemp -d)
trap 'kill "$HTTP" 2>/dev/null || true; rm -rf "$T"' EXIT
FAILS=0
ok() { echo "PASS: $*"; }
bad() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }

# A local "cdimage.debian.org" with the stand-in ISO.
mkdir -p "$T/mirror"
"$HERE/make_fake_netinst.sh" "$T/mirror/debian-13.1.0-amd64-netinst.iso" >/dev/null
(cd "$T/mirror" && sha512sum debian-13.1.0-amd64-netinst.iso > SHA512SUMS \
    && echo "0000  debian-13.1.0-amd64-DVD-1.iso" >> SHA512SUMS)
python3 -m http.server --bind 127.0.0.1 8767 --directory "$T/mirror" >/dev/null 2>&1 &
HTTP=$!
sleep 1

HASH=$(openssl passwd -6 testpass)
echo "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl test" > "$T/key.pub"
build() { env XDG_CACHE_HOME="$T/cache" REEL_CDIMAGE=http://127.0.0.1:8767 \
    "$REPO/deploy/usb/build-usb.sh" --user tester --password-hash "$HASH" "$@"; }

if build --out "$T/reely.iso" --ssh-key "$T/key.pub" --timezone Europe/Amsterdam > "$T/build.log" 2>&1; then
    ok "image built from the downloaded ISO"
else
    bad "build failed"; cat "$T/build.log"; exit 1
fi
grep -q "checksum OK" "$T/build.log" && ok "download checksum verified" || bad "no checksum check"
# A second build uses the cached download.
build --out "$T/reel2.iso" --disk /dev/sda > "$T/build2.log" 2>&1 && ok "second build (cached ISO)" || bad "second build"

# A damaged download is caught.
echo damage >> "$T/mirror/debian-13.1.0-amd64-netinst.iso"
rm -rf "$T/cache"
if build --out "$T/x.iso" > "$T/bad.log" 2>&1; then bad "damaged ISO accepted"
else grep -q "checksum doesn't match" "$T/bad.log" && ok "damaged download refused" || bad "unclear error"; fi

# Wrong inputs are refused before doing anything.
build --user root --out "$T/x.iso" >/dev/null 2>&1 && bad "user root accepted" || ok "user root refused"
build --user reely --out "$T/x.iso" >/dev/null 2>&1 && bad "user reely accepted" || ok "user reely refused (the app's own account)"
build --disk /dev/sda1x --out "$T/x.iso" >/dev/null 2>&1 && bad "bad disk accepted" || ok "bad disk refused"
printf 'not debian' > "$T/other.iso"
build --iso "$T/other.iso" --out "$T/x.iso" >/dev/null 2>&1 && bad "non-Debian ISO accepted" || ok "non-Debian ISO refused"

# What's on the image.
X=$T/x; mkdir -p "$X"
xorriso -osirrox on -indev "$T/reely.iso" -extract /reely "$X/reely" -extract /boot/grub/grub.cfg "$X/grub.cfg" \
    -extract /md5sum.txt "$X/md5sum.txt" >/dev/null 2>&1
for f in preseed.cfg late.sh choose-disk.sh reely.tar.gz authorized_keys; do
    [ -f "$X/reely/$f" ] && ok "/reely/$f on the image" || bad "/reely/$f missing"
done
grep -q "passwd/username string tester" "$X/reely/preseed.cfg" && ok "preseed: user" || bad "preseed: user"
grep -qF "$HASH" "$X/reely/preseed.cfg" && ok "preseed: password hash intact" || bad "preseed: hash mangled"
grep -q "time/zone string Europe/Amsterdam" "$X/reely/preseed.cfg" && ok "preseed: timezone" || bad "preseed: timezone"
if command -v debconf-set-selections >/dev/null; then
    debconf-set-selections --checkonly "$X/reely/preseed.cfg" && ok "preseed: valid syntax" || bad "preseed: syntax"
fi
grep -q 'home=/target/home/tester' "$X/reely/late.sh" && ok "late.sh: user filled in" || bad "late.sh: user"
mkdir -p "$X/opt" && tar -xzf "$X/reely/reely.tar.gz" -C "$X/opt" && [ -x "$X/opt/reely/deploy/install.sh" ] \
    && git -C "$X/opt/reely" rev-parse --verify -q HEAD >/dev/null && [ -z "$(git -C "$X/opt/reely" remote)" ] \
    && ok "source unpacks without git, with history and the installer" || bad "source tarball"
grep -q "exit/poweroff boolean true" "$X/reely/preseed.cfg" && ok "preseed: switches off when done" || bad "preseed: poweroff"
tail -n1 "$X/grub.cfg" | grep -q "set timeout=-1" && ok "menu never starts by itself" || bad "menu timeout"
for f in reely/preseed.cfg boot/grub/grub.cfg; do
    sum=$(grep "  \./$f\$" "$X/md5sum.txt" | cut -d' ' -f1)
    src=$X/${f#reely/}; [ "$f" = boot/grub/grub.cfg ] && src=$X/grub.cfg || src=$X/reely/${f#reely/}
    [ "$sum" = "$(md5sum < "$src" | cut -d' ' -f1)" ] && ok "md5sum.txt updated for $f" || bad "md5sum.txt stale for $f"
done
xorriso -indev "$T/reely.iso" -report_el_torito plain 2>/dev/null | grep -q "UEFI  y" \
    && ok "UEFI boot record kept" || bad "UEFI boot record lost"

# Boot it: Enter on the menu must start the installer with our preseed.
for mode in uefi bios; do
    if line=$(MENU_WAIT=25 "$HERE/boot_iso.sh" "$T/reely.iso" "$mode" "$T/$mode.ppm" 2>&1 | grep -a "REEL-TEST"); then
        case "$line" in
            *"priority=critical preseed/file=/cdrom/reely/preseed.cfg locale="*) ok "$mode: boots Install reely by default" ;;
            *) bad "$mode: default entry isn't ours: $line" ;;
        esac
    else
        bad "$mode: didn't boot"
    fi
done

# From an unpacked release folder (no git): the folder as it is. (The
# mirror's copy was damaged on purpose above, so a fresh ISO.)
"$HERE/make_fake_netinst.sh" "$T/good.iso" >/dev/null
mkdir -p "$T/plain/reely"
tar -C "$REPO" --exclude=./.git -cf - . | tar -C "$T/plain/reely" -xf -
if env XDG_CACHE_HOME="$T/cache" REEL_CDIMAGE=http://127.0.0.1:8767 \
        "$T/plain/reely/deploy/usb/build-usb.sh" --user tester --password-hash "$HASH" \
        --iso "$T/good.iso" --out "$T/plain.iso" > "$T/plain.log" 2>&1; then
    P=$T/plainx; mkdir -p "$P/opt"
    xorriso -osirrox on -indev "$T/plain.iso" -extract /reely/reely.tar.gz "$P/reely.tar.gz" >/dev/null 2>&1
    version=$(sed -n 's/^project(reely VERSION \([0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt")
    tar -xzf "$P/reely.tar.gz" -C "$P/opt" && [ -x "$P/opt/reely/deploy/install.sh" ] \
        && grep -q ">> reely v$version" "$T/plain.log" \
        && ok "image built from a folder without git" || bad "folder without git: wrong source or version"
else
    bad "build from a folder without git"; cat "$T/plain.log"
fi

echo
if [ "$FAILS" = 0 ]; then echo "All USB image tests passed."; else echo "$FAILS USB image test(s) failed."; exit 1; fi
