/* SPDX-License-Identifier: GPL-3.0-only */
#include "bt_screen.h"

#include "aout_route.h"
#include "bt.h"
#include "bt_menu.h"
#include "bt_run.h"
#include "btlook.h"
#include "design.h"
#include "menu.h"
#include "mp4c.h"
#include "panel.h"
#include "ui.h"
#include "uisound.h"
#include "zyperdraw.h"
#include "levels.h"

#include <SDL.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* Bluetooth: pair a headset, connect it, forget it.
 *
 * The three things this stack punishes you for getting wrong are all handled
 * in bt.c rather than here - the agent, judging by `info` instead of by the
 * return of `connect`, and where the bonds actually live. What is left here is
 * a list and four buttons.
 *
 * The list is refreshed on an INTERVAL, never per frame: every query is a fork
 * out of a 119 MB process, and this loop runs every frame. Same two seconds
 * the Wi-Fi row uses, for the same reason. And nothing here waits: the queries
 * are looked at as they end (btlook.h), and what a button starts is a job
 * (btjob.h) that goes on when the page is left.
 */
#define BT_VISIBLE 7
#define BT_SCAN_S  20

/* The question before a paired headset is forgotten: true for Forget */
static bool bt_forget_asked(app *a, const bt_device *d)
{
	char q[256];

	cq_text(CQ_BT_FORGET, q, sizeof q, d->name[0] ? d->name : d->mac);
	return confirm_ask(a, CQ_BT_FORGET, q);
}

