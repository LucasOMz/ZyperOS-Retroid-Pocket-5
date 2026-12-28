/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RP5_INPUT_H
#define ZYPEROS_RP5_INPUT_H

/* The Retroid Pocket 5's controls as a unit sent them on 2026-12-28, each
 * asked for by the name printed on it by plastron's first card
 * (plastron/buildroot/board/rp5/probe; the whole report is in that board's
 * README.md):
 *
 * - "Retroid Pocket Gamepad" sends the four faces as printed (A on BTN_EAST,
 *   B on BTN_SOUTH, X on BTN_NORTH, Y on BTN_WEST, as the R36S), the d-pad
 *   as BTN_DPAD_*, L1, R1, SELECT, START, and the sticks' presses;
 * - HOME sends BTN_MODE and is MENU here, the handheld having no key of that
 *   name. BACK sends BTN_BACK (0x116), which no button here is yet;
 * - L2 and R2 send no key: they are ABS_HAT2X and ABS_HAT2Y, 0 to 1552, and
 *   rested at 14 and 16, so each is its button by its axis (dev_trigger);
 * - both sticks go -1408 to 1408, + right and down. They rested up to 82 off
 *   their middle, so twice that is dead;
 * - VOL+ is gpio-keys', VOL- pm8941_resin's and POWER pm8941_pwrkey's.
 */
#include "devinput.h"
#include "evcode.h"

static const dev_code RP5_KEYS[] = {
	{ EVC_BTN_DPAD_UP,    IN_UP },     { EVC_BTN_DPAD_DOWN,  IN_DOWN },
	{ EVC_BTN_DPAD_LEFT,  IN_LEFT },   { EVC_BTN_DPAD_RIGHT, IN_RIGHT },
	{ EVC_BTN_EAST,       IN_ACCEPT }, { EVC_BTN_SOUTH,      IN_BACK },
	{ EVC_BTN_NORTH,      IN_X },      { EVC_BTN_WEST,       IN_Y },
	{ EVC_BTN_TL,         IN_L1 },     { EVC_BTN_TR,         IN_R1 },
	{ EVC_BTN_SELECT,     IN_SELECT }, { EVC_BTN_START,      IN_START },
	{ EVC_BTN_MODE,       IN_MENU },
	{ EVC_BTN_THUMBL,     IN_L3 },     { EVC_BTN_THUMBR,     IN_R3 },
	{ EVC_KEY_VOLUMEUP,   IN_VOLUP },  { EVC_KEY_VOLUMEDOWN, IN_VOLDN },
	{ EVC_KEY_POWER,      IN_POWER },
};

#define RP5_INPUT { DEV_KEYS(RP5_KEYS), { \
	{ true, EVC_ABS_X,  EVC_ABS_Y,  IN_LEFT,    164 }, \
	{ true, EVC_ABS_RX, EVC_ABS_RY, IN_RS_LEFT, 164 } }, { \
	{ true, EVC_ABS_HAT2X, IN_L2 }, \
	{ true, EVC_ABS_HAT2Y, IN_R2 } } }
/* What Home reads on its image (tools/zyhome.c): its own pad's */
#define RP5_IMAGE_INPUT RP5_INPUT

#endif
