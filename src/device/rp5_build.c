/* SPDX-License-Identifier: GPL-3.0-only */
/* The Retroid Pocket 5's build and card (src/device/build.h): a Snapdragon
 * 865 (one Cortex-A77 at its fastest, three more, four A55) on the aarch64
 * handhelds' A53 baseline, so it runs the shared cores. Its card is GPT, as
 * its boot loader starts a card by its EFI boot partition: RP5BOOT at 1, the
 * system's root at 2, Bluetooth's state at 3 and the games at 5, the Brick's
 * numbers (plastron's board/rp5/genimage.cfg). No second root (4) yet: its boot loader's way to a start's slot is not written
 * (that board's README.md), so its payload has no System Update either.
 *
 * Its helpers are Home (HOME and START held, tools/zyhome.c), portkeys on its
 * DRM display (tools/pkdev_rp5.c), PortMaster's files, for ports, and Bluetooth's two: a
 * headset's keys (tools/btplayer.c) and its sound (sd/zyperos/bt-alsa.sh). */
#include "build.h"

const dev_build device_build_rp5 = {
	.id = "rp5",
	.arch = "aarch64",
	.mcpu = "cortex-a53",
	.cpu = "cortex-a77",
	.backend = "rp5",
	.diatom_port = "rp5",
	.table = "gpt",
	.part_boot = 1,
	.part_root_a = 2,
	.part_games = 5,
	.helpers = DEV_HELPER_PORTKEYS | DEV_HELPER_ZYHOME | DEV_HELPER_PORTS |
	           DEV_HELPER_BTPLAYER | DEV_HELPER_BTALSA,
	.shaderdemo = "1920x1080",
};
