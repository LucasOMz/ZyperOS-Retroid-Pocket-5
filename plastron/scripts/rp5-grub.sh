# The Retroid Pocket 5's GRUB for arm64 (GPL-3.0-or-later), Ubuntu's build of
# 2.12 by its sum, sourced by build-rp5-probe.sh and board/rp5/post-image.sh:
#
#   rp5_grub DL_DIR WORK_DIR OUT_EFI
#
# Needs wget, dpkg-deb and grub-mkimage (grub-common).
rp5_grub() {
	_g=grub-efi-arm64-bin_2.12-1ubuntu7_arm64.deb
	mkdir -p "$1" "$2"
	[ -f "$1/$_g" ] || {
		wget -q -O "$1/$_g.part" "https://ports.ubuntu.com/ubuntu-ports/pool/main/g/grub2-unsigned/$_g" || return 1
		mv "$1/$_g.part" "$1/$_g"
	}
	echo "162dfc0052711ed9a264293dca9730f60d7fec35b645d427ede06fc2f3aea7d7  $1/$_g" | sha256sum -c - > /dev/null || return 1
	dpkg-deb -x "$1/$_g" "$2/grub" || return 1
	grub-mkimage -O arm64-efi -d "$2/grub/usr/lib/grub/arm64-efi" -p /EFI/BOOT -o "$3" \
		part_gpt part_msdos fat normal configfile linux fdt gzio echo test all_video efi_gop
}
