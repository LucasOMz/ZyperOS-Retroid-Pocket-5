#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The Retroid Pocket 5's kernel: kernel.org 7.2 with board/rp5/linux/patches
# (ROCKNIX's for the SM8250, in series' order), ROCKNIX's config with
# board/rp5/linux/rp5.fragment merged in, the two device trees in
# board/rp5/dts (one a panel) and the chip's firmware from linux-firmware,
# embedded: the drivers that ask for it are built in and probe before the
# card's root is mounted.
#
# Output in /work/rp5-kernel: Image, the device trees, linux.config,
# modules/, radio/ (Wi-Fi's part of modules/ and its firmware, for
# package/rp5-radio) and images/inputs.sum, the sum of what it was built from, which an
# image build compares (kernel-inputs.sh). The same script checks a config alone:
#
#   sh build-rp5-kernel.sh                    the kernel
#   sh build-rp5-kernel.sh --verify-config F  is every fragment line in F
#
# LINUX_TREE: a clean v7.2 source tree to copy in place of the tarball (git's
# tag v7.2), for a machine that cannot reach kernel.org. Its version is
# checked, its contents are not: a release is built from the tarball.
set -eu
LC_ALL=C
export LC_ALL

LINUX=linux-7.2
LINUX_SHA256=f9fef3d14c0df53819026f4be74459835c2a0b0dcbf5b5bbd9ea19f0829402b3
LINUX_URL=https://cdn.kernel.org/pub/linux/kernel/v7.x/$LINUX.tar.xz
# linux-firmware's own mirror, at one commit
FW_URL=https://gitlab.com/kernel-firmware/linux-firmware/-/raw/6569e83cfaab540272bc7ae4a28957a00e9f8d1a
BOARD=${BOARD:-$(CDPATH= cd -- "$(dirname "$0")/../buildroot/board/rp5" && pwd)}
FRAGMENT=$BOARD/linux/rp5.fragment
CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}

die() { echo "rp5-kernel: $*" >&2; exit 1; }

check_fragment() {
	_bad=0
	while IFS= read -r _line; do
		case $_line in
		CONFIG_*=*|"# CONFIG_"*" is not set") ;;
		*) continue ;;
		esac
		grep -qxF "$_line" "$1" && continue
		echo "rp5-kernel: '$_line' did not hold in $1" >&2
		_bad=1
	done < "$FRAGMENT"
	[ $_bad = 0 ]
}

case ${1:-} in
--verify-config)
	[ $# = 2 ] || die "usage: $0 [--verify-config CONFIG]"
	check_fragment "$2" || exit 1
	echo "rp5-kernel: $2 holds every line of $FRAGMENT"
	exit 0 ;;
"") ;;
*) die "usage: $0 [--verify-config CONFIG]" ;;
esac

HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
if [ -d /work ] && [ -w /work ]; then BASE=/work; else BASE=${PLASTRON_BASE:-${TMPDIR:-/tmp}/plastron}; fi
DIR=${KERNEL_DIR:-$BASE/rp5-kernel}
SRC=$DIR/$LINUX
OUT=$DIR/out
export KBUILD_BUILD_VERSION=1 KBUILD_BUILD_USER=plastron KBUILD_BUILD_HOST=plastron
export KBUILD_BUILD_TIMESTAMP="Sun Nov 29 00:00:00 UTC 2026"

. "$HERE/lock.sh"
mkdir -p "$DIR/dl"
plastron_lock "$DIR"
. "$HERE/fetch.sh"
# Taken before the first file is read, written beside the finished kernel
PLASTRON_BOARDS=$(CDPATH= cd -- "$HERE/../buildroot/board" && pwd)
. "$HERE/flavor.sh"
. "$HERE/kernel-inputs.sh"
INPUTS=$(kernel_inputs_sum "$(flavor_of_device rp5)")

# $1 the name in dl/, $2 its URL, $3 its sha256
fetch() {
	[ -f "$DIR/dl/$1" ] || plastron_fetch rp5-kernel "$DIR/dl/$1" "$2"
	echo "$3  $DIR/dl/$1" | sha256sum -c - > /dev/null 2>&1 || die "$DIR/dl/$1 is not $2 (sha256 $3)"
}

