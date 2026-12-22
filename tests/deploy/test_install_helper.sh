#!/usr/bin/env bash
# Runs deploy/live/reely-install-helper (the live stick's installer) against
# a stand-in lsblk/findmnt describing a box: which disks it offers, how it
# describes them, which requests it refuses, and that it never installs on
# a disk it didn't offer or off the stick. Nothing on this machine changes
# (the real installing is tested by booting the stick in a virtual machine).
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../.." && pwd)
HELPER=$REPO/deploy/live/reely-install-helper
T=$(mktemp -d)
trap '[ -n "${KEEP:-}" ] && echo "kept $T" || rm -rf "$T"' EXIT
FAILS=0
pass() { echo "PASS: $*"; }
failt() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }
field() { python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get(sys.argv[2], ""))' "$T/state/status.json" "$1"; }
is() { local got; got=$(field "$1"); if [ "$got" = "$2" ]; then pass "$3"; else failt "$3 ($1 is '$got', not '$2')"; fi; }

mkdir -p "$T/bin" "$T/state/inbox" "$T/medium"
chmod 0755 "$T/state"
cat > "$T/bin/lsblk" <<'X'
#!/bin/sh
case "$*" in
*PKNAME*) echo sdb ;;
*-J*) cat <<'JSON'
{"blockdevices": [
 {"name":"nvme0n1","path":"/dev/nvme0n1","size":256060514304,"model":"Fast SSD","tran":"nvme","ro":false,"type":"disk","rota":false,
  "children":[{"name":"nvme0n1p1","fstype":"vfat","label":null,"partlabel":"EFI system partition"},
              {"name":"nvme0n1p3","fstype":"ntfs","label":"Windows","partlabel":"Basic data partition"}]},
 {"name":"mmcblk0","path":"/dev/mmcblk0","size":62537072640,"model":null,"tran":null,"ro":false,"type":"disk","rota":false},
 {"name":"mmcblk0boot0","path":"/dev/mmcblk0boot0","size":4194304,"model":null,"tran":null,"ro":true,"type":"disk"},
 {"name":"sda","path":"/dev/sda","size":1000204886016,"model":"Spinner","tran":"sata","ro":false,"type":"disk","rota":true,
  "children":[{"name":"sda1","fstype":"ext4","label":"reely-root","partlabel":"reely"}]},
 {"name":"sdb","path":"/dev/sdb","size":31029460992,"model":"Flash Drive","tran":"usb","ro":false,"type":"disk","rota":false,
  "children":[{"name":"sdb2","fstype":"vfat","label":"REELY"},{"name":"sdb3","fstype":"ext4","label":"reely-data"}]},
 {"name":"sdc","path":"/dev/sdc","size":4004511744,"model":"Tiny","tran":"usb","ro":false,"type":"disk","rota":false},
 {"name":"sr0","path":"/dev/sr0","size":1073741312,"type":"rom","ro":false},
 {"name":"loop0","path":"/dev/loop0","size":1500000000,"type":"loop","ro":true}
]}
JSON
;;
esac
X
printf '#!/bin/sh\necho /dev/sdb2\n' > "$T/bin/findmnt"
chmod +x "$T/bin/"*

run() { # request json -> runs the helper
    printf '%s' "$1" > "$T/state/inbox/request"
    env REEL_INSTALL_STATE="$T/state" REEL_LIVE_MEDIUM="${MEDIUM:-$T/medium}" REEL_LSBLK="$T/bin/lsblk" \
        REEL_FINDMNT="$T/bin/findmnt" REEL_INSTALL_TARGET="$T/target" python3 -I "$HELPER" > "$T/out" 2>&1 || true
}

# ---- The disks
run '{"id":"a1","action":"disks"}'
is state done "disks listed"
python3 - "$T/state/status.json" > "$T/disks" <<'X'
import json, sys
for d in json.load(open(sys.argv[1]))["disks"]:
    print(d["path"], "|", d["kind"], "|", d["sizeText"], "|", d["contents"])
