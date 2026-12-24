/* SPDX-License-Identifier: GPL-3.0-only */
/* See vidstate.h. */
#include "vidstate.h"

#include "app.h"
#include "db.h"
#include "mp4idx.h"
#include "platform.h"
#include "vidkeys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PLACE VIDKEY_PLACE
#define SEEN  VIDKEY_SEEN
#define BIG   "videobig."

static struct {
	vw_state *s;            /* by the video's number in the library */
	int      *by_path;      /* the library's videos, by their paths */
	int       n;
	unsigned  lib;          /* the library they are for (g_mp4_gen) */
	bool      read;
	unsigned  turn, gen;
} V = { .gen = 1 };

static int by_path(const void *a, const void *b)
{
	return strcmp(g_mp4.tracks[*(const int *)a].path, g_mp4.tracks[*(const int *)b].path);
}

static int find(const char *track)
{
	int lo = 0, hi = V.n - 1;

	while (track && lo <= hi) {
		const int mid = (lo + hi) / 2, c = strcmp(track, g_mp4.tracks[V.by_path[mid]].path);

		if (!c) return V.by_path[mid];
		if (c < 0) hi = mid - 1;
		else       lo = mid + 1;
	}
	return -1;
}

static bool take_place(const char *key, const char *value, void *ctx)
{
	const int i = find(key + sizeof PLACE - 1);

	(void)ctx;
	if (i >= 0) V.s[i].at = atof(value) > 0 ? atof(value) : 0;
	return true;
}

static bool take_seen(const char *key, const char *value, void *ctx)
{
	const int i = find(key + sizeof SEEN - 1);
	vw_state got = { 0 };

	(void)ctx;
	vw_read(value, &got);
	/* A video that is off the card has its turn all the same */
	if (got.turn > V.turn) V.turn = got.turn;
	if (i < 0) return true;
	V.s[i].turn = got.turn;
	V.s[i].watched = got.watched;
	return true;
}

static void load(void)
{
	int i, k;

	if (V.read && V.lib == (unsigned)g_mp4_gen) return;
	free(V.s);
	free(V.by_path);
	V.s = NULL;
	V.by_path = NULL;
	V.n = 0;
	V.turn = 0;
	V.gen++;
	V.lib = (unsigned)g_mp4_gen;
	V.read = true;
	if (ml_count_kind(&g_mp4, ML_VIDEOS) == 0) return;
	V.s = calloc((size_t)g_mp4.ntracks, sizeof *V.s);
	V.by_path = calloc((size_t)g_mp4.ntracks, sizeof *V.by_path);
	if (!V.s || !V.by_path) { free(V.s); free(V.by_path); V.s = NULL; V.by_path = NULL; return; }
	for (i = 0; i < g_mp4.nalbums; i++)
		for (k = 0; g_mp4.albums[i].kind == ML_VIDEOS && k < g_mp4.albums[i].n; k++)
			V.by_path[V.n++] = g_mp4.albums[i].first + k;
	qsort(V.by_path, (size_t)V.n, sizeof *V.by_path, by_path);
	db_each_prefix(db_dev(), PLACE, take_place, NULL);
	db_each_prefix(db_dev(), SEEN, take_seen, NULL);
}

const vw_state *vidstate_all(void) { load(); return V.s; }

const vw_state *vidstate_of(int al)
{
	load();
	return V.s && al >= 0 && al < g_mp4.nalbums ? V.s + g_mp4.albums[al].first : NULL;
}

unsigned vidstate_gen(void) { load(); return V.gen; }

static void put_seen(int i)
{
	char key[LIB_PATH + 16], val[32];

	snprintf(key, sizeof key, SEEN "%s", g_mp4.tracks[i].path);
	vw_write(&V.s[i], val, sizeof val);
	db_set_str(db_dev(), key, val);
}

static void put_place(const char *track, const char *value)
{
	char key[LIB_PATH + 16];

	snprintf(key, sizeof key, PLACE "%s", track);
	db_set_str(db_dev(), key, value);
}

