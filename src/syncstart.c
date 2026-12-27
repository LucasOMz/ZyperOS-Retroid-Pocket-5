/* SPDX-License-Identifier: GPL-3.0-only */
/* See syncstart.h. */
#include "syncstart.h"

#include <stdio.h>
#include <string.h>

#include "i18n.h"
#include "keyhints.h"
#include "loadstate.h"
#include "panel.h"
#include "platform.h"
#include "sync_screen.h"
#include "syncd.h"
#include "ui.h"
#include "uisound.h"
#include "wifi.h"
#include "wifinow.h"

/* The supplicant on its way back to a network after a drop (wifi_rejoining),
 * asked at most twice a second: each answer is three wpa_cli forks out of
 * the launcher */
static struct { bool asked, was; unsigned at; } g_rejoin;

static bool rejoin_now(void)
{
	const unsigned now = plat_now_ms();

	if (!g_rejoin.asked || now - g_rejoin.at >= 500) {
		g_rejoin.was = wifi_rejoining();
		g_rejoin.asked = true;
		g_rejoin.at = now;
	}
	return g_rejoin.was;
}

void sync_start_wait(app *a, const char *folder, const char *stem, const char *base, const char *bios, unsigned t0)
{
	const unsigned asked = wifi_now_ms();
	char from[SYNCD_NAME] = "", line[256];
	const key_hint hint = { "B", T(S_SYNC_HINT_PLAY_WITHOUT) };
	unsigned join_at = 0;
	bool gave_up = false, heard = false;
	int pct = -1;

	g_rejoin.asked = false;    /* the last start's answer is not this one's */
	/* A newer save on its way: the loading picture says from where, and B
	 * plays with the one this handheld has. The Wi-Fi joining after a wake
	 * is waited for the same way, and so is the supplicant on its way back
	 * after a drop, while its own state says it is (wifi_rejoining): a drop
	 * of a few seconds stops Syncthing, and a start in it would read
	 * nothing on its way and start the older save (an R36S, 2026-12-18:
	 * its link lost 4 s, a start in the middle, the Pixel 2's newer save
	 * already announced). How Wi-Fi is by an answer to a question of this
	 * start's: the shelf's can be from two seconds ago, before the drop. A
	 * join that does not come is given up after 20 s (wifi_join_waits), or
	 * every start would wait there until B. */
	for (;;) {
		bool joining = false, known = true;
		int coming;

		sync_tick(a, false);
		/* Not by the way out as sync_tick has it (net_internet), which
		 * can be from before the drop too */
		if (plat_has_wifi() && !gave_up) joining = wifi_coming(asked, net_beside_wifi(), rejoin_now, &known);
		coming = known ? 0 : -1;
		/* The answer takes a few ms; past that it is said as a join is */
		if (!known) joining = plat_now_ms() - t0 >= 300;
		/* The wait for the first answer was no join, if that is what it says */
		if (known && !heard) {
			heard = true;
			if (!joining) join_at = 0;
		}
		if (joining && !wifi_join_waits(&join_at, joining, plat_now_ms())) {
			fprintf(stderr, "sync: Wi-Fi did not join: the start goes on without it\n");
			gave_up = true;
			continue;
		}
		if (known && !joining) coming = syncd_fetching(folder, stem, base, bios, from, sizeof from, &pct);
		if (!joining && !coming) break;
		plat_input_poll(&a->in);
		if (a->in.pressed[IN_BACK] || want_quit) {
			uisound_play(DS_SOUND_ACCEPT);
			plat_input_flush();
			memset(&a->in, 0, sizeof a->in);
			break;
		}
		/* Asked of Sync's thread, or of Wi-Fi, and not answered yet: a
		 * few ms, the shelf as it is, the keys read */
		if (!joining && coming < 0) {
			ui_frame_rest(16);
			continue;
		}
		if (joining) snprintf(line, sizeof line, "%s", T(S_SYNC_LOADING_WIFI));
		else if (coming == 2) snprintf(line, sizeof line, T(S_SYNC_LOADING_CHECKING), from);
		else if (coming == 3) snprintf(line, sizeof line, T(S_SYNC_LOADING_BIOS), from);
		else snprintf(line, sizeof line, T(S_SYNC_LOADING_GETTING), from);
		loadstate_draw_waiting(a, line, pct >= 0 ? (float)pct / 100.0f : -1.0f,
		                       keyhints_legend(&hint, 1), plat_now_ms() - t0);
		plat_present();
		ui_frame_rest(16);
	}
}
