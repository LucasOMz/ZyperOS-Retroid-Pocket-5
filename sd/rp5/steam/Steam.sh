#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Steam, a console on the home (config/systems.cfg; run_port in
# sd/zyperos/launch.sh starts this, in a mount namespace of its own). Valve's own client for 64-bit ARM under
# gamescope, the way ROCKNIX runs it on this chip (its packages/emulators/
# standalone/steam, read 2026-12-28), but in a system of its own: Steam wants
# udev, PulseAudio, Xwayland and more that ZyperOS has not.
#
#   ZyperOS/steam/base.sqsh  that system, read-only (mk/build-steam-base.sh)
#   Steam/data.img     ext4, made here at the first start: the client, the
#                      games and their saves. The card is exFAT, which has no
#                      links and no owners, and Steam needs both
#   Steam/size-gb.txt  how big data.img is to be, 32 without it. Made bigger,
#                      the disk grows at the next start; it never shrinks
#   Steam/steam.log    the last start's log, and steam-before.log the one before
#
# Nothing of Valve's is in either as they come: the handheld downloads the
# client from Valve at the first start (steam-install, in the base).
OWN=/mnt/SDCARD/ZyperOS/steam
DIR=/mnt/SDCARD/Steam
ROOT=/tmp/steam
UI_PID=
trap '' PIPE

mkdir -p "$ROOT" "$DIR"
mount -t tmpfs -o mode=755 steam "$ROOT" || exit 1
[ ! -f "$DIR/steam.log" ] || mv "$DIR/steam.log" "$DIR/steam-before.log"
exec > "$DIR/steam.log" 2>&1
date

# The screen with a bar and a line, until its input ends (steamui.c)
ui_start() {
	[ -z "$UI_PID" ] || return
	mkfifo "$ROOT/ui" || return
	# opened for both ends, so that a screen that did not start holds nobody
	exec 5<> "$ROOT/ui"
	"$OWN/steamui" < "$ROOT/ui" 5>&- &
	UI_PID=$!
	exec 5> "$ROOT/ui"
	rm -f /tmp/steam/ui
}
say() {
	echo "steam: $1 $2"
	[ -z "$UI_PID" ] || echo "$1 $2" >&5
}
ui_end() {
	[ -n "$UI_PID" ] || return
	exec 5>&-
	wait "$UI_PID"
	UI_PID=
}
fail() {
	ui_start
	say ! "$1"
	ui_end
	exit 1
}

[ -f "$OWN/base.sqsh" ] || fail "ZyperOS/steam/base.sqsh is not on the card."
mkdir "$ROOT/base" "$ROOT/up" "$ROOT/work" "$ROOT/root"
mount -t squashfs -o ro,loop "$OWN/base.sqsh" "$ROOT/base" ||
	fail "ZyperOS/steam/base.sqsh does not open. Copy it to the card again."
mount -t overlay -o "lowerdir=$ROOT/base,upperdir=$ROOT/up,workdir=$ROOT/work" steam "$ROOT/root" ||
	fail "Steam's system could not be put together."
R=$ROOT/root
mount --rbind /dev "$R/dev"
mount -t proc proc "$R/proc"
mount --rbind /sys "$R/sys"
mount -t tmpfs -o mode=755 run "$R/run"
mount -t tmpfs -o mode=1777 tmp "$R/tmp"
# Where wpa_supplicant's socket is, for steam-net (the folder over it: the
# supplicant makes its own anew each time it starts)
mkdir "$R/run/zyperos"
mount --bind "$(readlink -f /var/run)" "$R/run/zyperos"
mkdir "$R/run/card"
mount --bind "$DIR" "$R/run/card"

