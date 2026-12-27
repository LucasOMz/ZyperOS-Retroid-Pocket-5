/* SPDX-License-Identifier: GPL-3.0-only */
/* What must never be in a recording of the system (src/private.h) */
#include "private.h"
#include "capsay.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* In front of a private name: a byte no text has and no font is asked for */
#define TAG '\x02'

/* The names tagged, each kept once and the oldest given up last: a screen
 * keeps its rows' texts from one pass to the next, never this many */
#define NAMES    160
#define NAME_LEN 160

/* Frames without a mark on the panel before the capture may look again. A
 * frame leaves the panel when the next one lands, but one frame can still
 * wait behind the one that is landing (SDL's turned panel keeps three
 * buffers, and so does the A133's framebuffer): by the third, none is left. */
#define FRAMES 3
#define LAND_MS 50              /* three refreshes at 60 Hz: past it, not counted */

static bool     g_mark;         /* the frame being drawn */
static bool     g_last;         /* the frame presented last */
static bool     g_clear;        /* the capture was told it may look */
static bool     g_waits;        /* told to hide, and has not answered */
static bool     g_shut;         /* one is there and did not take this program in */
static long     g_since;        /* ...and a frame waits for it since then, 0 for none */
static bool     g_gave;         /* it kept one waiting too long, and was let go of */
static bool     g_left;         /* one with a mark may still be on the panel */
static bool     g_late;         /* the last frame was not seen to land */
static int      g_without;      /* frames without a mark since the last with one */

void private_mark(void) { g_mark = true; }
bool private_marked(void) { return g_mark; }

const char *private_name(const char *name)
{
	static char kept[NAMES][NAME_LEN];
	static int  next;
	char *k;
	int i;

	if (!name || !*name || *name == TAG) return name;
	for (i = 0; i < NAMES && kept[i][0]; i++)
		if (!strncmp(kept[i] + 1, name, NAME_LEN - 2)) return kept[i];
	k = kept[next];
	next = (next + 1) % NAMES;
	snprintf(k, NAME_LEN, "%c%s", TAG, name);
	return k;
}

const char *private_plain(const char *s)
{
	static char out[4][1024];
	static int  turn;
	const char *p = s;
	char *o;
	size_t n = 0;

	if (!s || !strchr(s, TAG)) return s;
	o = out[turn];
	turn = (turn + 1) % 4;
	for (; *p && n < sizeof out[0] - 1; p++)
		if (*p != TAG) o[n++] = *p;
	o[n] = '\0';
	return o;
}

const char *private_drawn(const char *s)
{
	const char *plain = private_plain(s);

	if (plain != s) private_mark();
	return plain;
}

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void fresh(void)
{
	g_clear = g_waits = g_late = g_shut = false;
	g_since = 0;
	g_left = g_last;
	g_without = 0;
}

/* A capture that has not taken it yet is one told to hide and not heard from,
 * and so is one that took nobody in: it goes by what others say */
static bool joined(bool ok)
{
	const bool there = capsay_there();
	const long since = g_since;

	/* The one let go of: it is joined again once it answers, and holds
	 * nothing until then */
	if (g_gave && there && !capsay_met()) {
		capsay_close();
		fresh();
		return false;
	}
	g_gave = false;
	fresh();
	g_waits = ok && !capsay_met();
	g_shut = there && !ok;
	/* A frame that waits goes on waiting from where it began */
	if (g_waits || g_shut) g_since = since;
	return ok;
}

bool private_on(void)
{
	if (!capsay_on() && !g_shut) return false;
	capsay_look();
	/* The answer came, whoever looks for it next, and however late */
	if (capsay_answered()) g_since = 0;
	if ((capsay_on() || g_shut) && g_since && now_ms() - g_since >= PRIVATE_WAIT_MS) {
		fprintf(stderr, "private: the capture did not answer for %d ms; the screen goes on without it\n", PRIVATE_WAIT_MS);
		capsay_close();
		g_shut = false;
		g_gave = true;
	}
	if (!capsay_on() && !g_shut) fresh();      /* it ended */
	return capsay_on();
}

bool private_gave_up(void) { return g_gave; }
bool private_held(void) { return g_since != 0; }

bool private_begin_on(int fd, const char *program)
{
	const bool was = capsay_on() || g_shut || g_gave, ok = capsay_take(fd, program);

	return was || capsay_there() ? joined(ok) : false;
}

bool private_begin(const char *program)
{
	const bool was = capsay_on() || g_shut || g_gave, ok = capsay_open(program);

	return was || capsay_there() ? joined(ok) : false;
}

void private_end(void)
{
	const bool was = capsay_on() || g_shut;

	capsay_close();
	if (was) fresh();
}

bool private_may_show(void)
{
	g_last = g_mark;
	g_mark = false;
	if (!g_last) g_since = 0;
	if (!g_last || (!capsay_on() && !g_shut)) return true;
	g_left = true;
	g_without = 0;
	if (g_shut) {
		if (!g_since) g_since = now_ms();
		return false;
	}
	if (!g_clear && !g_waits) return true;          /* hidden already */
	/* Waited for once; while it still owes the answer, only looked at, so
	 * the screen's keys go on */
	switch (capsay_hide(g_waits ? 0 : CAPSAY_WAIT_MS)) {
	case CAPSAY_WAITS:
		if (!g_waits) fprintf(stderr, "private: the capture did not say it is hidden; the screen waits\n");
		g_clear = false;
		g_waits = true;
		if (!g_since) g_since = now_ms();
		return false;
	case CAPSAY_GONE:
		fresh();
		return true;
	case CAPSAY_HIDDEN:
		break;
	}
	g_clear = g_waits = false;
	g_since = 0;
	return true;
}

void private_shown(bool (*landed)(int ms))
{
	if (!private_on() || g_last || g_clear) return;
	g_late = !landed(LAND_MS);
	if (g_late || ++g_without < FRAMES) return;
	g_left = false;
	g_clear = capsay_clear();
	if (g_clear) g_waits = false;
}

/* Not after a frame that was not seen to land: those come at the screen's own
 * pace, so a display that says nothing does not keep a still screen drawing */
bool private_wants_frame(void)
{
	if (!capsay_on()) return g_shut && g_last;
	return g_last ? g_waits : !g_clear && !g_late;
}

void private_covered(void)
{
	g_last = g_left = false;
	g_since = 0;            /* no frame from here waits now */
}

bool private_away(void)
{
	if (!private_on()) return true;
	if (!g_clear && !g_left) g_clear = capsay_clear();
	if (g_clear) g_waits = false;
	return g_clear;
}
