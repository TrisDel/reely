#!/usr/bin/env bash
# shellcheck disable=SC2016,SC2119,SC2120 # stubs written literally; run() takes env only
# deploy/usb/choose-disk.sh against fake disks, with the installer's debconf
# replaced by a stand-in that logs what it's told (and answers questions).
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
FAILS=0
check() { if grep -qF -- "$2" "$T/log"; then echo "PASS: $3"; else echo "FAIL: $3"; sed 's/^/    /' "$T/log"; FAILS=$((FAILS + 1)); fi; }
absent() { if grep -qF -- "$2" "$T/log"; then echo "FAIL: $3"; FAILS=$((FAILS + 1)); else echo "PASS: $3"; fi; }

cat > "$T/confmodule" <<X
db_set() { echo "SET \$1=\$2" >> "$T/log"; }
db_subst() { echo "CHOICES \$3" >> "$T/log"; }
db_fset() { :; }
db_input() { echo "ASK \$2" >> "$T/log"; }
db_go() { :; }
db_get() { RET=\${ANSWER:-}; }
X
mkdir -p "$T/bin"
printf '#!/bin/sh\necho "/dev/${MEDIA:-sdb1} on /cdrom type iso9660 (ro)"\n' > "$T/bin/mount"
printf '#!/bin/sh\n:\n' > "$T/bin/debconf-loadtemplate"
chmod +x "$T/bin"/*

disk() { # name GB removable [model] [usb]
    # Like the kernel: /sys/block/X links into the device tree (via /usb for USB).
    local real=$T/sys/devices/pci0000:00/${5:+usb1/}$1
    mkdir -p "$real/device" "$T/sys/block" "$T/sys/class/block"
    ln -sfn "$real" "$T/sys/block/$1"
    local d=$real
    mkdir -p "$d/device"
    echo $(($2 * 2000000)) > "$d/size"; echo "$3" > "$d/removable"
    [ -z "${4:-}" ] || echo "$4" > "$d/device/model"
}
part() { # disk partition: /sys/class/block/<partition>/.. is the disk
    mkdir -p "$T/sys/block/$1/$2"; touch "$T/sys/block/$1/$2/partition"
    ln -sfn "$(readlink -f "$T/sys/block/$1")/$2" "$T/sys/class/block/$2"
}
run() { : > "$T/log"; env PATH="$T/bin:$PATH" REEL_CONFMODULE="$T/confmodule" REEL_SYSFS="$T/sys" "$@" \
        sh "$REPO/deploy/usb/choose-disk.sh" "${ARG:-}"; }

# GK41: eMMC (+ its boot areas), and the USB stick we booted from.
rm -rf "$T/sys"; disk mmcblk0 64 0; disk mmcblk0boot0 0 0; disk loop0 1 0; disk sdb 32 1 "SanDisk" usb; part sdb sdb1
run; check 1 "SET partman-auto/disk=/dev/mmcblk0" "one internal disk: used without asking"
absent 1 "ASK" "one internal disk: no question"

# Stick that doesn't say it's removable: still skipped (it's the boot medium).
rm -rf "$T/sys"; disk mmcblk0 64 0; disk sdb 32 0 "Ultra"; part sdb sdb1
run; check 1 "SET partman-auto/disk=/dev/mmcblk0" "boot stick skipped even if not 'removable'"

# Booted from an SD card (mmcblk1p1), plus a USB SSD that says it's fixed.
rm -rf "$T/sys"; disk mmcblk0 64 0; disk mmcblk1 32 0; part mmcblk1 mmcblk1p1; disk sdc 1000 0 "T7" usb
MEDIA=mmcblk1p1 run; check 1 "SET partman-auto/disk=/dev/mmcblk0" "SD-card stick and USB SSD both skipped"

# Only a USB disk besides the stick: never chosen; the installer asks itself.
rm -rf "$T/sys"; disk sdb 32 1 "" usb; part sdb sdb1; disk sdc 1000 0 "T7" usb
run; absent 1 "SET" "USB disks are never chosen"

# eMMC + SSD: asks, with sizes and names; the answer is used.
rm -rf "$T/sys"; disk mmcblk0 64 0; disk sda 500 0 "Samsung SSD 870"; disk sdb 32 1
ANSWER="/dev/sda (500 GB Samsung SSD 870)" run
check 1 "ASK reely/disk" "two disks: asks"
check 1 "CHOICES /dev/mmcblk0 (64 GB), /dev/sda (500 GB Samsung SSD 870)" "two disks: both offered, no commas inside an entry"
check 1 "SET partman-auto/disk=/dev/sda" "two disks: answer used"

# Chosen when building: no looking around.
rm -rf "$T/sys"; disk nvme0n1 500 0; disk mmcblk0 64 0; disk sdb 32 1 "" usb; part sdb sdb1
ARG=/dev/nvme0n1 run
check 1 "SET partman-auto/disk=/dev/nvme0n1" "--disk wins"
absent 1 "ASK" "--disk: no question"
# --disk naming the stick (it was sda on the build machine, sdb here...): ignored.
rm -rf "$T/sys"; disk mmcblk0 64 0; disk sda 32 1 "" usb; part sda sda1
MEDIA=sda1 ARG=/dev/sda run
check 1 "SET partman-auto/disk=/dev/mmcblk0" "--disk pointing at the stick is ignored"

echo
if [ "$FAILS" = 0 ]; then echo "All disk tests passed."; else echo "$FAILS disk test(s) failed."; exit 1; fi
