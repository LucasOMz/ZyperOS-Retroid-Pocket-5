/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_OUTPAD_H
#define ZYPEROS_OUTPAD_H

/* A pad or a keyboard plugged into the handheld, as the launcher's buttons.
 *
 * One table for every pad, by the kernel's codes, whose names say what a
 * button is whatever the maker's order (xpad, hid-playstation, hid-sony,
 * hid-nintendo): the handheld's own table (src/device/<id>_input.h) is for
 * its own keys and is not asked. A goes by the letter printed on it, as the
 * screens name it: BTN_SOUTH on an Xbox pad and a PlayStation's cross, and
 * BTN_EAST on Nintendo's, whose A is on the right. The left stick and the
 * hat are the d-pad; triggers that are only an axis are L2 and R2 past half
 * the way. A pad that sends joystick codes (BTN_TRIGGER on, a number and no
 * name) is not taken: nothing says which of its buttons is A.
 *
 * A keyboard is the buttons by the one map there is, src/device/keymap.h's
 * (tools/keymap-check.py holds the two together), but for POWER: nothing
 * plugged in turns the handheld off (src/device/evown.h). While the
 * on-screen keyboard takes its text (outpad_text) its letters, digits and
 * symbols are text by the US layout, as SDL reads them, and the keys left
 * are src/device/keytext.h's.
 *
 * Pure: no file and no Linux header. src/device/outdev.c reads the devices. */

#include <stdbool.h>
#include <stdint.h>

#include "inbutton.h"
#include "stickpad.h"
#include "kbtype.h"

/* A pad and a keyboard on a hub, each with more than one device of its own
 * (a keyboard's media keys, a pad's touchpad), fit */
#define OUTPAD_MAX 8

enum { OUTPAD_NONE, OUTPAD_PAD, OUTPAD_KEYS };

/* The axes of a pad that are read */
enum { OA_X, OA_Y, OA_Z, OA_RZ, OA_HAT_X, OA_HAT_Y, OUTPAD_AXES };

typedef struct {
	int      kind;                  /* OUTPAD_*, OUTPAD_NONE a free place */
	bool     nintendo;              /* A is BTN_EAST */
	bool     triggers;              /* L2 and R2 are axes alone */
	bool     dropped;               /* its queue ran over: nothing until its next report */
	struct { int value, min, max, flat; bool known; } axis[OUTPAD_AXES];
	stickpad stick;
	uint64_t keys, axes;            /* the buttons its keys hold, and its axes */
} outpad;

typedef struct {
	outpad   p[OUTPAD_MAX];
	uint64_t held;                  /* what all of them hold, as last said */
	bool     text, shift[2], caps;  /* outpad_text; the shifts held, Caps Lock */
	char     typed[64];             /* the text not taken yet, ended by a 0 */
	int      ntyped;
} outpads;

/* A button's edge, said when the first device takes it and when the last one
 * lets it go */
typedef void (*outpad_say)(void *ctx, in_button b, bool down);

/* What a device that sends the EV_KEY codes in `keys` (a bitmap of the
 * kernel's, `n` longs) is: OUTPAD_NONE for one with nothing to read */
int outpad_kind(const unsigned long *keys, int n);
/* The button `code` is on a device of `kind`, IN_NONE for none: POWER never */
in_button outpad_button(int kind, bool nintendo, int code);
/* The same for a keyboard whose text is taken */
in_button outpad_text_button(int code);
/* The character a key types, 0 for none: the US layout, printable ASCII */
char outpad_char(int code, bool shift, bool caps);

/* The keyboards type (platform.h's plat_text): on empties what was typed */
void outpad_text(outpads *o, bool on);
/* plat_text_take's */
int outpad_text_take(outpads *o, char *out, int cap);

/* A device taken: its place, -1 when none is free or it is nothing to read */
int outpad_add(outpads *o, const unsigned long *keys, int n, unsigned vendor);
/* An EV_ABS code's range and where it is (EVIOCGABS); one not read does
 * nothing. outpad_wants says which are */
bool outpad_wants(int code);
void outpad_axis(outpads *o, int i, int code, int value, int min, int max, int flat);
/* An event of device `i`, as the kernel gives it; the edges are said at each
 * key, and at a report's end for the axes. A queue that ran over
 * (SYN_DROPPED) lets go of all the device held. */
void outpad_event(outpads *o, int i, int type, int code, int value, outpad_say say, void *ctx);
/* Unplugged: all it held is let go, and its place is free */
void outpad_gone(outpads *o, int i, outpad_say say, void *ctx);
/* Everything held forgotten, no edge said: a flush (ie_forget) */
void outpad_forget(outpads *o);

#endif
