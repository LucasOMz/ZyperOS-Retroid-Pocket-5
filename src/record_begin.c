/* SPDX-License-Identifier: GPL-3.0-only */
/* A recording begun from the screen, with no hold. See src/record.h. */
#include "record.h"

#include "ctl_channel.h"
#include "panel.h"
#include "platform.h"
#include "sysrec_screen.h"

#include <stdio.h>

static bool g_waits;   /* for the paused game to go on */

bool record_can_here(void)
{
	if (g_port_menu) return false;
	return sysrec_can() || (g_ctl_game.paused && record_games_can());
}

bool record_begin(void)
{
	if (record_runs() || !record_can_here()) return false;
	if (!g_ctl_game.paused) {
		sysrec_held();
		return true;
	}
	/* Diatom's to begin, or to hand on where it is the whole screen that is
	 * recorded for this game ("recwhole", as after a hold) */
	g_waits = plat_resident_begins() && plat_resident_line("SETREC\tbegin=1");
	if (!g_waits) {
		fprintf(stderr, "record: this Diatom cannot begin one from the pause\n");
		record_say_failed();
	}
	return g_waits;
}

bool record_waits(void)
{
	const bool was = g_waits;

	g_waits = false;
	return was;
}
