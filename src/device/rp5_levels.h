/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RP5_LEVELS_H
#define ZYPEROS_RP5_LEVELS_H

/* The Retroid Pocket 5's levels (src/device/pixel2.c's RK_LEVELS_H).
 *
 * The volume: its system has no sound card yet (plastron's board/rp5
 * README.md), so there is no control to name and no window heard. GAIN_CTL is
 * empty, which no control is called, so nothing is written; the numbers keep
 * the arithmetic whole and are replaced when a unit has played. */
#include "../audioout.h"

#define SPK_ATT_TOP    0
#define SPK_ATT_BOTTOM 100
#define HP_ATT_TOP     0
#define HP_ATT_BOTTOM  100

#define GAIN_CTL      ""
#define GAIN_RAW_MAX  100
#define VOL_MAX       20     /* PLAT_VOL_MAX: 21 positions, 0..20 */

/* A USB-C DAC's software volume, as on the Pixel 2 (usbdac_levels.h) */
#include "usbdac_levels.h"

/* The panel's own brightness, 0 to 255 (max_brightness on a unit,
 * 2026-12-28), under the name its DSI host gives it */
#define BACKLIGHT       "/sys/class/backlight/ae94000.dsi.0/brightness"
#define BACKLIGHT_POWER "/sys/class/backlight/ae94000.dsi.0/bl_power"

static inline long px2_gain_raw(int v, int headphones)
{
	return v == 0 ? 0
	     : GAIN_RAW_MAX - aout_level_to_raw(v, VOL_MAX,
	                                        headphones ? HP_ATT_TOP : SPK_ATT_TOP,
	                                        headphones ? HP_ATT_BOTTOM : SPK_ATT_BOTTOM);
}

/* The brightness's rungs: the Smart Pro S's, equal ratios from 17 to 255, as
 * brightness is seen in ratios. An OLED may go lower than 17: where this one
 * is still readable is not measured. */
static const unsigned char bright_ladder[] __attribute__((unused)) = {
	17, 22, 28, 36, 46, 58, 74, 95, 122, 156, 199, 255
};
#define BRIGHT_MAX ((int)(sizeof bright_ladder / sizeof bright_ladder[0]) - 1)

#endif
