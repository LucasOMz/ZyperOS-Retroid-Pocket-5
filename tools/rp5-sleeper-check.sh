#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The Retroid Pocket 5's sleeper (board/rp5, usr/sbin/sleeper) and its lights
# (package/gauge with board/rp5's etc/default/gauge), run against stand-in
# files. Sleeper: a tap stops the program that plays, darkens the screen and
# the lights, takes the Wi-Fi out, writes "mem", and gives all of it back; the
# waking press asks for nothing; a computer on the cable keeps it awake; a
# kernel with no "mem" gets no FIFO. Gauge: each LED gets the setting's colour
# in its own multi_index order, and a zone turned off stays dark.
set -u
[ "$(uname -s)" = Linux ] || { echo "skipped: Linux only"; exit 0; }
# "read -t" is the image's BusyBox's, and bash's; not every sh's
SH=${SLEEPER_SH:-bash}
B=plastron/buildroot/board/rp5/rootfs-overlay
T=$(mktemp -d "${TMPDIR:-/tmp}/sleeper.XXXXXX")
bad=0 s= g= player=
trap 'kill $s $g $player 2> /dev/null; rm -rf --one-file-system "$T"' EXIT
ck() { if eval "$2"; then echo "  ok  $1"; else echo "  BAD $1"; bad=1; fi; }
until_() { for i in $(seq 60); do eval "$1" && return 0; sleep 0.1; done; return 1; }

R=$T/r
mkdir -p $R/run $R/dev $R/proc $R/var/run/wpa_supplicant $R/sys/power $R/sys/class/udc/a $R/sys/kernel/debug/qcom_stats \
	$R/sys/class/backlight/ae94000.dsi.0 $R/sys/class/power_supply/battery $R/mnt/SDCARD
LIGHT=$R/sys/class/backlight/ae94000.dsi.0/brightness
echo "freeze mem" > $R/sys/power/state; echo "s2idle [deep]" > $R/sys/power/mem_sleep
echo 77 > $LIGHT; echo 80 > $R/sys/class/power_supply/battery/capacity
echo 4000000 > $R/sys/class/power_supply/battery/voltage_now
echo "Count: 3" > $R/sys/kernel/debug/qcom_stats/cxsd; echo "not attached" > $R/sys/class/udc/a/state
: > $R/var/run/wpa_supplicant/wlan0; : > $R/dev/kmsg; mkfifo $R/run/gauge
sleep 300 & player=$!
mkdir -p $R/proc/$player/fd; ln -s /dev/snd/pcmC0D1p $R/proc/$player/fd/5
# The Wi-Fi's script stands in for the moment before the suspend: what is so then
cat > $T/wifi <<X
#!/bin/sh
echo "\$1 light=\$(cat $LIGHT) player=\$(sed 's/.*) //; s/ .*//' /proc/$player/stat)" >> $T/wifi.log
X
sed "s/wifi.log/bt.log/" $T/wifi > $T/bt
echo "rm -f $R/sys/class/bluetooth/hci0" >> $T/bt
mkdir -p $R/sys/class/bluetooth; : > $R/sys/class/bluetooth/hci0
chmod +x $T/wifi $T/bt
SLEEPER_ROOT=$R SLEEPER_WIFI=$T/wifi SLEEPER_BT=$T/bt $SH $B/usr/sbin/sleeper 2> $T/err & s=$!
until_ '[ -p $R/run/sleeper ]'
exec 7<> $R/run/gauge
echo sleep > $R/run/sleeper; sleep 0.8; echo sleep > $R/run/sleeper   # the tap, and the waking press
until_ 'grep -q start $T/wifi.log 2> /dev/null'; sleep 1
ck "before it slept the screen was dark and the player stopped" 'grep -qx "stop light=0 player=T" $T/wifi.log'
ck "Bluetooth went off too, and came back" 'grep -qx "stop light=0 player=T" $T/bt.log && grep -q "^start" $T/bt.log'
ck "it wrote mem" '[ "$(cat $R/sys/power/state)" = mem ]'
ck "after it the screen is as it was" '[ "$(cat $LIGHT)" = 77 ]'
ck "and the player goes on" '[ "$(sed "s/.*) //; s/ .*//" /proc/$player/stat)" = S ]'
ck "the lights went dark and came back" '[ "$(timeout 1 head -n 2 <&7 | tr "\n" ,)" = "dark on,dark off," ]'
ck "told before and after, with the battery and the deep counts" \
	'[ "$(grep -c "to sleep: battery 80%.*cxsd 3" $R/mnt/SDCARD/.userdata/rp5/logs/sleep.txt)" = 1 ] && grep -q "awake: battery 80%" $R/mnt/SDCARD/.userdata/rp5/logs/sleep.txt'
