#!/usr/bin/env bash
# Builds a USB installer for a reely box: Debian 13's network installer
# with every question answered, plus reely. Boot the box from the stick,
# pick "Install reely", wait; after a restart reely sets itself up (hardware
# check, drivers, build) and starts. The box needs wired internet.
#
#   deploy/usb/build-usb.sh [options]
#
#   --disk DEVICE     disk to install on, e.g. /dev/mmcblk0 (eMMC) or
#                     /dev/nvme0n1. Default: the box's only internal disk;
#                     if it has several, the installer asks. ERASED.
#   --user NAME       your admin login for SSH/sudo (default: your user name
#                     here; not "reely", which is the app's own account)
#   --ssh-key FILE    public key to log in with (e.g. ~/.ssh/id_ed25519.pub)
#   --password-hash H the admin password, already hashed (openssl passwd -6);
#                     default: asks for the password
#   --hostname NAME   default: reely
#   --timezone TZ     default: this computer's, else Europe/Amsterdam
#   --locale L        default: en_US.UTF-8
#   --keymap K        keyboard layout, default: us
#   --iso FILE        a Debian 13 amd64 netinst ISO to use (default:
#                     downloaded from cdimage.debian.org and verified)
#   --out FILE        default: reely-installer-VERSION.iso
#   --write DEVICE    also write the image to this USB stick (asks first)
#
# Needs: xorriso, curl, openssl (apt install xorriso curl openssl). Run it
# in a git checkout (then only committed work goes on the stick) or in an
# unpacked release folder (then the folder as it is).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)

DISK="" USER_NAME=${SUDO_USER:-$(id -un)} SSH_KEY="" HASH="" HOST=reely
TZONE="" LOCALE=en_US.UTF-8 KEYMAP=us ISO="" OUT="" WRITE=""
CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/reely
MIRROR=${REEL_CDIMAGE:-https://cdimage.debian.org/debian-cd/current/amd64/iso-cd}

usage() { sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }
die() { echo "build-usb: $*" >&2; exit 1; }
need() { [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"; }

while [ $# -gt 0 ]; do
    case "$1" in
        --disk) need "$@"; DISK=$2; shift ;;
        --user) need "$@"; USER_NAME=$2; shift ;;
        --ssh-key) need "$@"; SSH_KEY=$2; shift ;;
        --password-hash) need "$@"; HASH=$2; shift ;;
        --hostname) need "$@"; HOST=$2; shift ;;
        --timezone) need "$@"; TZONE=$2; shift ;;
        --locale) need "$@"; LOCALE=$2; shift ;;
        --keymap) need "$@"; KEYMAP=$2; shift ;;
        --iso) need "$@"; ISO=$2; shift ;;
        --out) need "$@"; OUT=$2; shift ;;
        --write) need "$@"; WRITE=$2; shift ;;
        -h|--help) usage ;;
        *) echo "unknown option: $1" >&2; usage 1 ;;
    esac
    shift
done

for tool in xorriso curl openssl sha512sum md5sum; do
    command -v "$tool" >/dev/null || die "needs $tool (apt install xorriso curl openssl)"
done

# ---- Checks ----------------------------------------------------------------
[[ "$USER_NAME" =~ ^[a-z][a-z0-9_-]{0,31}$ ]] || die "--user: '$USER_NAME' isn't a valid login name"
# The app runs as its own unprivileged user "reely"; the admin must differ.
case "$USER_NAME" in root|reely) die "--user can't be $USER_NAME: pick your own name for the admin login" ;; esac
if [ -n "$SSH_KEY" ]; then
    [ -f "$SSH_KEY" ] || die "--ssh-key: no such file: $SSH_KEY"
    grep -q '^ssh-' "$SSH_KEY" || grep -q '^ecdsa-' "$SSH_KEY" || die "--ssh-key: $SSH_KEY isn't a public key"
fi
[[ "$HOST" =~ ^[a-zA-Z0-9][a-zA-Z0-9-]{0,62}$ ]] || die "--hostname: '$HOST' isn't a valid host name"
[ -z "$DISK" ] || [[ "$DISK" =~ ^/dev/(sd[a-z]+|vd[a-z]+|hd[a-z]+|mmcblk[0-9]+|nvme[0-9]+n[0-9]+)$ ]] \
    || die "--disk: give a whole disk like /dev/mmcblk0, /dev/nvme0n1 or /dev/sda (not a partition)"
