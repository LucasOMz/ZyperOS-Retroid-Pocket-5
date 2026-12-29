/* SPDX-License-Identifier: GPL-3.0-only */
/* Diatom's Retroid Pocket 5 port: the GKD Pixel 2's (port/pixel2.c), whose
 * KMS, GBM, EGL and GLES path it shares on the SM8250's msm and Mesa's
 * Freedreno, with its own controls (the launcher's table, ZyperOS's
 * src/device/rp5_input.h: L2 and R2 are axes, VOL- is on a node of its own),
 * no jack read, no DMC ceiling and its levels, the launcher's own
 * (src/device/rp5_levels.h), the same numbers on both sides. */
#define RK_PORT          "rp5"
#include "../../src/device/rp5_input.h"
#define RK_KEYS          RP5_KEYS
#define RK_STICKS        1
#define RK_STICK_DEAD    164
#define RK_TRIGGERS      { ABS_HAT2X, ABS_HAT2Y }
#define RK_DMC           0
#define RK_JACK          0

#define RK_LEVELS        1
#define SPK_ATT_TOP      0
#define SPK_ATT_BOTTOM   36
#define HP_ATT_TOP       0
#define HP_ATT_BOTTOM    36
#define RK_GAIN_CTL      "WSA_RX0 Digital Volume"
#define RK_GAIN_CTL2     "WSA_RX1 Digital Volume"
#define RK_GAIN_RAW_MAX  84
#define RK_BACKLIGHT     "/sys/class/backlight/ae94000.dsi.0/brightness"
#define RK_BRIGHT_LADDER { 17, 22, 28, 36, 46, 58, 74, 95, 122, 156, 199, 255 }

/* Its power levels (port/port_power.h): no ceiling at any of them yet, as
 * none of its clocks was measured with a game, so LIGHT and MEDIUM run as
 * FULL does. The fast clock holds the four big cores at their top beside the
 * little ones; the biggest core, policy 7, stays the governor's. */
#define RK_CPUFREQ2      "/sys/devices/system/cpu/cpu4/cpufreq/"
#define RK_POWER         { .n = 0 }

/* On-Screen Stats: a big core's zone and the GPU's, as sm8250.dtsi names
 * them, and the battery's */
#define RK_HUD_ZONE_A    "cpu7-top-thermal"
#define RK_HUD_ZONE_B    "gpu-top-thermal"
#define RK_HUD_BATTERY   "/sys/class/power_supply/battery/capacity"

/* Vulkan cores draw on Turnip, Mesa's for the Adreno, with none of the opt-ins
 * the Pixel 2's PanVK needs (its VK_GPU_ENV): Turnip loads by itself */
#define RK_VULKAN 1
#define VK_GPU_ENV NULL

#include "pixel2.c"
