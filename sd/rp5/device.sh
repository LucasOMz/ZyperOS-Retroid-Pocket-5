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
# .asoundrc named as a top-level ALSA config file, as on the Brick
# (sd/brick/device.sh says why): without it a headset paired, or its bond read,
# after ZyperOS had started was `Unknown PCM` to it, and silent, until a port
# started ZyperOS again (a unit, 2026-12-28)
# Before it alsa.conf, beside this file: how far ahead a game's sound is held
export ALSA_CONFIG_PATH=/usr/share/alsa/alsa.conf:$ZYPEROS_DIR/alsa.conf:$USERDATA_PATH/.asoundrc

HAS_PORTS=1        # bash and the rest in its image (plastron's board/zyperos/ports.config)
HAS_PORTMASTER=1   # its files in this payload (ZyperOS/portmaster)
HAS_PORTKEYS=1     # portkeys in this payload: its hardware is tools/pkdev_rp5.c
HAS_PORT_STILL=0   # the image has no splash yet, which would hold the loading screen
HAS_PORT_TURN=1    # its 1080x1920 panel is mounted turned, as the Pixel 2's
HAS_APPS=0         # zyapp is not in its image, and its kernel was not asked
HAS_ZYHOME=1       # HOME and START held: zyhome knows its keys (src/device/rp5_input.h)
HAS_USBDRIVE=0     # the image has no usbdrive yet
HAS_OFF_PENDING=0  # no lastoff facts for its charger yet

# The equalizer over a port's sound runs into the speakers' dmix, the one
# every program mixes into (plastron's board/rp5 asound.conf)
EQ_SLAVE=mixed

# This boot's facts in its log: the model, the kernel's line, the memory, the
# kernel's lines on the display, the GPU, the card and the power chips, the
# input devices and the power supplies. In the background, so nothing waits.
WIFI_DOWN="the radio did not come up"

device_log() {
	{
		echo "rp5: model $(tr -d '\0' < /proc/device-tree/model 2> /dev/null)"
		echo "rp5: cmdline $(cat /proc/cmdline 2> /dev/null)"
		grep -E '^(MemTotal|MemAvailable):' /proc/meminfo 2> /dev/null | sed 's/^/rp5: /'
		dmesg 2> /dev/null | grep -iE 'panel|drm|msm|adreno|gmu|mmc[0-9]|pm8|firmware|bluetooth|ath11k|mhi|dwc3|typec|remoteproc|wsa|wcd|snd|asoc|q6' | sed 's/^/kernel: /'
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
	[ "$BLUETOOTH" = 1 ] && bt_on &
}

# Bluetooth, when it was left on, as on the Smart Pro S: the system's script,
# then the headsets' PCMs, whose bonds are on the state partition that script
# mounts, and the loop that keeps a headset connected
bt_on() {
	/etc/init.d/bluetooth start > /dev/null 2>&1 || {
		echo "bt: Bluetooth did not come up" >> "$LOG"
		return 1
	}
	command -v bt_write_asoundrc > /dev/null && bt_write_asoundrc
	sleep 3          # let both profiles register with BlueZ before any connect
	command -v bt_reconnect > /dev/null && bt_reconnect
}

# Tested first: `.` on a missing file ends the shell
[ -f "$ZYPEROS_DIR/bt-alsa.sh" ] && . "$ZYPEROS_DIR/bt-alsa.sh"

# Before the emulator's first sound: alsa-lib reads its config once
# (sd/brick/device.sh says more)
device_resident() {
	command -v bt_write_asoundrc > /dev/null && bt_write_asoundrc
}
