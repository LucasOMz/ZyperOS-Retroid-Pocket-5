/* SPDX-License-Identifier: GPL-3.0-only */
/* The Retroid Pocket 5 as a profile (src/device/profile.h): a Snapdragon 865
 * (SM8250, an Adreno 650) with a 5.5 in 1080x1920 OLED mounted turned, on
 * mainline Linux with ROCKNIX's patches for it (plastron's board/rp5).
 *
 * What it says is the first card's report from a unit (2026-12-28, that
 * board's README.md) unless a line says otherwise. A feature is on when
 * ZyperOS has what runs it on this board: Bluetooth and the motor
 * have no system part yet, so they are off. */
#include "profile.h"
#include "rp5_buttons.h"
#include "rp5_input.h"
#include "../sidelights.h"   /* LIGHTS_ALL */
#include "../i18n_ids.h"    /* S_LIGHTS_ZONE_LEFT ... */

/* Its fan, which the kernel runs by the big cores' sensor (the device tree's
 * sm8250-pwm-fan-cooling.dtsi, ROCKNIX's): where its six steps, 20% to 100%,
 * start. ROCKNIX's three profiles for this chip (its fancontrol: quiet,
 * moderate, which is the tree's own, and aggressive). */
static const int rp5_fan[DEV_FANS][DEV_FAN_STEPS] = {
	[DEV_FAN_QUIET]    = { 52000, 62000, 69000, 75000, 80000, 85000 },
	[DEV_FAN_BALANCED] = { 45000, 55000, 62000, 68000, 73000, 78000 },
	[DEV_FAN_STRONG]   = { 40000, 48000, 55000, 61000, 66000, 71000 },
};

/* LED Lights' zones: the ring of four round each stick, in the words of its
 * gauge's board file (board/rp5, etc/default/gauge) */
static const dev_light_zone rp5_lights[] = {
	{ "left",  S_LIGHTS_ZONE_LEFT },
	{ "right", S_LIGHTS_ZONE_RIGHT },
	{ NULL, 0 },
};

/* Its sensors, as sm8250.dtsi names their zones: a little core's, a big
 * one's, the biggest one's and the GPU's */
static const char *const rp5_zones[] = {
	"cpu0-thermal", "cpu4-top-thermal", "cpu7-top-thermal", "gpu-top-thermal", NULL
};

/* Its core options (src/device/rp5_coreopts.c), linked in its build alone */
extern const dev_default dev_coreopts_rp5[];

const device_profile device_profile_rp5 = {
	.id = "rp5",
	.name = "Retroid Pocket 5",
	.short_name = "Pocket 5",
	/* The kernel's patches and device tree (plastron/THIRD-PARTY.md) */
	.kernel = "ROCKNIX",
	.userdata = "rp5",
	.boot_label = "RP5BOOT",
	.screen = {
		/* The glass: 5.5 in at 16:9, Retroid's number. The panel
		 * driver's own millimetres (65 x 75) are not its shape */
		.panel_w = 1080, .panel_h = 1920, .turn = 270,
		.active_w_mm = 121.8f, .active_h_mm = 68.5f,
		.aspect_w = 16, .aspect_h = 9,
		.still = false,
	},
	/* No brightness keys: HOME, which is MENU here, with a volume key. L2 and
	 * R2 are plain buttons, so no chord shows the battery on the lights */
	.chords = {
		.bright = DEV_BRIGHT_MENU_VOL,
		.menu_on_release = true,
		.home_chord = true,
		.stick_dpad = true,
	},
	.input = RP5_INPUT,
	.buttons = rp5_buttons,
	.n_buttons = (int)(sizeof rp5_buttons / sizeof rp5_buttons[0]),
	/* No drawing of it yet */
	.model = NULL,
	.coreopts = dev_coreopts_rp5,
	/* Mesa's Freedreno, GLES on the Adreno */
	.gpu_shaders = true,
	.gpu_frames = true,
	/* Two speakers, not heard yet */
	.speaker_mono = false,
	.speaker_quiet = SPEAKER_QUIET_NOT_PROVEN,
	.card_slots = 1,
	/* The QCA6390, on PCIe. No hostapd in its image, so no hotspot */
	.wifi = DEV_WIFI_BUILTIN,
	/* The same chip's, on a serial port: plastron's board/rp5
	 * init.d/bluetooth */
	.bluetooth = true,
	.thermal_zones = rp5_zones,
	.fan = { "cluster1-thermal", rp5_fan },
	/* The sticks' rings, eight RGB LEDs */
	.side_lights = LIGHTS_ALL,
	.rgb_lights = true,
	.light_zones = rp5_lights,
	/* No Slow Down At row (throttle.tree_c 0): its trips are not read on a
	 * unit yet */
};
