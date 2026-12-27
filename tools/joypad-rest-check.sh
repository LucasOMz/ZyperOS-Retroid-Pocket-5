#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# A stick's middle, by the joypad driver's own lines (plastron's kernel patch
# 9-px2-joypad-stick-rest): sticks at rest, held and let go, read by read.
set -eu
SRC=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
# shellcheck disable=SC2329 # the EXIT trap's
cleanup() {
	exit_rc=$?
	rm -rf "$T"
	# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap cleanup EXIT
P=${JOYPAD_REST_PATCH:-$SRC/plastron/buildroot/board/px2/patches/linux/9-px2-joypad-stick-rest.patch}
sed -n 's/^+//p' "$P" | awk '/^#define JOYPAD_ADC_MID/ { on = 1 } on; on && /^\tadcx->rested = near;/ { last = 1; next } last && /^}/ { exit }' > "$T/rest.h"
grep -q 'joypad_rest_open(struct bt_adc' "$T/rest.h" || { echo "joypad-rest-check: the patch has no joypad_rest_open"; exit 1; }
# The driver calls them where the check does: at the open, and at each poll before the middle is taken off
[ "$(grep -c '^+.*joypad_rest_open(&joypad->adcs\[nbtn\], &joypad->adcs\[nbtn + 1\]);' "$P")" = 1 ] &&
	[ "$(grep -A1 '^+.*joypad_rest(adcx, adcy, adcx->value, adcy->value);' "$P" | grep -c 'adcx->value - adcx->cal')" = 1 ] ||
	{ echo "joypad-rest-check: the driver does not call them"; exit 1; }
cat > "$T/t.c" <<'C'
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
struct bt_adc { int value, cal, scale, rest, rest_n; bool rested, found; };
#include "rest.h"
static struct bt_adc x, y;
static int bad;
static void fresh(void) { x = y = (struct bt_adc){ .scale = 2 }; }
static void open_at(int a, int b) { x.value = a * 2; y.value = b * 2; joypad_rest_open(&x, &y); }
/* n polls at a place, each read up to 3 off it, as the converter's are */
static void polls(int n, int a, int b)
{
	for (int i = 0; i < n; i++) joypad_rest(&x, &y, (a + i % 4 - 1) * 2, (b - i % 3 + 1) * 2);
}
static void is(const char *what, int a, int b)
{
	bool ok = abs(x.cal - a * 2) <= 6 && abs(y.cal - b * 2) <= 6;

	printf("  %s %s: the middle at %d %d\n", ok ? "ok  " : "FAIL", what, x.cal / 2, y.cal / 2);
	bad += !ok;
}
int main(void)
{
	fresh(); open_at(520, 470); is("at rest", 520, 470);
	polls(2000, 800, 500); is("then held for 20 s", 520, 470);
	fresh(); open_at(870, 780); is("held in a corner at the start", 512, 512);
	polls(300, 870, 780); is("held there for 3 s", 512, 512);
	polls(40, 520, 470); is("let go", 520, 470);
	polls(2000, 870, 780); is("held again for 20 s", 520, 470);
	fresh(); open_at(270, 512); is("held to one side at the start", 512, 512);
	for (int i = 0; i < 200; i++) polls(1, 270 + i, 512);
	is("moved slowly through the middle's place", 512, 512);
	polls(40, 450, 560); is("let go", 450, 560);
	fresh(); open_at(870, 780); polls(1100, 870, 780); is("a rest far out, 11 s still", 870, 780);
	open_at(871, 779); is("...opened again there", 870, 780);
	open_at(300, 512); is("...opened again, held the other way", 870, 780);
	polls(40, 520, 470); is("...and nearer after all", 520, 470);
	open_at(870, 780); is("opened again, held", 520, 470);
	open_at(500, 500); is("opened again, at rest", 500, 500);
	fresh(); open_at(0, 500); is("a read that failed", 512, 512);
	polls(40, 520, 470); is("...then at rest", 520, 470);
	return bad ? 1 : 0;
}
C
${HOSTCC:-cc} -O1 -Wall -Wextra -Werror -o "$T/t" "$T/t.c"
"$T/t"
echo "joypad-rest-check: a held stick is not its own middle"
DONE=1
