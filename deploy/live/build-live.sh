#!/usr/bin/env bash
# Builds reely's live USB stick: a ready-made Debian 13 system with reely,
# that starts straight into reely from the stick. Nothing on the box is
# changed until you choose "Install reely on this box" (on the TV, or on the
# phone/laptop page), which copies the stick's system onto the box's disk in
# a few minutes, with everything you set up while trying it.
#
#   sudo deploy/live/build-live.sh [options]
#
#   --deb FILE        the reely package to put on it (from deploy/build-deb.sh);
#                     default: built here from this folder first
#   --timezone TZ     default: this computer's, else Europe/Amsterdam
#   --hostname NAME   default: reely (the box is reely.local on the network)
#   --mirror URL      Debian mirror, default http://deb.debian.org/debian
#   --out FILE        default: reely-live-VERSION.img
#   --write DEVICE    also write the image to this USB stick (asks first)
#   --tests           run reely's tests while building the package
#
# Runs on a Debian or Ubuntu PC as root, with internet (about 15 minutes,
# 6 GB free in /var/tmp). Needs: debootstrap squashfs-tools gdisk dosfstools mtools
#   sudo apt install debootstrap squashfs-tools gdisk dosfstools mtools debian-archive-keyring
#
# The stick: GPT with a BIOS boot partition and one FAT partition (label
# REELY) holding the boot loaders (UEFI, Secure Boot too, and BIOS) and the
# compressed system. On its first boot a third partition (reely-data) is
# made in the rest of the stick: everything changed while running from it
# (sign-ins, settings, Games) lives there.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)

DEB="" TZONE="" HOST=reely OUT="" WRITE="" TESTS=0
DISTRO=${REEL_LIVE_DISTRO:-debian}              # ubuntu: the test stand-in
SUITE=${REEL_LIVE_SUITE:-trixie}
MIRROR=${REEL_LIVE_MIRROR:-http://deb.debian.org/debian}
SECURITY=${REEL_LIVE_SECURITY:-http://deb.debian.org/debian-security}
# Behind a proxy: a script run as HOOK DIR setup after each system is made
# (apt proxy, its certificate...) and HOOK DIR cleanup before it's packed.
HOOK=${REEL_LIVE_CHROOT_HOOK:-}
WORK=${REEL_LIVE_WORK:-/var/tmp/reely-live}
CACHE=${REEL_LIVE_CACHE:-/var/cache/reely-live}

usage() { sed -n '2,29p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }
die() { echo "build-live: $*" >&2; exit 1; }
need() { [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"; }
step() { echo ">> $*"; }

while [ $# -gt 0 ]; do
    case "$1" in
        --deb) need "$@"; DEB=$(realpath "$2"); shift ;;
        --timezone) need "$@"; TZONE=$2; shift ;;
        --hostname) need "$@"; HOST=$2; shift ;;
        --mirror) need "$@"; MIRROR=$2; shift ;;
        --out) need "$@"; OUT=$2; shift ;;
        --write) need "$@"; WRITE=$2; shift ;;
        --tests) TESTS=1 ;;
        -h|--help) usage ;;
        *) echo "unknown option: $1" >&2; usage 1 ;;
    esac
    shift
done

[ "$(id -u)" = 0 ] || die "run as root: sudo $0 $*"
for tool in debootstrap mksquashfs sgdisk mkfs.vfat mcopy python3 chroot; do
    command -v "$tool" >/dev/null || die "needs $tool (sudo apt install debootstrap squashfs-tools gdisk dosfstools mtools)"
done
[[ "$HOST" =~ ^[a-zA-Z0-9][a-zA-Z0-9-]{0,62}$ ]] || die "--hostname: '$HOST' isn't a valid host name"
if [ -z "$TZONE" ]; then
    TZONE=$(timedatectl show -p Timezone --value 2>/dev/null || true)
    [ -n "$TZONE" ] && [ "$TZONE" != UTC ] || TZONE=Europe/Amsterdam