rm -rf "$SRC" "$OUT" "$DIR/modules"
rm -f "$DIR/Image" "$DIR"/*.dtb "$DIR/linux.config" "$DIR/images/inputs.sum"
mkdir -p "$SRC" "$OUT" "$DIR/images"
if [ -n "${LINUX_TREE:-}" ]; then
	[ "$(make -s -C "$LINUX_TREE" kernelversion)" = 7.2.0 ] || die "LINUX_TREE is not Linux 7.2"
	tar -C "$LINUX_TREE" --exclude=./.git -cf - . | tar -C "$SRC" -xf -
else
	fetch "$LINUX.tar.xz" "$LINUX_URL" "$LINUX_SHA256"
	tar -C "$SRC" --strip-components=1 -xJf "$DIR/dl/$LINUX.tar.xz"
fi
cd "$SRC"

# Each patch whole, or no kernel. patch and not git apply: ROCKNIX's build
# applies them with it, and some have lines moved since they were written.
while IFS= read -r p; do
	case $p in ''|'#'*) continue ;; esac
	patch -p1 -s -f --no-backup-if-mismatch < "$BOARD/linux/patches/$p" || die "$p does not apply to $LINUX"
done < "$BOARD/linux/patches/series"

# name in the kernel's firmware folder, path in linux-firmware, sha256. The
# slpi's is Thundercomm's RB5 one, as ROCKNIX's build takes it.
FW=
while read -r name path sum; do
	[ -n "$name" ] || continue
	fetch "$(echo "$path" | tr / _)" "$FW_URL/$path" "$sum"
	mkdir -p "$SRC/external-firmware/$(dirname "$name")"
	cp "$DIR/dl/$(echo "$path" | tr / _)" "$SRC/external-firmware/$name"
	FW="$FW${FW:+ }$name"
done <<'EOF'
qcom/a650_gmu.bin qcom/a650_gmu.bin df79fa8482fcc7587bb239b9c9e2b24bce4729893b990fe3f82b30da8175b01c
qcom/a650_sqe.fw qcom/a650_sqe.fw c863ceac3a823af215205d7803776bfdc68098c2c2a5d2fd05b4aa77cd336b4b
qcom/sm8250/a650_zap.mbn qcom/sm8250/a650_zap.mbn 0624d84e0ecc5e08dce55e33c4e0e34a4c1221bb8b9b2716c699a2cb79fe99de
qcom/sm8250/adsp.mbn qcom/sm8250/adsp.mbn 7fd1fa907d0cb44a87e7339ffa0ce279cf08d6a70f8e7cd199a3fcd10d000a38
qcom/sm8250/cdsp.mbn qcom/sm8250/cdsp.mbn 42b371d64e87b7c40775ed9474e5f4f1b5d84b3a6766ba1d74a5bcfa255016a1
qcom/sm8250/slpi.mbn qcom/sm8250/Thundercomm/RB5/slpi.mbn e5f3bb18c190d4037b1218cbb618a5e9dc3d9a92e8d40ab346d17b9ce9570499
EOF

D=arch/arm64/boot/dts/qcom
cp "$BOARD"/dts/*.dts "$BOARD"/dts/*.dtsi "$D/"
DTBS=
for f in "$BOARD"/dts/*.dts; do
	n=$(basename "$f" .dts).dtb
	echo "dtb-\$(CONFIG_ARCH_QCOM) += $n" >> "$D/Makefile"
	DTBS="$DTBS qcom/$n"
done

k() { make -s -C "$SRC" O="$OUT" ARCH=arm64 CROSS_COMPILE="$CROSS_COMPILE" -j"$JOBS" "$@"; }
cp "$BOARD/linux/rp5_defconfig" "$OUT/.config"
ARCH=arm64 scripts/kconfig/merge_config.sh -m -O "$OUT" "$OUT/.config" "$FRAGMENT" > /dev/null
scripts/config --file "$OUT/.config" --set-str EXTRA_FIRMWARE "$FW" \
	--set-str EXTRA_FIRMWARE_DIR "$SRC/external-firmware"
k olddefconfig
check_fragment "$OUT/.config" || exit 1

k Image modules $DTBS
k INSTALL_MOD_PATH="$DIR/modules" INSTALL_MOD_STRIP=1 modules_install
rm -f "$DIR"/modules/lib/modules/*/build
# package/rp5-radio's files: the Wi-Fi's and Bluetooth's modules and firmware
rm -rf "$DIR/radio"
mkdir -p "$DIR/radio"
for m in pci/pwrctrl/pci-pwrctrl-pwrseq net/wireless/ath/ath11k/ath11k net/wireless/ath/ath11k/ath11k_pci \
	bluetooth/btqca bluetooth/hci_uart; do
	cp "$DIR"/modules/lib/modules/*/kernel/drivers/$m.ko "$DIR/radio/"
done
for m in bluetooth rfcomm/rfcomm; do
	cp "$DIR"/modules/lib/modules/*/kernel/net/bluetooth/$m.ko "$DIR/radio/"
done
while read -r path sum; do
	fetch "$(echo "$path" | tr / _)" "$FW_URL/$path" "$sum"
	cp "$DIR/dl/$(echo "$path" | tr / _)" "$DIR/radio/$(basename "$path")"
done <<'EOF'
ath11k/QCA6390/hw2.0/amss.bin 8ab2a06422e3989012df423bb6a156fde2c3feb4cd5db4c5d3588f674dc872ff
ath11k/QCA6390/hw2.0/board-2.bin 4aa9f0fe15e9e2b6f9bb13b7187ed8ce035d9d46fb65fac5d5eba2c4e7edc091
ath11k/QCA6390/hw2.0/m3.bin 1921d25edb52f90a7a0acc7275861e14399f904d579aae9f7ab1c4d28533fad6
ath11k/QCA6390/hw2.0/Notice.txt 2facd28901420b9b58248ec3c17d4ea4693165b72f36106d5537ea4bb9380f1b
qca/htbtfw20.tlv 3fbe07f93d170b1483c1c7f71bdfd6c98862281bfc10898b8cd537b700f688ec
qca/htnv20.bin a4c0cbafc102998805679a2947aa82dd3b0abf1a1c0b372f1630b8ea327e2e8a
LICENSES/LICENSE.qcom be904cd28cb292b80cdb6cf412ab0d9159d431671e987ad433c1f62e0988a9bc
LICENSES/LICENSE.QualcommAtheros-ath10k 337a55102138d7baa143ee4a4c6c91693e0113fece35d380b2a12109e8c23b3f
EOF
cp "$OUT/arch/arm64/boot/Image" "$DIR/"
for d in $DTBS; do cp "$OUT/$D/${d#qcom/}" "$DIR/"; done
cp "$OUT/.config" "$DIR/linux.config"
echo "$INPUTS" > "$DIR/images/inputs.sum"
ls -l "$DIR"
