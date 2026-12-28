/* SPDX-License-Identifier: GPL-3.0-only */
/* The Retroid Pocket 5's hardware as portkeys drives it (tools/pkdev.h): the
 * GKD Pixel 2's (tools/pkdev_pixel2.c), as the launcher's src/device/rp5.c is
 * pixel2.c with this board's parts said first:
 *
 * - its levels, src/device/rp5_levels.h's: the DSP's two speaker channels and
 *   the panel's own backlight;
 * - no jack read, as its RK_JACK 0: rp5-jack moves the sound and the level;
 * - its battery and charger, as its RK_BATTERY and RK_CHARGER.
 *
 * Its display is DRM's: the overlay goes on the CRTC's cursor window, or on an
 * overlay plane where that takes no picture this size (tools/portkeys.c). */
#define PKDEV_LEVELS_H   "device/rp5_levels.h"
#define PKDEV_JACK       0
#define PKDEV_BATTERY    "/sys/class/power_supply/battery"
#define PKDEV_CHARGER    "/sys/class/power_supply/pm8150b-charger"

#include "pkdev_pixel2.c"
