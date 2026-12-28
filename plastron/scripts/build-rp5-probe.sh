#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The Retroid Pocket 5's first card (board/rp5/probe): plastron's RP5 kernel
# with the probe as the whole initramfs, started by OpenABL from two Boot
# Loader Specification entries, one for each of the RP5's panels, or by
# Retroid's own boot loader through GRUB with the same two. Needs
# build-rp5-kernel.sh's output, an aarch64 compiler, genimage, mtools,
# dosfstools, wget, dpkg-deb and grub-mkimage (grub-common); no Buildroot and
# no Docker.
#
# Output in /work/rp5-probe: rp5-first-card.img.
set -eu
LC_ALL=C
export LC_ALL
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
PROBE=$(CDPATH= cd -- "$HERE/../buildroot/board/rp5/probe" && pwd)
if [ -d /work ] && [ -w /work ]; then BASE=/work; else BASE=${PLASTRON_BASE:-${TMPDIR:-/tmp}/plastron}; fi
KERNEL=${KERNEL_DIR:-$BASE/rp5-kernel}
OUT=${PROBE_DIR:-$BASE/rp5-probe}
CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}
export SOURCE_DATE_EPOCH=1791936000

. "$HERE/lock.sh"
mkdir -p "$OUT"
plastron_lock "$OUT"

FONT=$KERNEL/linux-7.2/lib/fonts/font_8x16.c
for f in "$KERNEL/Image" "$KERNEL/sm8250-retroidpocket-rp5.dtb" \
	"$KERNEL/sm8250-retroidpocket-rp5-visionox.dtb" "$FONT"; do
	[ -f "$f" ] || { echo "rp5-probe: missing $f: build-rp5-kernel.sh first" >&2; exit 1; }
done
rm -rf "$OUT/input" "$OUT/build" "$OUT/initramfs" "$OUT/tmp" "$OUT/root" "$OUT/rp5-first-card.img" "$OUT/boot.vfat"
mkdir -p "$OUT/input/dtbs" "$OUT/build" "$OUT/initramfs/dev" "$OUT/root"

# The kernel's own 8x16 font, its bytes alone
{
	echo 'static const unsigned char fontdata_8x16[4096] = {'
	sed -n '/fontdata_8x16 = {/,/^}/p' "$FONT" | grep -oE '^[[:space:]]*0x[0-9a-f]{2},'
	echo '};'
} > "$OUT/build/font_8x16.h"
[ "$(grep -c 0x "$OUT/build/font_8x16.h")" = 4096 ] || { echo "rp5-probe: $FONT is not laid out as expected" >&2; exit 1; }
"${CROSS_COMPILE}gcc" -static -O2 -Wall -Wextra -Werror -I"$OUT/build" -o "$OUT/initramfs/rdinit" "$PROBE/probe.c"
"${CROSS_COMPILE}strip" "$OUT/initramfs/rdinit"
find "$OUT/initramfs" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
(cd "$OUT/initramfs" && find . | sort | cpio -o -H newc --reproducible --quiet) |
	gzip -9 -n > "$OUT/input/initramfs.gz"

cp "$KERNEL/Image" "$OUT/input/"
cp "$KERNEL"/sm8250-retroidpocket-rp5*.dtb "$OUT/input/dtbs/"
cp -r "$PROBE/loader" "$PROBE/EFI" "$PROBE/rp5-probe.txt" "$PROBE/LEIAME.txt" "$OUT/input/"

. "$HERE/rp5-grub.sh"
rp5_grub "$OUT/dl" "$OUT/build" "$OUT/input/EFI/BOOT/BOOTAA64.EFI"

genimage --config "$PROBE/genimage.cfg" --rootpath "$OUT/root" --tmppath "$OUT/tmp" \
	--inputpath "$OUT/input" --outputpath "$OUT" > "$OUT/genimage.log" 2>&1 ||
	{ cat "$OUT/genimage.log" >&2; exit 1; }
rm -rf "$OUT/tmp"

# Every file an entry names is on the card: a name that is not is a menu
# entry that does nothing on the handheld
for e in "$PROBE"/loader/entries/*.conf; do
	for f in $(sed -nE 's/^(linux|initrd|devicetree)[[:space:]]+//p' "$e"); do
		mdir -i "$OUT/boot.vfat" "::$f" > /dev/null 2>&1 ||
			{ echo "rp5-probe: $(basename "$e") names $f, which the card has not" >&2; exit 1; }
	done
done
ls -l "$OUT/rp5-first-card.img"