void bt_screen(app *a)
{
	bt_ui u = { 0 };
	menu_row rows[BT_VISIBLE + 4];
	unsigned scan_until = 0, note_until = 0, look_seen = 0;
	long seen = bt_seen_now();
	int sel = 0;                  /* ROW space: 0 is the toggle, then devices */
	/* Whether the rows are what BlueZ said since the page opened and since the
	 * last job ended. Until then no button acts: "Connected" on a headset just
	 * let go would let it go again */
	bool sure = false;
	/* The answer that stood when the page first asked, which is from before it */
	unsigned stale = 0;
	bool met = false;
	bool done = false;
	int lv = panel_open();
	float k;

	while (!done && !want_quit && a->running) {
		unsigned now = plat_now_ms();
		const char *said;
		bt_turn_state turn;
		bool dev;
		int nrows, i;

		/* What a job does now, and how the last one ended (src/bt_run.h):
		 * the page draws on through all of it, and may be left */
		u.busy = bt_doing();
		if (u.busy) {
			u.note[0] = '\0';
			note_until = 0;
		} else if ((said = bt_ended(&seen))) {
			sure = false;
			snprintf(u.note, sizeof u.note, "%s", said);
			note_until = now + 4000;
		}
		turn = bt_turn_now(&said);
		if (turn == BT_TURN_FAILED && !u.busy) {
			/* The start at boot, or one that failed with no page open */
			if (said) snprintf(u.note, sizeof u.note, "%s", said);
			note_until = now + 4000;
			btjob_told();
		}
		if (turn == BT_TURN_UP || turn == BT_TURN_DOWN) {
			/* Nothing to list, and nobody asked: the stack is half up */
			u.state = BT_POWERED_OFF;
			u.n = 0;
			look_seen = 0;
			met = false;
		} else if (turn != BT_TURN_ON) {
			/* No adapter, whatever the last answer was */
			sure = true;
			u.state = BT_NO_ADAPTER;
			u.n = 0;
			look_seen = 0;
			met = false;
		} else {
			const bt_look *l = btlook_now(now, 2000, true);

			if (!met) stale = l->count;
			met = true;
			/* Before the page's own first answer: on, as the adapter is
			 * there, with the headsets MENU's row knew of */
			if (!l->count || !l->all) u.state = BT_READY;
			if (!l->count) u.n = 0;
			if (l->count && l->count != look_seen) {
				char at[BT_MAC_MAX] = "";

				if (sel > 0 && sel <= u.n)
					snprintf(at, sizeof at, "%s", u.dev[sel - 1].mac);
				look_seen = l->count;
				if (l->all) u.state = l->state;
				sure = l->all && l->count != stale;
				u.n = l->n;
				memcpy(u.dev, l->dev, sizeof u.dev);
				for (i = 0; i < u.n; i++) {
					bt_label(&u.dev[i], u.vals[i], sizeof u.vals[0]);
					/* An answer can come at any frame: the cursor stays
					 * on its headset, not on its row's number */
					if (at[0] && !strcasecmp(at, u.dev[i].mac)) sel = i + 1;
				}
			}
		}
		if (scan_until && now >= scan_until) scan_until = 0;
		/* A message says what just happened; it is not the state of anything,
		 * so it goes away on its own. "Forgotten" used to sit there until the
		 * screen was left and re-entered, which made it read as a condition
		 * rather than an event. */
		if (note_until && now >= note_until) { note_until = 0; u.note[0] = '\0'; }
		u.scanning = scan_until != 0;

		if (sel > u.n) sel = u.n;
		if (sel < 0) sel = 0;
		u.cursor = sel - 1;
		/* The window follows the cursor, so a long list scrolls a row at a
		 * time from either end. */
		if (u.cursor < u.top) u.top = u.cursor < 0 ? 0 : u.cursor;
		if (u.cursor >= u.top + BT_VISIBLE) u.top = u.cursor - BT_VISIBLE + 1;
		nrows = bt_menu_build(&u, rows, (int)(sizeof rows / sizeof rows[0]),
		                      BT_VISIBLE);

		plat_input_poll(&a->in);
		mp4_poll();                        /* see menu_run_body */
		aout_apply(false);
		if (a->in.quit_requested) { a->running = false; return; }
		if (a->in.pressed[IN_POWER] || idle_due(a)) { power_off(a); return; }
		if (menu_leaving(a)) done = true;
		if (a->in.pressed[IN_SELECT]) mp4_open(a, NULL, NULL);

		/* sel runs 0 to u.n: the devices, then the row after them */
		if (in_repeat(&a->in, IN_DOWN)) sel = list_step_heard(a, IN_DOWN, u.n + 1, sel);
		if (in_repeat(&a->in, IN_UP))   sel = list_step_heard(a, IN_UP, u.n + 1, sel);
		/* One job at a time: a press while one runs is refused, never kept
		 * for later */
		if (a->in.pressed[IN_Y])
			uisound_play(u.state == BT_READY && !u.busy && sure ? DS_SOUND_ACCEPT : DS_SOUND_DENY);
		if (a->in.pressed[IN_Y] && u.state == BT_READY && !u.busy && sure) {
			/* TWENTY seconds, not ten. Classic inquiry runs in cycles of
			 * about 10.24 s and a device answers probabilistically within
			 * one, so a single cycle misses devices that are plainly there:
			 * measured 2026-09-06 with an OpenRun Pro in pairing mode, ten
			 * seconds found nothing twice and twenty found it first try.
			 *
			 * It costs nothing to wait. The list refreshes every two seconds
			 * while the scan runs, so results appear as they arrive rather
			 * than at the end - a longer window only means it keeps
			 * filling. */
			bt_scan(BT_SCAN_S);
			scan_until = now + BT_SCAN_S * 1000;
			u.note[0] = '\0';
			note_until = 0;
		}

		dev = u.cursor >= 0 && u.cursor < u.n;
		if (a->in.pressed[IN_ACCEPT])
			uisound_play(u.busy || !sure ? DS_SOUND_DENY : DS_SOUND_ACCEPT);
		if (a->in.pressed[IN_ACCEPT] && !u.busy && sure) {
			if (!dev) {
				bt_turn(u.state != BT_READY);
			} else {
				const bt_device *d = &u.dev[u.cursor];

				btjob_start(d->connected ? BTJOB_DISCONNECT
				            : d->bonded  ? BTJOB_CONNECT : BTJOB_PAIR,
				            d->mac, P_ROOT, P_USERDATA);
			}
		}

		/* X forgets a paired headset, and only that, after asking as Wi-Fi's
		 * Forget asks (CQ_BT_FORGET; my call, 2026-11-23): it has to be
		 * paired again to be used */
		dev = dev && u.dev[u.cursor].bonded && !u.busy && sure;
		if (a->in.pressed[IN_X]) uisound_play(dev ? DS_SOUND_ACCEPT : DS_SOUND_DENY);
		if (a->in.pressed[IN_X] && dev && bt_forget_asked(a, &u.dev[u.cursor]))
			btjob_start(BTJOB_FORGET, u.dev[u.cursor].mac, P_ROOT, P_USERDATA);

		levels_keys(&a->in, BOOST_HIDE);

		if (!panel_frame(a, lv, &k)) continue;
		tick_tint(a);
		tick_theme(a);
		draw_shelf(a);
		ui_scrim_k(a->r, 0, k);
		menu_draw(a, "Bluetooth", rows, nrows,
		          u.cursor < 0 ? 0 : u.cursor - u.top + 1, menu_std_width(a),
		          MENU_ZYPEROS);
		plat_draw_osd(a->r);
		plat_present();
		ui_frame_rest(8);
	}
	panel_close(a, lv, false);

	/* On the way out, not while the list is up: `bluetoothctl devices` reads
	 * the same cache, so sweeping mid-screen would empty the list the player
	 * is looking at. Nor under a job, whose pair reads it too: the next way
	 * out does it then. */
	if (!bt_doing()) bt_sweep_cache(NULL);
}
