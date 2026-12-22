#!/usr/bin/env bash
# Boots an ISO as a USB stick in QEMU (uefi or bios), takes a screenshot of
# the boot menu, presses Enter and prints the kernel command line the fake
# installer reports.   tests/deploy/boot_iso.sh ISO uefi|bios SHOT.ppm
set -euo pipefail
ISO=$1 MODE=$2 SHOT=$3
W=$(mktemp -d)
trap 'kill "$QPID" 2>/dev/null || true; rm -rf "$W"' EXIT
fw=()
if [ "$MODE" = uefi ]; then
    cp /usr/share/OVMF/OVMF_VARS_4M.fd "$W/vars.fd"
    # shellcheck disable=SC2054 # commas are qemu syntax
    fw=(-drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd
        -drive if=pflash,format=raw,file="$W/vars.fd")
fi
accel=tcg; [ -w /dev/kvm ] && accel=kvm
qemu-system-x86_64 -machine q35,accel=$accel -m 1024 "${fw[@]}" \
    -drive if=none,id=stick,format=raw,readonly=on,file="$ISO" \
    -device qemu-xhci -device usb-storage,drive=stick,bootindex=0 \
    -display none -vga std -serial file:"$W/serial.log" \
    -monitor unix:"$W/mon",server,nowait &
QPID=$!
mon() { python3 - "$W/mon" "$1" <<'P'
import socket, sys, time
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); time.sleep(0.2)
s.sendall((sys.argv[2] + "\n").encode()); time.sleep(0.5); s.close()
P
}
sleep_until_menu=${MENU_WAIT:-25}
sleep "$sleep_until_menu"
mon "screendump $SHOT"
mon "sendkey ret"
for _ in $(seq 1 240); do
    grep -q "REEL-TEST" "$W/serial.log" 2>/dev/null && break
    kill -0 "$QPID" 2>/dev/null || break
    sleep 1
done
grep -a "REEL-TEST" "$W/serial.log" || { echo "no output from the fake installer"; exit 1; }