void vidstate_place(const char *track, const char *value)
{
	int i;

	load();
	put_place(track, value);
	if (!V.s || (i = find(track)) < 0) return;
	V.gen++;
	V.s[i].at = atof(value) > 0 ? atof(value) : 0;
	/* The newest started: its turn is written once, not with every place */
	if (V.s[i].at > 0 && (!V.s[i].turn || V.s[i].turn != V.turn)) {
		V.s[i].turn = ++V.turn;
		put_seen(i);
	}
}

double vidstate_place_of(const char *track)
{
	char key[LIB_PATH + 16], val[32];

	snprintf(key, sizeof key, PLACE "%s", track);
	db_get_str(db_dev(), key, val, sizeof val, "");
	return atof(val) > 0 ? atof(val) : 0;
}

void vidstate_watched(const char *track)
{
	int i;

	load();
	if (!V.s || (i = find(track)) < 0) return;
	if (V.s[i].watched && V.s[i].turn == V.turn && V.s[i].at <= 0) return;
	if (V.s[i].at > 0) put_place(track, "");
	V.s[i] = (vw_state){ 0, true, V.s[i].turn && V.s[i].turn == V.turn ? V.turn : V.turn + 1 };
	if (V.s[i].turn > V.turn) V.turn = V.s[i].turn;
	V.gen++;
	put_seen(i);
}

void vidstate_moved(const char *from, const char *to)
{
	/* Read again from their rows, for the library as it is by then */
	if (vidkeys_moved(db_dev(), from, to) > 0) V.read = false;
}

void vidstate_mark(int first, int n, bool watched)
{
	int i;

	load();
	if (!V.s) return;
	db_begin(db_dev());
	for (i = first; i < first + n && i < g_mp4.ntracks; i++) {
		if (V.s[i].at > 0) put_place(g_mp4.tracks[i].path, "");
		if (watched) {
			V.s[i] = (vw_state){ 0, true, ++V.turn };
		} else {
			/* As if it was never played: the show goes on from the one
			 * touched before it */
			V.s[i] = (vw_state){ 0 };
		}
		put_seen(i);
	}
	db_commit(db_dev());
	V.gen++;
}

/* ---- too big for this handheld ------------------------------------------------ */

static vw_limits g_limits;

static double limit_of(const char *codec)
{
	const char *big = plat_video_big();
	const size_t n = strlen(codec);
	char key[64], val[32], first[64];
	double most;

	if (vw_limits_get(&g_limits, codec, &most)) return most;
	snprintf(key, sizeof key, BIG "%s", codec);
	/* What was measured on the handheld, until one is seen here */
	first[0] = '\0';
	if (big && !strncmp(big, codec, n) && big[n] == ' ') snprintf(first, sizeof first, "%s", big + n + 1);
	db_get_str(db_dev(), key, val, sizeof val, first);
	most = atof(val);
	vw_limits_put(&g_limits, codec, most);
	return most;
}

static const mi_video *known(const char *path, double *load)
{
	const mi_video *v = mp4idx_video(path);

	*load = v ? vw_load(v->w, v->h, v->fps_milli) : 0;
	return v && v->codec[0] && *load > 0 ? v : NULL;
}

bool vidstate_too_big(int track)
{
	const mi_video *v;
	double load;

	if (track < 0 || track >= g_mp4.ntracks || !(v = known(g_mp4.tracks[track].path, &load))) return false;
	return vw_too_big(limit_of(v->codec), load);
}

void vidstate_judged(const char *track, bool too_big)
{
	const mi_video *v;
	double load_, was, now;
	char key[64], val[32];

	if (!track || !(v = known(track, &load_))) return;
	was = limit_of(v->codec);
	now = vw_limit(was, load_, too_big);
	if (now == was) return;
	snprintf(key, sizeof key, BIG "%s", v->codec);
	snprintf(val, sizeof val, "%.0f", now);
	db_set_str(db_dev(), key, val);
	vw_limits_put(&g_limits, v->codec, now);
	V.gen++;
}
