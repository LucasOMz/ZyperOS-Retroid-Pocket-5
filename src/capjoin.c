/* SPDX-License-Identifier: GPL-3.0-only */
/* See capjoin.h. */
#include "capjoin.h"

#include "app.h"
#include "capsay.h"
#include "capshare.h"
#include "platform.h"
#include "private.h"
#include "sysrec.h"

#include <stdio.h>

#define ASK_MS 250u
#define ASK_HELD_MS 20u         /* a page waits for one that took nobody in */
#define ASK_AGAIN_MS 2000u      /* one that hangs: each asking waits for it a moment */

static char   g_sock[108];
static bool   g_on;
static Uint32 g_asked;

/* True as it joined */
static bool look(void)
{
	const Uint32 now = plat_now_ms();
	const bool was = g_on, gave = private_gave_up();

	g_on = private_on();
	if (!gave && private_gave_up()) {
		if (sysrec_heard()) {
			fprintf(stderr, "sysrec: its capture hangs: it ends\n");
			sysrec_stop();
		}
		redraw_now();
		return false;
	}
	if (was && !g_on) redraw_now();         /* a frame that waited for an answer need not */
	if (was || g_on) return false;
	if (g_asked && now - g_asked < (private_gave_up() ? ASK_AGAIN_MS : private_held() ? ASK_HELD_MS : ASK_MS)) return false;
	g_asked = now ? now : 1;
	if (!g_sock[0]) {
		snprintf(g_sock, sizeof g_sock, "%s", plat_flag(CAP_SOCK));
		capsay_at(g_sock);
	}
	g_on = private_begin("launcher");
	return g_on;
}

void capjoin_poll(void)
{
	/* Its first frames are what tells the capture it may look */
	if (look()) redraw_now();
}

bool capjoin_behind(void)
{
	const bool joined = look();

	if (plat_resident_shown()) private_covered();
	if (g_on) private_away();
	return joined;
}