# The games' disk, written whole as it is made: exFAT has no holes, and Linux
# fills a file with zeros up to wherever it is first written, which would stop
# a game's download for minutes at a time. One cut short goes on from there
mb() { stat -c %s "$1" 2> /dev/null | awk '{ n = int($1 / 1048576) } END { print n + 0 }'; }
fill() { # FILE MB TEXT
	local have free
	have=$(mb "$1")
	free=$(df -Pm "$DIR" | awk 'NR == 2 { print $4 }')
	[ $((free - ($2 - have))) -ge 2048 ] ||
		fail "The card has no room for the games' disk: $(($2 / 1024)) GB, and 2 GB left over."
	ui_start
	truncate -s "${have}M" "$1"
	while [ "$have" -lt "$2" ]; do
		say $((have * 100 / $2)) "$3: $((have / 1024)) of $(($2 / 1024)) GB"
		dd if=/dev/zero bs=1M count=256 >> "$1" 2> /dev/null || fail "The card stopped taking the games' disk."
		have=$((have + 256))
	done
	sync
}
gb=32
[ -f "$DIR/size-gb.txt" ] && gb=$(tr -cd 0-9 < "$DIR/size-gb.txt" | cut -c1-4)
gb=$((10#${gb:-32}))
[ "$gb" -ge 12 ] || gb=12
want=$((gb * 1024))
if [ ! -f "$DIR/data.img" ]; then
	fill "$DIR/data.new" "$want" "Making room for the games, once"
	# It is all zeros already: told so, ext4 does not write its tables again
	# in the background, a kernel line on the screen for each piece (exFAT
	# has no WRITE_ZEROES; seen on the unit, 2026-12-28)
	chroot "$R" mke2fs -q -F -t ext4 -m 0 -E assume_storage_prezeroed=1 -L steam /run/card/data.new ||
		fail "The games' disk could not be made."
	sync
	mv "$DIR/data.new" "$DIR/data.img" || fail "The games' disk could not be made."
fi
[ "$(mb "$DIR/data.img")" -ge "$want" ] || fill "$DIR/data.img" "$want" "More room for the games"
# The disk grows to its file where it is smaller, one cut short before that too.
# Only then: resize2fs wants a full check (-f) first of a disk that was in use,
# and refuses without it even with nothing to do
fsmb=$(chroot "$R" dumpe2fs -h /run/card/data.img 2> /dev/null |
	awk -F: '/^Block count/ { n = $2 } /^Block size/ { b = $2 } END { print int(n * b / 1048576) }')
grow=
[ "$fsmb" -ge "$(mb "$DIR/data.img")" ] || grow=1
chroot "$R" e2fsck ${grow:+-f} -p /run/card/data.img
[ $? -lt 4 ] || fail "Steam/data.img has errors that need a computer: e2fsck -f."
[ -z "$grow" ] || chroot "$R" resize2fs /run/card/data.img || fail "The games' disk could not grow."
mount -t ext4 -o loop,noatime "$DIR/data.img" "$R/home" ||
	fail "The games' disk (Steam/data.img) does not open."
umount "$R/run/card"

cat /etc/resolv.conf > "$R/etc/resolv.conf"
[ -e /etc/localtime ] && cat /etc/localtime > "$R/etc/localtime"
# The sound: ZyperOS's own mix, by its own files in their order, so that its
# volume, headphones and headset are the same here
cat /etc/asound.conf > "$R/etc/asound.conf"
IFS=:
for f in $ALSA_CONFIG_PATH; do
	[ "$f" != /usr/share/alsa/alsa.conf ] && [ -f "$f" ] && cat "$f" >> "$R/etc/asound.conf"
done
unset IFS ALSA_CONFIG_PATH LD_LIBRARY_PATH LD_PRELOAD

if [ ! -f "$R/home/steam/.installed" ]; then
	ui_start
	say 0 "Steam comes from Valve now, once"
	if ! chroot "$R" /usr/lib/zyperos-steam/steam-install >&5; then
		why=
		read -r why < "$R/run/steam-why"
		fail "${why:-Steam could not be installed.} Start it again to go on."
	fi
fi
[ -z "$UI_PID" ] || say 100 "Starting Steam"
ui_end

# The pad's line for SDL, PortMaster's (sd/rp5/portmaster.txt), and BACK, which
# no part of ZyperOS uses, as the Steam button: the handheld has none, and HOME
# is ZyperOS's menu
pad=$(sed -n 's/^PM_SDL_LINE="\(.*\)"$/\1/p' /mnt/SDCARD/ZyperOS/portmaster/device.txt)
[ -z "$pad" ] || export SDL_GAMECONTROLLERCONFIG="${pad}guide:b15,"

# Wine maps memory in many pieces (ROCKNIX's 50-max-map-count.conf)
read -r maps < /proc/sys/vm/max_map_count
echo 2147483642 > /proc/sys/vm/max_map_count

# The CPU as ROCKNIX runs its games (S01governor), for a card whose system still
# starts it on schedutil. launch.sh puts back what was there (cpu_back)
for g in /sys/devices/system/cpu/cpufreq/policy*/scaling_governor; do
	echo ondemand > "$g"
done
echo "steam: the CPU on $(cat /sys/devices/system/cpu/cpufreq/policy*/scaling_governor | tr '\n' ' ')"

# The base as the root itself and no chroot: Steam's containers (bubblewrap)
# make user namespaces, which the kernel refuses to a program in a chroot. And
# processes of its own, so that whatever a game leaves running ends with it
mkdir "$R/run/old" && cd "$R" && mount --make-rprivate / && pivot_root . run/old || exit 1
cd /
exec /usr/bin/unshare --pid --fork --kill-child --mount-proc \
	/usr/lib/zyperos-steam/steam-session "$maps" < /dev/null
