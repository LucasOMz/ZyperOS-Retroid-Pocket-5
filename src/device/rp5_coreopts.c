/* SPDX-License-Identifier: GPL-3.0-only */
/* The Retroid Pocket 5's core options (src/device/profile.h, coreopts), given
 * at run time under the player's own rows (src/coreopts.h); the ones every
 * device takes are in src/coreopts.c.
 *
 * Vulkan, Mesa's Turnip on the Adreno 650, in every core that has a Vulkan
 * renderer, as its owner asked. Diatom shows them all (its src/vkhw.c), and a
 * game whose Vulkan start fails goes on with OpenGL ES (src/vkstart.h). None
 * was measured on a unit against OpenGL ES yet: a game that one draws better
 * or faster is the player's row in Core Settings. Nothing else is set here:
 * each core's own resolution and the rest of its defaults stand until one is
 * measured. */
#include "profile.h"

const dev_default dev_coreopts_rp5[] = {
	{ "coreopt.PSP.ppsspp_backend",          "vulkan" },
	{ "coreopt.PS2.armsx2_renderer",         "Vulkan" },
	{ "coreopt.GC.dolphin_renderer",         "Vulkan" },
	/* Flycast's: flycast2021, which is OpenGL ES alone, has no such option */
	{ "coreopt.DC.reicast_renderer",         "vulkan" },
	{ "coreopt.NAOMI.reicast_renderer",      "vulkan" },
	{ "coreopt.AW.reicast_renderer",         "vulkan" },
	{ "coreopt.PS1.swanstation_GPU_Renderer", "Vulkan" },
	/* paraLLEl-RDP. The core takes the RSP that goes with it by itself */
	{ "coreopt.N64.mupen64plus-rdp-plugin",  "parallel" },
	/* The DualShock turns analog on L3+R3, the two sticks' clicks together,
	 * which a game's own buttons do not press as they can L1+R1+SELECT, the
	 * core's default */
	{ "coreopt.PS1.pcsx_rearmed_analog_combo", "l3+r3" },
	{ NULL, NULL },
};
