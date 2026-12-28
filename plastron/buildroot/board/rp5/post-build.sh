#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The Retroid Pocket 5's own part of the image, after the Pixel 2's
# post-build.sh (configs/rp5_defconfig): Bluetooth's, as the Brick's
# post-build.sh does it and says why. What it keeps is on the plastron-state
# partition, which init.d/bluetooth mounts at /var/lib/state; and that script
# alone starts bluetoothd and bluealsa.
set -eu
T=${1:?}
mkdir -p "$T/var/lib/state/bluetooth" "$T/var/lib/state/bluealsa"
for n in bluetooth bluealsa; do
	rm -rf "$T/var/lib/$n"
	ln -s state/$n "$T/var/lib/$n"
done
# And the system log, which BusyBox would start with the system, writing it
# to a file in memory
rm -f "$T"/etc/init.d/S*syslogd "$T"/etc/init.d/S*bluetoothd "$T"/etc/init.d/S*bluealsa* "$T"/etc/init.d/S*bluez*
for f in etc/init.d/bluetooth usr/libexec/bluetooth/bluetoothd usr/bin/bluetoothctl usr/bin/bluealsa \
	usr/bin/bluealsa-aplay usr/bin/hciconfig usr/bin/hcitool usr/bin/dbus-daemon \
	usr/lib/alsa-lib/libasound_module_pcm_bluealsa.so usr/lib/rp5/hci_uart.ko usr/lib/rp5/btqca.ko \
	usr/lib/rp5/bluetooth.ko usr/lib/rp5/rfcomm.ko lib/firmware/qca/htbtfw20.tlv lib/firmware/qca/htnv20.bin; do
	[ -s "$T/$f" ] || { echo "rp5 post-build: Bluetooth has no $f" >&2; exit 1; }
done
