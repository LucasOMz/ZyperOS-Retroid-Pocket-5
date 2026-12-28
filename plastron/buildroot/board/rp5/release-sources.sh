# SPDX-License-Identifier: GPL-3.0-or-later
# What a release's sources carry of this board that Buildroot's legal-info
# cannot: what is built outside it. Sourced by scripts/release.sh, with
# SOURCES (legal-info/sources), DEVICE, DEVICE_NAME and OUTPUT set. No release
# of the Retroid Pocket 5 was made yet, so this never ran.
#
# Its kernel is kernel.org's 7.2 with our copy of ROCKNIX's patches, config
# and device trees (scripts/build-rp5-kernel.sh), and the GRUB on its boot
# partition is made from Ubuntu's package (scripts/rp5-grub.sh)
KERNEL=$SOURCES/linux-rp5
mkdir -p "$KERNEL/plastron"
cp /work/rp5-kernel/dl/linux-7.2.tar.xz "$KERNEL/"
cp -R /src/buildroot/board/rp5/patches /src/buildroot/board/rp5/dts /src/buildroot/board/rp5/linux-rp5.config \
	/src/buildroot/board/rp5/linux-rp5.fragment "$KERNEL/plastron/"
cp /src/scripts/build-rp5-kernel.sh /src/scripts/rp5-grub.sh "$KERNEL/plastron/"
