#!/bin/sh
# Runs in the Debian installer before partitioning (partman/early_command):
# picks the disk to install on. With a disk given when the image was built,
# that one. Otherwise the only internal disk; with several, it asks.
# Never the USB stick the installer runs from, never any USB disk.
# shellcheck source=/dev/null
. "${REEL_CONFMODULE:-/usr/share/debconf/confmodule}"   # tests use a stand-in
SYS=${REEL_SYSFS:-/sys}

# The disk holding the installer: the parent of the partition on /cdrom
# (sdb1 -> sdb, mmcblk1p1 -> mmcblk1, nvme0n1p1 -> nvme0n1).
media_part=$(mount | sed -n 's|^/dev/\([^ ]*\) on /cdrom .*|\1|p' | head -n1)
media=$media_part
if [ -n "$media_part" ] && [ -e "$SYS/class/block/$media_part/partition" ]; then
    media=$(basename "$(readlink -f "$SYS/class/block/$media_part/..")")
fi

is_usb() { readlink -f "$SYS/block/$1" | grep -q '/usb'; }

if [ -n "$1" ]; then
    want=${1#/dev/}
    if [ "$want" != "$media" ] && ! is_usb "$want"; then
        db_set partman-auto/disk "$1"
        exit 0
    fi
    # Asked for the stick itself (device names differ between machines):
    # ignore that and look for the internal disk instead.
fi

choices=""
first=""
count=0
for b in "$SYS"/block/*; do
    n=${b##*/}
    case "$n" in
        loop*|ram*|sr*|fd*|zram*|md*|dm-*|mmcblk*boot*|mmcblk*rpmb) continue ;;
    esac
    [ "$n" = "$media" ] && continue
    is_usb "$n" && continue
    [ "$(cat "$b/removable" 2>/dev/null)" = 1 ] && continue
    sectors=$(cat "$b/size" 2>/dev/null || echo 0)
    gb=$((sectors / 2000000))              # 512-byte sectors -> GB
    [ "$gb" -ge 8 ] || continue            # too small to be the system disk
    model=$(cat "$b/device/model" 2>/dev/null | tr -s ' ,' ' ' | sed 's/ $//')
    [ -n "$model" ] || model=$(cat "$b/device/name" 2>/dev/null | tr -d ',')
    # No commas inside an entry: the installer splits choices on ", ".
    entry="/dev/$n ($gb GB${model:+ $model})"
    choices="${choices:+$choices, }$entry"
    [ -n "$first" ] || first="/dev/$n"
    count=$((count + 1))
done

if [ "$count" = 1 ]; then
    db_set partman-auto/disk "$first"
elif [ "$count" -gt 1 ]; then
    cat > /tmp/reely.templates <<T
Template: reely/disk
Type: select
Choices: \${choices}
Description: Install reely on which disk?
 Everything on the chosen disk will be erased.
T
    debconf-loadtemplate reely /tmp/reely.templates
    db_subst reely/disk choices "$choices"
    db_fset reely/disk seen false
    db_input critical reely/disk || true
    db_go
    db_get reely/disk
    case "$RET" in /dev/*) db_set partman-auto/disk "${RET%% *}" ;; esac
fi
# Nothing set: the installer's own disk question.
exit 0