[[ "$LOCALE" =~ ^[A-Za-z_]+\.UTF-8$ ]] || die "--locale: like en_US.UTF-8"
[[ "$KEYMAP" =~ ^[a-z]+$ ]] || die "--keymap: like us or de"
if [ -z "$TZONE" ]; then
    TZONE=$(timedatectl show -p Timezone --value 2>/dev/null || true)
    [ -n "$TZONE" ] && [ "$TZONE" != UTC ] || TZONE=Europe/Amsterdam
fi
[[ "$TZONE" =~ ^[A-Za-z_]+(/[A-Za-z_+-]+)*$ ]] || die "--timezone: like Europe/Amsterdam"
if [ -n "$HASH" ]; then
    [[ "$HASH" =~ ^\$[0-9a-z]+\$[./0-9A-Za-z$]+$ ]] || die "--password-hash: make one with: openssl passwd -6"
else
    [ -t 0 ] || die "no terminal to ask for the password: use --password-hash"
    read -r -s -p "Password for '$USER_NAME' on the box (SSH, sudo): " pw1; echo
    read -r -s -p "Again: " pw2; echo
    [ "$pw1" = "$pw2" ] || die "the passwords differ"
    [ ${#pw1} -ge 6 ] || die "use at least 6 characters"
    HASH=$(printf '%s' "$pw1" | openssl passwd -6 -stdin)
    unset pw1 pw2
fi

IS_GIT=0
git -C "$REPO" rev-parse --git-dir >/dev/null 2>&1 && IS_GIT=1

if [ "$IS_GIT" = 1 ]; then
    VERSION=$(git -C "$REPO" describe --tags --always 2>/dev/null || echo dev)
else
    VERSION=v$(sed -n 's/^project(reely VERSION \([0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt")
fi
OUT=${OUT:-reely-installer-$VERSION.iso}
if [ "$IS_GIT" = 1 ] && [ -n "$(git -C "$REPO" status --porcelain 2>/dev/null)" ]; then
    echo "note: uncommitted changes in $REPO are not included (the image has $VERSION)" >&2
fi

W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

# ---- Debian netinst ----------------------------------------------------------
if [ -z "$ISO" ]; then
    mkdir -p "$CACHE"
    echo ">> Debian 13 netinst ($MIRROR)"
    curl -fsSL "$MIRROR/SHA512SUMS" -o "$CACHE/SHA512SUMS" \
        || die "can't reach $MIRROR; download a Debian 13 amd64 netinst ISO yourself and use --iso"
    name=$(awk '$2 ~ /^debian-13(\.[0-9]+)*-amd64-netinst\.iso$/ { print $2; exit }' "$CACHE/SHA512SUMS")
    [ -n "$name" ] || die "Debian's current release is no longer 13; download a Debian 13 netinst ISO and use --iso"
    if ! (cd "$CACHE" && grep " $name\$" SHA512SUMS | sha512sum -c --status - 2>/dev/null); then
        curl -fL --progress-bar "$MIRROR/$name" -o "$CACHE/$name.part"
        mv "$CACHE/$name.part" "$CACHE/$name"
        (cd "$CACHE" && grep " $name\$" SHA512SUMS | sha512sum -c --status -) \
            || die "$name: checksum doesn't match (download damaged); run again"
    fi
    # The checksum list is signed by Debian's CD key (in the debian-keyring package).
    keyring=/usr/share/keyrings/debian-role-keys.gpg
    if command -v gpgv >/dev/null && [ -f "$keyring" ] \
            && curl -fsSL "$MIRROR/SHA512SUMS.sign" -o "$CACHE/SHA512SUMS.sign"; then
        gpgv --quiet --keyring "$keyring" "$CACHE/SHA512SUMS.sign" "$CACHE/SHA512SUMS" 2>/dev/null \
            || die "the signature on Debian's checksums doesn't verify"
        echo "   $name: checksum and Debian's signature OK"
    else
        echo "   $name: checksum OK (for the signature check too: apt install debian-keyring)"
    fi
    ISO=$CACHE/$name
fi
[ -f "$ISO" ] || die "no such file: $ISO"
xorriso -osirrox on -indev "$ISO" -extract /.disk/info "$W/info" >/dev/null 2>&1 || true
info=$(cat "$W/info" 2>/dev/null || true)
case "$info" in
    *"Debian GNU/Linux 13"*amd64*) echo "   using: $info" ;;
    *) die "$ISO doesn't look like a Debian 13 amd64 installer (${info:-no /.disk/info})" ;;
esac

# ---- What goes on the stick --------------------------------------------------
echo ">> reely $VERSION"
mkdir -p "$W/reely" "$W/orig"
# The source, packed so the installer can unpack it without git: a clean
# clone of a checkout, or the release folder without build output.
if [ "$IS_GIT" = 1 ]; then
    git clone -q --no-local "$REPO" "$W/src/reely" || die "couldn't copy the reely repository"
    git -C "$W/src/reely" remote remove origin
else
    mkdir -p "$W/src/reely"
    tar -C "$REPO" --exclude='./build*' --exclude='./*.iso' -cf - . | tar -C "$W/src/reely" -xf -
fi
tar -czf "$W/reely/reely.tar.gz" -C "$W/src" reely
rm -rf "$W/src"

fill() { # template -> stdout, with @VALUES@ filled in
    sed -e "s|@USER@|$USER_NAME|g" -e "s|@PASSWORD_HASH@|$HASH|g" -e "s|@HOSTNAME@|$HOST|g" \
        -e "s|@TIMEZONE@|$TZONE|g" -e "s|@LOCALE@|$LOCALE|g" -e "s|@KEYMAP@|$KEYMAP|g" \
        -e "s|@DISK@|$DISK|g" "$1"
}
fill "$HERE/preseed.cfg" > "$W/reely/preseed.cfg"
fill "$HERE/late.sh" > "$W/reely/late.sh"
cp "$HERE/choose-disk.sh" "$W/reely/choose-disk.sh"
[ -z "$SSH_KEY" ] || cp "$SSH_KEY" "$W/reely/authorized_keys"
if grep -hv '^ *#' "$W/reely/preseed.cfg" "$W/reely/late.sh" | grep '@[A-Z_]*@' >/dev/null; then
    die "internal: unfilled values in the preseed"
fi

# Boot line: answers needed before the preseed file is read.
BOOT="priority=critical preseed/file=/cdrom/reely/preseed.cfg locale=$LOCALE keymap=$KEYMAP"
BOOT="$BOOT netcfg/get_hostname=$HOST netcfg/get_domain="
LABEL="Install reely (erases ${DISK:-the disk})"

# UEFI menu (boot/grub/grub.cfg): our entry first, so it's the default.
changed=()
xorriso -osirrox on -indev "$ISO" -extract /boot/grub/grub.cfg "$W/orig/grub.cfg" >/dev/null 2>&1 \
    || die "no /boot/grub/grub.cfg in $ISO"
awk -v label="$LABEL" -v boot="$BOOT" '
    !done && /^menuentry / {
        print "menuentry \x27" label "\x27 {"
        print "    set background_color=black"
        print "    linux    /install.amd/vmlinuz vga=788 " boot " --- quiet"
        print "    initrd   /install.amd/initrd.gz"
        print "}"
        done = 1
    }
    { print }
    END {
        if (!done) exit 1
        # Wait for a key: never start installing (erasing) by itself.
        print "set timeout=-1"
    }
' "$W/orig/grub.cfg" > "$W/grub.cfg" || die "unexpected boot menu in $ISO (no menuentry)"
changed+=("$W/grub.cfg:/boot/grub/grub.cfg")

# BIOS menu (isolinux), for older machines.
if xorriso -osirrox on -indev "$ISO" -extract /isolinux "$W/isolinux" >/dev/null 2>&1 \
        && [ -f "$W/isolinux/menu.cfg" ]; then
    chmod -R u+w "$W/isolinux"
    printf 'label reely\n\tmenu label ^%s\n\tmenu default\n\tkernel /install.amd/vmlinuz\n\tappend vga=788 initrd=/install.amd/initrd.gz %s --- quiet\n' \
        "$LABEL" "$BOOT" > "$W/isolinux/reely.cfg"
    awk '!done && /^include (gtk|txt)\.cfg/ { print "include reely.cfg"; done = 1 } { print }' \
        "$W/isolinux/menu.cfg" > "$W/isolinux/menu.new" && mv "$W/isolinux/menu.new" "$W/isolinux/menu.cfg"
    changed+=("$W/isolinux/reely.cfg:/isolinux/reely.cfg" "$W/isolinux/menu.cfg:/isolinux/menu.cfg")
    for f in gtk.cfg txt.cfg; do   # only one default entry: ours
        if [ -f "$W/isolinux/$f" ] && grep -q 'menu default' "$W/isolinux/$f"; then
            sed -i '/menu default/d' "$W/isolinux/$f"
            changed+=("$W/isolinux/$f:/isolinux/$f")
        fi
    done
else
    echo "   (no isolinux menu found: the stick boots in UEFI mode only)"
fi

# Keep the installer's own integrity check ("Check the CD for defects") valid.
sums_args=()
for sums in md5sum.txt sha256sum.txt; do
    xorriso -osirrox on -indev "$ISO" -extract "/$sums" "$W/$sums" >/dev/null 2>&1 || continue
    chmod u+w "$W/$sums"
    tool=${sums%.txt}
    for c in "${changed[@]}" "$W/reely/"*; do
        src=${c%%:*}; dst=${c#*:}
        [ "$dst" != "$c" ] || dst=/reely/${c##*/}
        grep -v "  \.$dst\$" "$W/$sums" > "$W/$sums.new" || true
        echo "$($tool < "$src" | cut -d' ' -f1)  .$dst" >> "$W/$sums.new"
        mv "$W/$sums.new" "$W/$sums"
    done
    sums_args+=(-map "$W/$sums" "/$sums")
done

# ---- Repack: same boot records (BIOS + UEFI, USB-bootable) ---------------------
echo ">> Image"
map_args=()
for c in "${changed[@]}"; do map_args+=(-map "${c%%:*}" "${c#*:}"); done
rm -f "$OUT"
xorriso -indev "$ISO" -outdev "$OUT" -boot_image any replay \
    -map "$W/reely" /reely "${map_args[@]}" "${sums_args[@]}" \
    >/dev/null 2>"$W/xorriso.log" \
    || { cat "$W/xorriso.log" >&2; die "xorriso failed"; }
size=$(du -h "$OUT" | cut -f1)
echo "   $OUT ($size)"
echo "   installs: user $USER_NAME${SSH_KEY:+ (+SSH key)}, host $HOST, $TZONE, $LOCALE, keyboard $KEYMAP," \
     "disk ${DISK:-auto}"

# ---- Write to a stick ---------------------------------------------------------
if [ -n "$WRITE" ]; then
    [ -b "$WRITE" ] || die "--write: $WRITE isn't a disk"
    [ "$(id -u)" = 0 ] || die "--write needs root: sudo $0 ..."
    [ "$(lsblk -dno TYPE "$WRITE")" = disk ] || die "--write: give the whole stick (/dev/sdX), not a partition"
    if lsblk -no MOUNTPOINT "$WRITE" | grep . >/dev/null; then
        die "$WRITE has mounted partitions; unmount them first"
    fi
    echo
    lsblk -o NAME,SIZE,MODEL,TRAN "$WRITE"
    read -r -p "Erase $WRITE and write the installer to it? Type yes: " answer
    [ "$answer" = yes ] || die "not written"
    dd if="$OUT" of="$WRITE" bs=4M status=progress conv=fsync
    sync
    echo "Written. Boot the box from it (on Beelink boxes F7 opens the boot menu)."
else
    echo
    echo "Write it to a USB stick (all data on the stick is lost):"
    echo "   sudo dd if=$OUT of=/dev/sdX bs=4M status=progress conv=fsync"
    echo "or use this script's --write /dev/sdX, or a tool like balenaEtcher."
fi
