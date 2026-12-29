#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The Retroid Pocket 5's card, sdcard.img in output-rp5/images: the kernel and
# device trees scripts/build-rp5-kernel.sh left in the volume, the initramfs
# whose one program is rootswitch, a loader's menu (loader/: OpenABL's entries,
# and GRUB's for Retroid's own U-Boot), laid out by genimage.cfg.
set -eu
BOARD_DIR=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
KERNEL=${RP5_KERNEL:-/work/rp5-kernel}
# Fixed dates, so the same files pack to the same bytes
export SOURCE_DATE_EPOCH=1791936000
fail() { echo "rp5 post-image: $*" >&2; exit 1; }

DTBS="sm8250-retroidpocket-rp5.dtb sm8250-retroidpocket-rp5-visionox.dtb"
for f in Image $DTBS; do
	[ -f "$KERNEL/$f" ] || fail "no $KERNEL/$f: scripts/build-rp5-kernel.sh first"
done

# The initramfs: rootswitch and the three folders it mounts, nothing else
[ -f "$BINARIES_DIR/rdinit" ] || fail "no rdinit: the initramfs's program (rootswitch) is not built"
D=$(mktemp -d)
mkdir -p "$D/dev" "$D/sys" "$D/root"
cp "$BINARIES_DIR/rdinit" "$D/rdinit"
find "$D" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
(cd "$D" && find . | LC_ALL=C sort | cpio -o -H newc --reproducible --quiet) |
	gzip -9 -n > "$BINARIES_DIR/initramfs.cpio.gz"
rm -r "$D"

rm -rf "$BINARIES_DIR/dtbs" "$BINARIES_DIR/loader" "$BINARIES_DIR/EFI"
mkdir -p "$BINARIES_DIR/dtbs"
cp "$KERNEL/Image" "$BINARIES_DIR/"
for f in $DTBS; do cp "$KERNEL/$f" "$BINARIES_DIR/dtbs/"; done
mkdir -p "$BINARIES_DIR/loader"
cp -r "$BOARD_DIR/loader/loader.conf" "$BOARD_DIR/loader/entries" "$BINARIES_DIR/loader/"
cp -r "$BOARD_DIR/loader/EFI" "$BINARIES_DIR/"
. "$BOARD_DIR/../../../scripts/rp5-grub.sh"
G=$(mktemp -d)
rp5_grub "$BR2_DL_DIR/rp5-grub" "$G" "$BINARIES_DIR/EFI/BOOT/BOOTAA64.EFI" || fail "GRUB was not made"
rm -r "$G"

# Bluetooth's state, empty, as the Brick's post-image.sh makes it: the same
# bytes every build
rm -f "$BINARIES_DIR/state.ext4"
dd if=/dev/zero of="$BINARIES_DIR/state.ext4" bs=1M count=0 seek=16 2> /dev/null
E2FSPROGS_FAKE_TIME=$SOURCE_DATE_EPOCH "$HOST_DIR/sbin/mkfs.ext4" -q -F -L plastron-state \
	-O ^64bit,^orphan_file -U 2d8f6a40-6c1e-4f5b-9e3a-706c61737465 \
	-E hash_seed=2d8f6a40-6c1e-4f5b-9e3a-706c61737465 "$BINARIES_DIR/state.ext4"

T=$(mktemp -d)
mkdir "$T/root"
rm -f "$BINARIES_DIR/boot.vfat" "$BINARIES_DIR/sdcard.img"
"$HOST_DIR/bin/genimage" --config "$BOARD_DIR/genimage.cfg" --rootpath "$T/root" --tmppath "$T/tmp" \
	--inputpath "$BINARIES_DIR" --outputpath "$BINARIES_DIR"
rm -r "$T"

# Every file an entry names is on the card, and both menus say one line
for f in $(sed -nE 's/^(linux|initrd|devicetree)[[:space:]]+//p' "$BOARD_DIR"/loader/entries/*.conf | sort -u) \
	/EFI/BOOT/BOOTAA64.EFI /EFI/BOOT/grub.cfg; do
	"$HOST_DIR/bin/mdir" -i "$BINARIES_DIR/boot.vfat" "::$f" > /dev/null 2>&1 || fail "the card has no $f"
done
for e in "$BOARD_DIR"/loader/entries/*.conf; do
	line=$(sed -n 's/^options *//p' "$e")
	grep -qxF "set zy_line=\"$line\"" "$BOARD_DIR/loader/EFI/BOOT/grub.cfg" ||
		fail "grub.cfg and $(basename "$e") start the kernel with other lines"
	grep -qF "$(sed -n 's/^devicetree *//p' "$e")" "$BOARD_DIR/loader/EFI/BOOT/grub.cfg" ||
		fail "grub.cfg does not start $(basename "$e")'s device tree"
done