fi
[[ "$TZONE" =~ ^[A-Za-z_]+(/[A-Za-z_+-]+)*$ ]] || die "--timezone: like Europe/Amsterdam"
[ -z "$DEB" ] || [ -f "$DEB" ] || die "--deb: no such file: $DEB"
case "$DISTRO" in debian|ubuntu) ;; *) die "REEL_LIVE_DISTRO: debian or ubuntu" ;; esac

VERSION=$(sed -n 's/^project(reely VERSION \([0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt")
[ -n "$VERSION" ] || die "no version in $REPO/CMakeLists.txt"
OUT=${OUT:-reely-live-$VERSION.img}
OUT=$(realpath -m "$OUT")

if [ "$DISTRO" = debian ]; then
    KEYRING=/usr/share/keyrings/debian-archive-keyring.gpg
    [ -f "$KEYRING" ] || die "needs Debian's archive keyring (sudo apt install debian-archive-keyring)"
    COMPONENTS=main,contrib,non-free,non-free-firmware
    KERNEL=linux-image-amd64
    # Firmware for the graphics, sound, network and Wi-Fi of the boxes reely
    # runs on (Intel and AMD mini PCs, laptops), and CPU microcode.
    FIRMWARE="firmware-linux-free firmware-misc-nonfree firmware-intel-graphics firmware-amd-graphics
              firmware-realtek firmware-iwlwifi firmware-sof-signed intel-microcode amd64-microcode"
    VA="intel-media-va-driver-non-free i965-va-driver mesa-va-drivers vainfo"
    EXTRA="systemd-resolved"
else
    KEYRING=/usr/share/keyrings/ubuntu-archive-keyring.gpg
    COMPONENTS=main,restricted,universe,multiverse
    KERNEL=${REEL_LIVE_KERNEL:-linux-image-generic}
    FIRMWARE=${REEL_LIVE_FIRMWARE-linux-firmware}
    VA="intel-media-va-driver-non-free i965-va-driver mesa-va-drivers vainfo"
    EXTRA="systemd-resolved"
fi
KARGS=${KEYRING:+--keyring=$KEYRING}
[ -f "$KEYRING" ] || KARGS=

# What a reely box needs besides reely: booting from the stick (live-boot)
# and from a disk (GRUB for UEFI with Secure Boot, and BIOS), the network
# (DHCP, reely.local), SSH for the admin login, the installer's tools.
PACKAGES="$KERNEL systemd-sysv udev dbus kmod initramfs-tools live-boot plymouth plymouth-label
          libpam-systemd sudo openssh-server avahi-daemon libnss-mdns iproute2 iputils-ping ca-certificates wget
          locales tzdata less nano python3 rsync gdisk dosfstools e2fsprogs ucf
          grub-common grub2-common grub-efi-amd64-bin grub-pc-bin efibootmgr
          shim-signed grub-efi-amd64-signed $FIRMWARE $VA $EXTRA"
# Kept as files for the installer: the boot loader package of a disk install
# (one of the two, depending on how the box starts). Not installed here.
INSTALL_DEBS="grub-efi-amd64 grub-pc"

cleanup() {
    set +e
    for m in "$WORK/root/dev/pts" "$WORK/root/dev" "$WORK/root/proc" "$WORK/root/sys" \
             "$WORK/root/run" "$WORK/build/dev/pts" "$WORK/build/dev" "$WORK/build/proc" "$WORK/build/sys" \
             "$WORK/root/src" "$WORK/build/src" "$WORK/build/out"; do
        mountpoint -q "$m" 2>/dev/null && umount -l "$m"
    done
}
trap cleanup EXIT

mount_sys() { # chroot dir
    local d
    for d in proc sys dev dev/pts; do mkdir -p "$1/$d"; mountpoint -q "$1/$d" || mount --bind "/$d" "$1/$d"; done
}
in_root() { chroot "$WORK/root" env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin LC_ALL=C.UTF-8 HOME=/root \
    DEBIAN_FRONTEND=noninteractive "$@"; }
apt_root() { in_root apt-get -y -q -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold "$@"; }

rm -rf "$WORK/root"
mkdir -p "$WORK" "$CACHE"

# ---- reely's package ------------------------------------------------------
# Built in a Debian 13 system of its own (cached between builds), so the
# stick's system never gets compilers.
if [ -z "$DEB" ]; then
    step "reely $VERSION: building its package (the first time 10-20 minutes)"
    B=$WORK/build
    if [ ! -x "$B/usr/bin/apt-get" ] || [ "$(cat "$B/.suite" 2>/dev/null)" != "$DISTRO/$SUITE" ]; then
        rm -rf "$B"
        debootstrap --variant=minbase --components="$COMPONENTS" --include=ca-certificates $KARGS "$SUITE" "$B" "$MIRROR" \
            > "$WORK/debootstrap-build.log" 2>&1 || { tail -n 20 "$WORK/debootstrap-build.log"; die "debootstrap failed"; }
        echo "$DISTRO/$SUITE" > "$B/.suite"
        [ -z "$HOOK" ] || "$HOOK" "$B" setup
    fi
    cp /etc/resolv.conf "$B/etc/resolv.conf" 2>/dev/null || true
    mount_sys "$B"
    mkdir -p "$B/src" "$B/out"
    mount --bind "$REPO" "$B/src"
    rm -f "$B"/out/reely_*.deb
    chroot "$B" env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root REEL_TESTS=$TESTS \
        bash /src/deploy/deb/build-inside.sh > "$WORK/deb.log" 2>&1 \
        || { tail -n 40 "$WORK/deb.log"; die "building reely's package failed (log: $WORK/deb.log)"; }
    umount "$B/src"
    DEB=$(ls "$B"/out/reely_*.deb | tail -n 1)
    mkdir -p "$REPO/dist"
    cp "$DEB" "$REPO/dist/"
    echo "   $(basename "$DEB") (also in dist/, for updating installed boxes)"
fi

# ---- The system -----------------------------------------------------------
step "$DISTRO $SUITE base system"
debootstrap --variant=minbase --components="$COMPONENTS" --include=ca-certificates $KARGS \
    "$SUITE" "$WORK/root" "$MIRROR" > "$WORK/debootstrap.log" 2>&1 \
    || { tail -n 20 "$WORK/debootstrap.log"; die "debootstrap failed (log: $WORK/debootstrap.log)"; }
mount_sys "$WORK/root"
cp /etc/resolv.conf "$WORK/root/etc/resolv.conf" 2>/dev/null || true
[ -z "$HOOK" ] || "$HOOK" "$WORK/root" setup
if [ "$DISTRO" = debian ]; then
    rm -f "$WORK/root/etc/apt/sources.list"
    cat > "$WORK/root/etc/apt/sources.list.d/debian.sources" <<SOURCES
Types: deb
URIs: $MIRROR
Suites: $SUITE $SUITE-updates
Components: ${COMPONENTS//,/ }
Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg

Types: deb
URIs: $SECURITY
Suites: $SUITE-security
Components: ${COMPONENTS//,/ }
Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg
SOURCES
else
    echo "deb $MIRROR $SUITE-updates ${COMPONENTS//,/ }" >> "$WORK/root/etc/apt/sources.list"
fi
# No services start inside the build.
printf '#!/bin/sh\nexit 101\n' > "$WORK/root/usr/sbin/policy-rc.d"
chmod 0755 "$WORK/root/usr/sbin/policy-rc.d"
echo "$HOST" > "$WORK/root/etc/hostname"
printf '127.0.0.1\tlocalhost\n127.0.1.1\t%s\n::1\tlocalhost ip6-localhost ip6-loopback\n' "$HOST" > "$WORK/root/etc/hosts"
ln -sf "/usr/share/zoneinfo/$TZONE" "$WORK/root/etc/localtime"
echo "$TZONE" > "$WORK/root/etc/timezone"
# Secure Boot's packages ask nothing; the kernel's initramfs waits until the end.
echo 'grub-efi-amd64-signed grub2/update_nvram boolean false' | in_root debconf-set-selections 2>/dev/null || true

step "packages (kernel, firmware, video drivers, boot loaders)"
apt_root update > "$WORK/apt.log" 2>&1 || { tail -n 20 "$WORK/apt.log"; die "apt update failed"; }
# shellcheck disable=SC2086
apt_root install --no-install-recommends $PACKAGES >> "$WORK/apt.log" 2>&1 \
    || { tail -n 30 "$WORK/apt.log"; die "installing packages failed (log: $WORK/apt.log)"; }

# (systemd-resolved points resolv.conf at itself, which isn't running here.)
rm -f "$WORK/root/etc/resolv.conf"; cp /etc/resolv.conf "$WORK/root/etc/resolv.conf" 2>/dev/null || true

step "reely"
cp "$DEB" "$WORK/root/tmp/reely.deb"
apt_root install --no-install-recommends /tmp/reely.deb >> "$WORK/apt.log" 2>&1 \
    || { tail -n 30 "$WORK/apt.log"; die "installing reely failed (log: $WORK/apt.log)"; }
rm -f "$WORK/root/tmp/reely.deb"
# The package's setup ran (user, service, yt-dlp, Deno, boot picture). The
# stick's web login is the fixed default, reely / reely, so a phone can
# sign in straight away; change it on the page (an install keeps yours).
sed -i '/^\[web\]/,/^\[/{s/^password=.*/password=reely/}' "$WORK/root/home/reely/.config/reely/reely.conf"
grep -qx 'password=reely' "$WORK/root/home/reely/.config/reely/reely.conf" || die "couldn't set the web login"
[ -x "$WORK/root/usr/local/bin/deno" ] || echo "   ! no Deno yet: the box fetches it when online (sudo reely-setup)"

step "the stick's own parts (installer, first start, network)"
D=$HERE
install -D -m 0755 "$D/reely-install-helper" "$WORK/root/usr/libexec/reely/reely-install-helper"
install -D -m 0755 "$D/reely-live-start" "$WORK/root/usr/libexec/reely/reely-live-start"
for u in reely-install.service reely-install.path reely-live.service; do
    install -m 0644 "$D/$u" "$WORK/root/etc/systemd/system/$u"
done
install -D -m 0755 "$D/initramfs/hook" "$WORK/root/etc/initramfs-tools/hooks/reely-live"
install -D -m 0755 "$D/initramfs/premount" "$WORK/root/etc/initramfs-tools/scripts/init-premount/reely-live"
mkdir -p "$WORK/root/etc/network"   # live-boot writes its interfaces file there
install -d -m 0755 "$WORK/root/var/lib/reely-install"
install -d -m 0700 -o "$(in_root id -u reely)" -g "$(in_root id -g reely)" "$WORK/root/var/lib/reely-install/inbox"
# The network: any wired port by DHCP; the box answers to NAME.local.
install -D -m 0644 /dev/stdin "$WORK/root/etc/systemd/network/20-wired.network" <<'NETWORK'
# reely: every wired port, by DHCP.
[Match]
Type=ether

[Network]
DHCP=yes
MulticastDNS=no

[DHCPv4]
UseDomains=yes
NETWORK
# SSH keys are made on each box's first start, never shared between sticks.
rm -f "$WORK/root"/etc/ssh/ssh_host_*
install -D -m 0644 /dev/stdin "$WORK/root/etc/systemd/system/ssh.service.d/reely-keys.conf" <<'SSHKEYS'
[Service]
# The keys first, then sshd's own check of its settings (which fails without keys).
ExecStartPre=
ExecStartPre=/usr/bin/ssh-keygen -A
ExecStartPre=/usr/sbin/sshd -t
SSHKEYS
in_root systemctl enable systemd-networkd systemd-resolved avahi-daemon ssh reely-install.path reely-live.service >/dev/null 2>&1 \
    || die "couldn't enable the services"
in_root systemctl mask systemd-networkd-wait-online.service >/dev/null 2>&1 || true
# Root has no password; the admin login is made when installing.
in_root passwd -l root >/dev/null
echo "LANG=C.UTF-8" > "$WORK/root/etc/default/locale"
: > "$WORK/root/etc/machine-id"
rm -f "$WORK/root/var/lib/dbus/machine-id"
printf '# reely: the live system has no disks of its own.\n' > "$WORK/root/etc/fstab"

step "the installer's boot loader packages"
mkdir -p "$WORK/root/usr/share/reely/live/debs"
(cd "$WORK/root/usr/share/reely/live/debs" && chroot "$WORK/root" sh -c \
    "cd /usr/share/reely/live/debs && apt-get download $INSTALL_DEBS" >> "$WORK/apt.log" 2>&1) \
    || die "couldn't fetch $INSTALL_DEBS"
echo "$VERSION" > "$WORK/root/usr/share/reely/live/version"

# Name lookups on the box go through systemd-resolved (after the last download).
ln -sf /run/systemd/resolve/stub-resolv.conf "$WORK/root/etc/resolv.conf"

step "start-up files"
in_root update-initramfs -u -k all > "$WORK/initramfs.log" 2>&1 || { tail -n 20 "$WORK/initramfs.log"; die "update-initramfs failed"; }
in_root apt-get clean
[ -z "$HOOK" ] || "$HOOK" "$WORK/root" cleanup
rm -f "$WORK/root/usr/sbin/policy-rc.d"
rm -rf "$WORK/root"/var/lib/apt/lists/* "$WORK/root"/tmp/* "$WORK/root"/var/log/*.log "$WORK/root"/root/.cache
KVER=$(ls "$WORK/root/boot" | sed -n 's/^vmlinuz-//p' | sort -V | tail -n 1)
[ -n "$KVER" ] || die "no kernel in the system"

# ---- The stick's files ----------------------------------------------------
step "compressing the system"
S=$WORK/stick
rm -rf "$S"; mkdir -p "$S/live" "$S/boot/grub" "$S/EFI/BOOT" "$S/.disk"
cp "$WORK/root/boot/vmlinuz-$KVER" "$S/live/vmlinuz"
cp "$WORK/root/boot/initrd.img-$KVER" "$S/live/initrd.img"
for m in proc sys dev/pts dev; do umount "$WORK/root/$m"; done
mksquashfs "$WORK/root" "$S/live/filesystem.squashfs" -noappend -comp xz -Xbcj x86 -b 1M \
    -wildcards -e 'proc/*' 'sys/*' 'dev/*' 'run/*' 'tmp/*' -quiet > "$WORK/squashfs.log" 2>&1 \
    || { tail "$WORK/squashfs.log"; die "mksquashfs failed"; }
echo "reely $VERSION live ($DISTRO $SUITE) $(date -u +%Y-%m-%d)" > "$S/.disk/info"
echo "$VERSION" > "$S/live/reely-version"

# GRUB's menu: straight into reely, hidden (Esc while starting shows it).
GPU_ARGS="quiet splash loglevel=3 udev.log_level=3 rd.udev.log_level=3 vt.global_cursor_default=0 i915.fastboot=1"
LIVE_ARGS="boot=live live-media-path=/live noeject"
cat > "$S/boot/grub/grub.cfg" <<GRUBCFG
# reely $VERSION live stick
insmod part_gpt
insmod fat
insmod all_video
search --no-floppy --set=root --label REELY
set default=0
set timeout=1
set timeout_style=hidden
set gfxpayload=keep
if [ "\${grub_platform}" = efi ]; then set gfxmode=auto; fi

menuentry "reely" {
    linux /live/vmlinuz $LIVE_ARGS persistence persistence-label=reely-data $GPU_ARGS
    initrd /live/initrd.img
}
menuentry "reely (safe graphics)" {
    linux /live/vmlinuz $LIVE_ARGS persistence persistence-label=reely-data nomodeset loglevel=3
    initrd /live/initrd.img
}
menuentry "reely, forgetting this session's changes" {
    linux /live/vmlinuz $LIVE_ARGS reely.nodata $GPU_ARGS
    initrd /live/initrd.img
}
menuentry "reely, showing the start-up messages" {
    linux /live/vmlinuz $LIVE_ARGS persistence persistence-label=reely-data
    initrd /live/initrd.img
}
GRUBCFG
# UEFI: Secure Boot's shim, then the signed GRUB, which reads the small
# grub.cfg next to it (Debian's and Ubuntu's look in their own folder).
first() { local f; for f in "$@"; do [ -f "$f" ] && { echo "$f"; return 0; }; done; return 0; }
SHIM=$(first "$WORK"/root/usr/lib/shim/shimx64.efi.signed "$WORK"/root/usr/lib/shim/shimx64.efi.signed.latest)
GRUBEFI=$(first "$WORK"/root/usr/lib/grub/x86_64-efi-signed/grubx64.efi.signed)
MM=$(first "$WORK"/root/usr/lib/shim/mmx64.efi.signed "$WORK"/root/usr/lib/shim/mmx64.efi)
[ -n "$SHIM" ] && [ -n "$GRUBEFI" ] || die "no signed shim/GRUB in the system"
cp "$SHIM" "$S/EFI/BOOT/BOOTX64.EFI"
cp "$GRUBEFI" "$S/EFI/BOOT/grubx64.efi"
[ -z "$MM" ] || cp "$MM" "$S/EFI/BOOT/mmx64.efi"
for dir in BOOT debian ubuntu; do
    mkdir -p "$S/EFI/$dir"
    printf 'search --no-floppy --set=root --label REELY\nset prefix=($root)/boot/grub\nconfigfile $prefix/grub.cfg\n' \
        > "$S/EFI/$dir/grub.cfg"
done

# ---- The image ------------------------------------------------------------
# Put together from files, without mounting anything: the FAT partition is
# filled with mtools, GRUB's BIOS boot code is written into place directly.
step "image"
# BIOS: GRUB's core finds the stick by its label, then loads its modules
# and menu from it.
mkdir -p "$S/boot/grub/i386-pc"
cp "$WORK"/root/usr/lib/grub/i386-pc/*.mod "$WORK"/root/usr/lib/grub/i386-pc/*.lst "$S/boot/grub/i386-pc/"
printf 'search --no-floppy --set=root --label REELY\nset prefix=($root)/boot/grub\n' > "$WORK/root/tmp/early.cfg"
mount_sys "$WORK/root"
in_root grub-mkimage -O i386-pc -d /usr/lib/grub/i386-pc -c /tmp/early.cfg -p /boot/grub -o /tmp/core.img \
    biosdisk part_gpt part_msdos fat search search_label configfile normal > "$WORK/grub.log" 2>&1 \
    || { cat "$WORK/grub.log"; die "grub-mkimage (BIOS) failed"; }
for m in dev/pts dev proc sys; do umount "$WORK/root/$m"; done
cp "$WORK/root/tmp/core.img" "$WORK/core.img"
cp "$WORK/root/usr/lib/grub/i386-pc/boot.img" "$WORK/boot.img"
[ "$(stat -c %s "$WORK/core.img")" -lt $((1024 * 1024)) ] || die "GRUB's BIOS core is too big"

size_mb=$(( $(du -sm "$S" | cut -f1) * 105 / 100 + 64 ))
total_mb=$(( size_mb + 4 ))
rm -f "$WORK/fat.img"
mkfs.vfat -C -F 32 -n REELY "$WORK/fat.img" $(( size_mb * 1024 )) >/dev/null
for item in "$S"/* "$S"/.disk; do
    mcopy -s -Q -i "$WORK/fat.img" "$item" ::/ || die "couldn't fill the stick's partition (mtools)"
done
rm -f "$OUT"
truncate -s "${total_mb}M" "$OUT"
sgdisk -Z "$OUT" >/dev/null 2>&1 || true
sgdisk -n 1:1M:+1M -t 1:EF02 -c 1:bios \
       -n 2:2M:+"${size_mb}M" -t 2:EF00 -c 2:REELY "$OUT" >/dev/null \
    || die "couldn't partition the image"
dd if="$WORK/fat.img" of="$OUT" bs=1M seek=2 conv=notrunc status=none
python3 - "$OUT" "$WORK/boot.img" "$WORK/core.img" <<'PATCH' || die "couldn't write GRUB's BIOS boot code"
# What grub-bios-setup does: boot.img into the MBR (keeping the partition
# table), told where core.img starts; core.img into the BIOS boot partition
# (sector 2048), its first sector told where the rest of it is.
import struct, sys
image, boot, core = sys.argv[1], open(sys.argv[2], "rb").read(), bytearray(open(sys.argv[3], "rb").read())
CORE_LBA = 2048
sectors = (len(core) + 511) // 512
core += b"\0" * (sectors * 512 - len(core))
struct.pack_into("<QH", core, 512 - 12, CORE_LBA + 1, sectors - 1)    # diskboot's block list
with open(image, "r+b") as f:
    mbr = bytearray(f.read(512))
    new = bytearray(boot[:440]) + mbr[440:]
    struct.pack_into("<Q", new, 0x5C, CORE_LBA)                         # kernel sector
    new[0x64] = 0xFF                                                     # boot drive: as the BIOS says
    new[0x66:0x68] = b"\x90\x90"                                         # no floppy/drive check (USB)
    f.seek(0); f.write(new)
    f.seek(CORE_LBA * 512); f.write(core)
PATCH
sgdisk -v "$OUT" > "$WORK/sgdisk.log" 2>&1 || { cat "$WORK/sgdisk.log"; die "the image's partition table isn't right"; }
[ -n "${SUDO_UID:-}" ] && chown "$SUDO_UID:${SUDO_GID:-$SUDO_UID}" "$OUT"
echo "   $OUT ($(du -h "$OUT" | cut -f1)), reely $VERSION, kernel $KVER, $TZONE"

# ---- Write to a stick -----------------------------------------------------
if [ -n "$WRITE" ]; then
    [ -b "$WRITE" ] || die "--write: $WRITE isn't a disk"
    [ "$(lsblk -dno TYPE "$WRITE")" = disk ] || die "--write: give the whole stick (/dev/sdX), not a partition"
    if lsblk -no MOUNTPOINT "$WRITE" | grep . >/dev/null; then
        die "$WRITE has mounted partitions; unmount them first"
    fi
    echo
    lsblk -o NAME,SIZE,MODEL,TRAN "$WRITE"
    read -r -p "Erase $WRITE and write reely to it? Type yes: " answer
    [ "$answer" = yes ] || die "not written"
    dd if="$OUT" of="$WRITE" bs=4M status=progress conv=fsync
    sync
    echo "Written. Boot a box or PC from it (Beelink: F7 at power-on)."
else
    echo
    echo "Write it to a USB stick of 8 GB or more (all data on the stick is lost):"
    echo "   sudo dd if=$OUT of=/dev/sdX bs=4M status=progress conv=fsync"
    echo "or use this script's --write /dev/sdX, or balenaEtcher / Rufus (DD mode)."
fi
