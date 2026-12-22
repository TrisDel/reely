#!/usr/bin/env bash
# Makes a small stand-in for Debian 13's netinst ISO, laid out the same way
# (BIOS isolinux menu + UEFI grub, hybrid so it boots from USB), to test
# deploy/usb/build-usb.sh without downloading Debian. Its "installer" is a
# kernel with a tiny initramfs that prints the boot line and powers off.
#
#   tests/deploy/make_fake_netinst.sh OUT.iso
# Needs: xorriso, grub-mkstandalone (grub-efi-amd64-bin), mtools, isolinux,
# syslinux-common, busybox-static, a kernel in /boot.
set -euo pipefail
OUT=$1
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
R=$W/iso
mkdir -p "$R/.disk" "$R/install.amd/gtk" "$R/boot/grub" "$R/isolinux"
echo 'Debian GNU/Linux 13.1.0 "Trixie" - Official amd64 NETINST with firmware 20250906-10:22' > "$R/.disk/info"

# "Installer": prints the kernel command line on the serial port.
mkdir -p "$W/initrd/bin" "$W/initrd/proc" "$W/initrd/dev"
cp /bin/busybox "$W/initrd/bin/busybox"
cat > "$W/initrd/init" <<'I'
#!/bin/busybox sh
/bin/busybox mount -t proc proc /proc
/bin/busybox mount -t devtmpfs dev /dev
echo "REEL-TEST cmdline: $(/bin/busybox cat /proc/cmdline)" > /dev/ttyS0
/bin/busybox poweroff -f
I
chmod +x "$W/initrd/init"
(cd "$W/initrd" && find . | cpio -o -H newc 2>/dev/null | gzip -1) > "$R/install.amd/initrd.gz"
cp "$R/install.amd/initrd.gz" "$R/install.amd/gtk/initrd.gz"
for k in /boot/vmlinuz-*; do cp "$k" "$R/install.amd/vmlinuz"; break; done

# UEFI: Debian-style grub.cfg, loaded by an EFI grub from efi.img.
cat > "$R/boot/grub/grub.cfg" <<'G'
if [ x$feature_default_font_path = xy ] ; then
   font=unicode
else
   font=$prefix/font.pf2
fi
set theme=/boot/grub/theme/1
menuentry --hotkey=g 'Graphical install' {
    set background_color=black
    linux    /install.amd/vmlinuz vga=788 --- quiet
    initrd   /install.amd/gtk/initrd.gz
}
menuentry --hotkey=i 'Install' {
    set background_color=black
    linux    /install.amd/vmlinuz vga=788 --- quiet
    initrd   /install.amd/initrd.gz
}
submenu --hotkey=a 'Advanced options ...' {
    menuentry '... Expert install' {
        linux    /install.amd/vmlinuz priority=low vga=788 ---
        initrd   /install.amd/initrd.gz
    }
}
G
cat > "$W/early.cfg" <<'E'
search --file --set=root /.disk/info
set prefix=($root)/boot/grub
configfile $prefix/grub.cfg
E
grub-mkstandalone --format=x86_64-efi --output="$W/bootx64.efi" \
    --modules="part_gpt part_msdos iso9660 search configfile linux normal gzio echo" \
    "boot/grub/grub.cfg=$W/early.cfg" >/dev/null
dd if=/dev/zero of="$R/boot/grub/efi.img" bs=1M count=16 status=none
mformat -i "$R/boot/grub/efi.img" ::
mmd -i "$R/boot/grub/efi.img" ::/EFI ::/EFI/boot
mcopy -i "$R/boot/grub/efi.img" "$W/bootx64.efi" ::/EFI/boot/bootx64.efi

# BIOS: Debian-style isolinux menu.
cp /usr/lib/ISOLINUX/isolinux.bin "$R/isolinux/"
for m in ldlinux.c32 libcom32.c32 libutil.c32 vesamenu.c32; do
    cp "/usr/lib/syslinux/modules/bios/$m" "$R/isolinux/"
done
printf '# D-I config version 2.0\npath \ninclude menu.cfg\ndefault vesamenu.c32\nprompt 0\ntimeout 0\n' > "$R/isolinux/isolinux.cfg"
printf 'menu hshift 4\nmenu width 70\nmenu title Debian GNU/Linux installer menu (BIOS mode)\ninclude stdmenu.cfg\ninclude gtk.cfg\ninclude txt.cfg\n' > "$R/isolinux/menu.cfg"
printf 'menu background splash.png\n' > "$R/isolinux/stdmenu.cfg"
printf 'default installgui\nlabel installgui\n\tmenu label ^Graphical install\n\tmenu default\n\tkernel /install.amd/vmlinuz\n\tappend vga=788 initrd=/install.amd/gtk/initrd.gz --- quiet\n' > "$R/isolinux/gtk.cfg"
printf 'label install\n\tmenu label ^Install\n\tkernel /install.amd/vmlinuz\n\tappend vga=788 initrd=/install.amd/initrd.gz --- quiet\n' > "$R/isolinux/txt.cfg"

(cd "$R" && find . -type f ! -name md5sum.txt ! -path './isolinux/*' -print0 | sort -z | xargs -0 md5sum) > "$W/md5sum.txt"
mv "$W/md5sum.txt" "$R/md5sum.txt"

# Packed the way Debian packs its ISOs: hybrid, BIOS + UEFI.
xorriso -as mkisofs -r -V 'Debian 13.1.0 amd64 n' -J -joliet-long \
    -isohybrid-mbr /usr/lib/ISOLINUX/isohdpfx.bin \
    -b isolinux/isolinux.bin -c isolinux/boot.cat -boot-load-size 4 -boot-info-table -no-emul-boot \
    -eltorito-alt-boot -e boot/grub/efi.img -no-emul-boot -isohybrid-gpt-basdat \
    -o "$OUT" "$R" 2>/dev/null
echo "$OUT"