X
grep -qx '/dev/nvme0n1 | NVMe SSD | 256 GB | Windows' "$T/disks" && pass "NVMe with Windows described" || failt "nvme: $(cat "$T/disks")"
grep -qx '/dev/mmcblk0 | Internal eMMC | 63 GB | empty' "$T/disks" && pass "empty eMMC described" || failt "emmc"
grep -qx '/dev/sda | Hard disk | 1 TB | reely' "$T/disks" && pass "hard disk with reely on it" || failt "sda"
grep -q '/dev/sdb' "$T/disks" && failt "the stick itself offered" || pass "the stick itself never offered"
grep -q '/dev/sdc' "$T/disks" && failt "a 4 GB disk offered" || pass "too small a disk not offered"
grep -qE 'boot0|sr0|loop0' "$T/disks" && failt "eMMC boot area, CD or loop offered" || pass "no eMMC boot areas, CDs or loops"
[ ! -e "$T/state/inbox/request" ] && pass "request taken" || failt "request left behind"
perm=$(stat -c %a "$T/state/status.json")
[ "$perm" = 644 ] && pass "status readable by reely" || failt "status mode $perm"

# ---- Requests it refuses (left as they were: status untouched)
cp "$T/state/status.json" "$T/before.json"
for bad in '{"id":"../x","action":"disks"}' '{"id":"b","action":"format"}' 'not json' \
           '{"id":"b","action":"install","disk":"/dev/../etc"}' \
           '{"id":"b","action":"install","disk":"/dev/sda","admin":{"name":"root","password":"secret1"}}' \
           '{"id":"b","action":"install","disk":"/dev/sda","admin":{"name":"me","password":"123"}}' \
           '{"id":"b","action":"install","disk":"/dev/sda","admin":{"name":"me"}}' \
           '{"id":"b","action":"install","disk":"/dev/sda","admin":{"name":"me","key":"rm -rf /"}}'; do
    run "$bad"
    if cmp -s "$T/before.json" "$T/state/status.json" && [ ! -e "$T/state/inbox/request" ]; then
        pass "refused: ${bad:0:60}"
    else
        failt "accepted: $bad"
    fi
done
ln -s /etc/passwd "$T/state/inbox/request"
env REEL_INSTALL_STATE="$T/state" REEL_LIVE_MEDIUM="$T/medium" REEL_LSBLK="$T/bin/lsblk" REEL_FINDMNT="$T/bin/findmnt" \
    python3 -I "$HELPER" >/dev/null 2>&1 || true
[ ! -L "$T/state/inbox/request" ] && cmp -s "$T/before.json" "$T/state/status.json" \
    && pass "a link as the request: removed, not followed" || failt "link request"

# ---- Never a disk it doesn't offer, never off the stick
run '{"id":"c1","action":"install","disk":"/dev/sdb"}'
is state failed "installing on the stick itself refused"
grep -q "can't be used" "$T/state/status.json" && pass "says why" || failt "no reason: $(cat "$T/state/status.json")"
run '{"id":"c2","action":"install","disk":"/dev/sdc"}'
is state failed "installing on a too small disk refused"
MEDIUM=$T/nothing run '{"id":"c3","action":"install","disk":"/dev/mmcblk0"}'
is state failed "installing refused when not running from the stick"
grep -q "isn't running from" "$T/state/status.json" && pass "says it's not the stick" || failt "unclear: $(cat "$T/state/status.json")"

# ---- A folder others can write to: refuses to run at all
chmod 0777 "$T/state"
run '{"id":"d1","action":"disks"}'
grep -q "only root can write" "$T/out" && pass "insecure state folder refused" || failt "ran with an insecure folder"
chmod 0755 "$T/state"

echo
[ "$FAILS" = 0 ] && echo "all passed" || { echo "$FAILS failed"; exit 1; }
