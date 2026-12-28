#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The Retroid Pocket 5's part of ZyperOS's card script: sourced by launch.sh
# (sd/zyperos/launch.sh) before anything else, never run. mk/payload.sh puts
# it beside launch.sh as ZyperOS/device.sh.
#
# Its system (plastron's board/rp5) draws through KMS with Mesa's Freedreno.
# Its sound is the speakers' and its cable a computer's alone; what needs more
# is off.

export USERDATA_PATH=$SDCARD/.userdata/rp5
export SDL_VIDEODRIVER=kmsdrm SDL_RENDER_DRIVER=opengles2

HAS_PORTS=0        # port scripts are bash, and this image has none
HAS_PORTMASTER=0   # its files are not in its payload
HAS_PORTKEYS=0     # not in its payload (src/device/rp5_build.c)
HAS_PORT_STILL=0   # no ports, so no loading screen to hold
HAS_PORT_TURN=0
HAS_APPS=0         # no portkeys, so an app would have no MENU, no POWER and no way home
HAS_ZYHOME=1       # HOME and START held: zyhome knows its keys (src/device/rp5_input.h)
HAS_USBDRIVE=0     # the image has no usbdrive yet
HAS_OFF_PENDING=0  # no lastoff facts for its charger yet

# This boot's facts in its log: the model, the kernel's line, the memory, the
# kernel's lines on the display, the GPU, the card and the power chips, the
# input devices and the power supplies. In the background, so nothing waits.
WIFI_DOWN="the radio did not come up"

device_log() {
	{
		echo "rp5: model $(tr -d '\0' < /proc/device-tree/model 2> /dev/null)"
		echo "rp5: cmdline $(cat /proc/cmdline 2> /dev/null)"
		grep -E '^(MemTotal|MemAvailable):' /proc/meminfo 2> /dev/null | sed 's/^/rp5: /'
		dmesg 2> /dev/null | grep -iE 'panel|drm|msm|adreno|gmu|mmc[0-9]|pm8|firmware|ath11k|mhi|dwc3|typec|remoteproc|wsa|wcd|snd|asoc|q6' | sed 's/^/kernel: /'
		grep -E '^(N|H):' /proc/bus/input/devices 2> /dev/null | sed 's/^/rp5: input /'
		for f in /sys/class/power_supply/*/uevent; do
			sed "s|^|rp5: $(basename "$(dirname "$f")") |" "$f"
		done 2> /dev/null
	} >> "$LOG" 2>&1 &
}

# Wi-Fi at the start, when it was left on: its own chip, so nothing to wait
# for but the radio
device_radios() {
	[ "$WIFI" = 1 ] && wifi_on &
}
