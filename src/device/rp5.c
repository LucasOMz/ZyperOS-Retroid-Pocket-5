/* SPDX-License-Identifier: GPL-3.0-only */
/* The Retroid Pocket 5: the GKD Pixel 2's device file (src/device/pixel2.c),
 * whose KMS, GBM, EGL and evdev path runs on any mainline kernel with DRM,
 * here on the SM8250's display (msm) and Mesa's Freedreno, with what this
 * board has in its place:
 *
 * - its folder on the card, .userdata/rp5;
 * - its controls, its profile's table (src/device/rp5_input.h), VOL- on a
 *   node of its own (pm8941_resin) and L2 and R2 as axes;
 * - its panel, 1080x1920 and mounted turned, which pixel2.c turns the
 *   picture onto as it does on the Pixel 2: that way up is the one the first
 *   card was drawn and seen in, 2026-12-28;
 * - the backlight and the power supplies, by the names the first card's
 *   report read in sysfs;
 * - no jack read yet: the system has no sound card yet, so no node says it
 *   (plastron's board/rp5 README.md, "What is left").
 *
 * Not run on a Retroid Pocket 5 yet; the report is the first card's
 * (plastron/buildroot/board/rp5/probe). */
#define RK_ID            "rp5"
#define RK_LEVELS_H      "rp5_levels.h"
#define RK_JACK          0
#define RK_BATTERY       "/sys/class/power_supply/battery"
#define RK_CHARGER       "/sys/class/power_supply/pm8150b-charger"
#define RK_BACKLIGHT_DIR "/sys/class/backlight/ae94000.dsi.0"

#include "pixel2.c"