ck "the waking press put it to sleep no second time" '[ "$(grep -c stop $T/wifi.log)" = 1 ]'
sleep 2
echo configured > $R/sys/class/udc/a/state; echo sleep > $R/run/sleeper; sleep 0.7
ck "a computer on the cable keeps it awake" '[ "$(grep -c stop $T/wifi.log)" = 1 ] && grep -q "computer is on the cable" $R/dev/kmsg'
sleep 2
echo "not attached" > $R/sys/class/udc/a/state; echo sleep > $R/run/sleeper
ck "and the next tap without it sleeps" 'until_ "[ \"\$(grep -c stop $T/wifi.log)\" = 2 ]"'
ck "with Bluetooth off, its script is not asked" '[ "$(grep -c stop $T/bt.log)" = 1 ]'
kill $s; rm -f $R/run/sleeper; echo freeze > $R/sys/power/state
SLEEPER_ROOT=$R $SH $B/usr/sbin/sleeper 2>> $T/err & s=$!
sleep 0.5
ck "a kernel with no mem has no FIFO" '[ ! -e $R/run/sleeper ]'
ck "and nothing was said on standard error" '[ ! -s $T/err ]' || cat $T/err
[ -s $T/err ] && cat $T/err

# The lights
G=$T/g; mkdir -p $G/etc/default $G/run $G/mnt/SDCARD/.userdata/rp5 $G/dev $G/sys/class/power_supply/battery $G/sys/class/power_supply/pm8150b-charger
sed -e "s|=/sys/|=$G/sys/|" -e "s|=/mnt/|=$G/mnt/|" $B/etc/default/gauge > $G/etc/default/gauge
for l in l1 l2 l3 l4 r1 r2 r3 r4; do
	d=$G/sys/class/leds/rgb:$l; mkdir -p $d
	echo "blue green red" > $d/multi_index; echo 255 > $d/max_brightness; echo 0 > $d/brightness; : > $d/multi_intensity
done
echo 80 > $G/sys/class/power_supply/battery/capacity; echo Discharging > $G/sys/class/power_supply/battery/status
echo 0 > $G/sys/class/power_supply/pm8150b-charger/online
echo "auto rest=steady rgb=ff0000 glow=high unlit=right" > $G/mnt/SDCARD/.userdata/rp5/side-lights
SRC=plastron/buildroot/package/gauge/src
cc -Wall -Wextra -Werror -DGAUGE_CHECK -o $T/gauge $SRC/gauge.c $SRC/lights.c || exit 1
GAUGE_ROOT=$G $T/gauge & g=$!
val() { cat $G/sys/class/leds/rgb:$1/$2; }
until_ '[ "$(val l4 multi_intensity)" = "0 0 255" ]'
ck "the left ring is the setting's red, in its LEDs' own order" '[ "$(val l1 multi_intensity) $(val l4 multi_intensity)" = "0 0 255 0 0 255" ]'
ck "their own brightness at its top" '[ "$(val l1 brightness)" = 255 ]'
ck "the right ring, turned off, is dark" '[ "$(val r1 multi_intensity)" = "0 0 0" ]'
echo "dark on" > $G/run/gauge
ck "dark for sleep" 'until_ "[ \"\$(val l1 multi_intensity | cut -c1-5)\" = \"0 0 0\" ]"'
echo "dark off" > $G/run/gauge
ck "and back" 'until_ "[ \"\$(val l1 multi_intensity | cut -c1-7)\" = \"0 0 255\" ]"'
[ $bad = 0 ] && echo "rp5-sleeper: ok"
exit $bad
