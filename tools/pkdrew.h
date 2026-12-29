/* SPDX-License-Identifier: GPL-3.0-only */
/* Whether the port has drawn: a program of its own has a graphics device open
 * (/dev/dri's, or fb0 for one that writes the framebuffer itself), at two
 * looks PK_DREW_MS apart. The same on every handheld, one whose display is
 * DRM and one whose display is a framebuffer (the Brick's, where /dev/dri is
 * the GPU's). A program that only looks at the display as it starts closes it
 * within milliseconds.
 *
 * The log's line for it (PORTWHY_DRAWS, src/portwhy.h) is how the launcher
 * tells a port that gave up from one that was played and quit. Only /proc is
 * read, so nothing here is in the port's way, and no more once it has drawn.
 * The port's programs are the session its script leads (launch.sh's setsid). */
#ifndef ZYPEROS_PKDREW_H
#define ZYPEROS_PKDREW_H

#include <stdbool.h>

#define PK_DREW_MS     500
#define PK_DREW_ON_MS 2000       /* once it has drawn: whether that run is still on */
#define PK_DREW_PIDS    16

typedef struct {
	int  group;              /* the run looked at: its script's process, 0 none */
	bool drew;
	int  pid[PK_DREW_PIDS];  /* with a device open at the last look */
	int  n;
	long next;               /* the next look, ms */
} pk_drew;

/* A look is due, or `ms` until one is */
long pk_drew_wait(const pk_drew *d, long now);
/* A look at `now`, at the port whose script is process `group` (0: none runs
 * yet), under `proc`, which is "/proc". The program that draws, once for each
 * run; 0 before, after and for none. */
int pk_drew_look(pk_drew *d, const char *proc, int group, long now);
/* The run looked at has drawn and is still on, by `proc` alone: no group
 * need be found again */
bool pk_drew_on(const pk_drew *d, const char *proc);

#endif
