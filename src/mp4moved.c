/* SPDX-License-Identifier: GPL-3.0-only */
/* MP4's files that keep a song's path, told of a move: see mp4moved.h. */
#include "mp4moved.h"

#include "mp4hand.h"
#include "mp4plays.h"
#include "mp4resume.h"
#include "playlist.h"

#include "pathat.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *g_card = "";

void mp4moved_card(const char *card) { g_card = card ? card : ""; }

int mp4moved_rel(const char *card, const pm_pair *p, int n, const char *rel, char *out, size_t size)
{
	char was[PM_PATH], now[PM_PATH];
	const size_t cl = strlen(card);
	int w;

	if (snprintf(was, sizeof was, "%s/%s", card, rel) >= (int)sizeof was) return 0;
	if (!pm_path(p, n, was, now, sizeof now)) {
		/* No pair holds it, or one does and the new path does not fit */
		int i;

		for (i = 0; i < n; i++) {
			const size_t fl = strlen(p[i].from);

			if (fl && !strncmp(was, p[i].from, fl) && (!was[fl] || was[fl] == '/')) return -1;
		}
		return 0;
	}
	if (strncmp(now, card, cl) || now[cl] != '/') return -1;
	w = snprintf(out, size, "%s", now + cl + 1);
	return w > 0 && (size_t)w < size ? 1 : -1;
}

/* One playlist. A song that goes where the card's lists cannot name it
 * keeps its line. A list that was not read whole (not text, past 8 MB) is
 * passed over: nothing ever writes it, its page shows it as it is, and its
 * lines keep naming the old places, as the lines of songs a card no longer
 * has do. It is not a list that "could not be written this time": answered
 * as that, one such file from a computer kept every later move from the
 * favorites and from all the other playlists, and every move of the
 * system's own from being made. False for a list that was read whole and
 * would not be written, and for one that could not be read this time. */
static bool list_moved(const char *name, const pm_pair *p, int n)
{
	pl_list l = { 0 };
	char now[PM_PATH];
	bool ok = true;
	int i, changed = 0;

	pl_read(g_card, name, &l);
	if (l.part && l.bad) {
		for (i = 0; i < l.n; i++)
			if (mp4moved_rel(g_card, p, n, l.songs[i], now, sizeof now) == 1) {
				fprintf(stderr, "mp4: the playlist %s was not read whole and is never written: its lines stay\n", name);
				break;
			}
		pl_free(&l);
		return true;
	}
	/* Not read this time (the card would not open or give it, no memory):
	 * it may be read later, and the go is kept for it */
	if (l.part) {
		fprintf(stderr, "mp4: the playlist %s could not be read now: the move is kept for it\n", name);
		pl_free(&l);
		return false;
	}
	for (i = 0; i < l.n && ok; i++) {
		char *s;

		if (mp4moved_rel(g_card, p, n, l.songs[i], now, sizeof now) != 1) continue;
		if (!(s = strdup(now))) { ok = false; break; }
		free(l.songs[i]);
		l.songs[i] = s;
		changed++;
	}
	if (ok && changed) ok = pl_write(g_card, name, &l);
	pl_free(&l);
	return ok;
}

static bool lists_moved(const pm_pair *p, int n)
{
	char (*names)[PL_NAME] = NULL;
	bool ok;
	int count = 0, max = 64, i;

	/* Every one of them: asked for again with more room while the answer
	 * fills what there was */
	for (;;) {
		char (*more)[PL_NAME] = realloc(names, (size_t)max * sizeof *names);

		if (!more) { free(names); return false; }
		names = more;
		count = pl_names(g_card, names, max);
		if (count < max || max >= 65536) break;
		max *= 4;
	}
	ok = list_moved(PL_FAVORITES, p, n);
	for (i = 0; i < count; i++)
		if (!list_moved(names[i], p, n)) ok = false;
	free(names);
	return ok;
}

static int by_name(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* A record of songs as the plays are kept (src/mp4plays.h). The whole go at
 * once: each line by the path it had before the go, so two songs that swap
 * their paths swap their lines. A song whose new path a line that stays has
 * keeps its line as it is, and so does that one: nothing is written over. */
static bool record_moved(const char *record, const pm_pair *p, int n)
{
	char file[PM_PATH], now[PM_PATH];
	mp_plays r = { 0 };
	char **to = NULL;
	const char **stay = NULL;
	bool ok = true, again;
	int i, moved = 0, changed = 0;

	snprintf(file, sizeof file, "%s/Music/%s", g_card, record);
	mp_load(file, &r);
	/* A record that was not read whole is never written (mp_save says no):
	 * passed over, as a playlist that was not read whole is. It is a
	 * memory of habit, and the songs it could not follow count from none. */
	if (!r.n || r.part) {
		if (r.part) fprintf(stderr, "mp4: %s was not read whole and is never written: its lines stay\n", record);
		mp_free(&r);
		return true;
	}
	to = calloc((size_t)r.n, sizeof *to);
	stay = calloc((size_t)r.n * 2, sizeof *stay);
	if (!to || !stay) ok = false;
	for (i = 0; i < r.n && ok; i++)
		if (mp4moved_rel(g_card, p, n, r.plays[i].song, now, sizeof now) == 1) {
			if (!(to[i] = strdup(now))) ok = false;
			moved++;
		}
	/* The lines that stay, by name, and each line that moves looked for in
	 * them; one found there stays too, which can stop another: again until
	 * none is */
	do {
		int ns = 0, nt = 0;
		const char **took = stay + r.n;

		again = false;
		if (!ok || !moved) break;
		for (i = 0; i < r.n; i++)
			if (to[i]) took[nt++] = to[i];
			else stay[ns++] = r.plays[i].song;
		qsort(stay, (size_t)ns, sizeof *stay, by_name);
		qsort(took, (size_t)nt, sizeof *took, by_name);
		for (i = 0; i < r.n; i++) {
			const char *key = to[i], **two;

			if (!key) continue;
			/* Two lines that would have one path: the second stays */
			two = bsearch(&key, took, (size_t)nt, sizeof *took, by_name);
			while (two && two > took && !strcmp(two[-1], key)) two--;
			if (bsearch(&key, stay, (size_t)ns, sizeof *stay, by_name) || (two && *two != key)) {
				free(to[i]);
				to[i] = NULL;
				moved--;
				again = true;
				break;
			}
		}
	} while (again);
	for (i = 0; i < r.n && ok; i++)
		if (to[i]) {
			free(r.plays[i].song);
			r.plays[i].song = to[i];
			to[i] = NULL;
			changed++;
		}
	/* A record that was not read whole is never written (mp_save says no) */
	if (ok && changed) ok = mp_save(file, &r);
	if (to) for (i = 0; i < r.n; i++) free(to[i]);
	free(to);
	free(stay);
	mp_free(&r);
	return ok;
}

static bool plays_moved(const pm_pair *p, int n) { return record_moved(MP_FILE, p, n); }
/* The songs no words were found for, not asked about again for a month */
static bool asked_moved(const pm_pair *p, int n) { return record_moved(MP_LYR_ASKED, p, n); }

/* The queue kept for the next start: its tracks are from its own root,
 * which is the card */
static bool kept_moved(const pm_pair *p, int n)
{
	char file[PM_PATH], now[PM_PATH];
	mp4hand h;
	bool ok = true;
	int i, changed = 0;

	snprintf(file, sizeof file, "%s/%s", g_card, MP4RESUME_LIST);
	if (access(file, F_OK) != 0) return true;
	if (!mp4hand_read(file, &h)) return true;      /* not a queue: nothing the next start takes */
	for (i = 0; i < h.n && ok; i++) {
		char *s;

		if (mp4moved_rel(h.root, p, n, h.track[i], now, sizeof now) != 1) continue;
		if (!(s = strdup(now))) { ok = false; break; }
		free(h.track[i]);
		h.track[i] = s;
		changed++;
	}
	if (ok && changed) ok = mp4hand_write(file, &h);
	mp4hand_free(&h);
	return ok;
}

/* ---- the picture beside a song or an album --------------------------------
 *
 * An album's picture is a file of the card that is named after it:
 * Music/Pixies/.media/Doolittle.jpg for the album Music/Pixies/Doolittle,
 * and .media/<the song's name without its ending> for a song that has a
 * picture of its own (ml_cover_base, ml_file_cover_base). Its name is the
 * path it keeps, so it is a store as the others are, and it follows: a
 * song or an album that has a new name or a new folder takes its picture
 * to the .media beside its new place.
 *
 * The system's own move of an album says the picture in a pair of its own,
 * and a go that says where a picture went is not second-guessed. This is
 * for a go that does not: a rename from the computer, an app's move.
 *
 *   - All the go's pictures are found first, each where it is NOW: the
 *     folder that held it may have gone with a pair (the first pair that
 *     holds the path as it was before the go, as for every store).
 *   - Nothing is written over. A new place that has a picture which stays
 *     keeps it, and the one that would come stays where it is; so does
 *     every picture that would then come to the place of one that stays.
 *   - A new place that has a picture which LEAVES in this go (a chain, a
 *     swap) is free once that one has left. A picture that waits for such
 *     a place stands meanwhile under a waiting name that has its new
 *     name in it (COVER_WAITS, ".zy-moving-Doolittle.jpg"), so a swap of
 *     two albums swaps their pictures. A power cut in that moment leaves
 *     that one picture under the waiting name: the album has none then,
 *     and never another album's. A person can read whose it is, and a
 *     later go of a thing with that name and no picture lands it.
 *   - Told twice is told once: after the first time no picture is at its
 *     old place.
 *
 * Only on this card and under Music: MP4's music is there. */
static const char *const COVER_END[] = { "jpg", "png" };
#define COVER_WAITS ".zy-moving-"

enum { CG_OUT, CG_GOES, CG_WAITS, CG_LEFT, CG_STAYS };
enum { CG_FREE = -1, CG_TAKEN = -2 };

typedef struct {
	char *now, *to;      /* under the card's top */
	struct stat st;      /* the picture as it was found */
	int at;              /* what its new place has: CG_FREE, CG_TAKEN, or the picture (its number) that leaves it */
	int state;
} cover_go;

/* A part of the path is .media: a picture, or a thing kept beside one, has
 * no picture of its own */
static bool in_media(const char *rel)
{
	while (rel) {
		if (!strncmp(rel, ".media", 6) && (!rel[6] || rel[6] == '/')) return true;
		if ((rel = strchr(rel, '/'))) rel++;
	}
	return false;
}

/* A whole path as the path under this card's top, where it is under Music
 * with a name after it; NULL for any other */
static const char *music_rel(const char *path)
{
	const size_t cl = strlen(g_card);

	if (!cl || strncmp(path, g_card, cl) || path[cl] != '/') return NULL;
	path += cl + 1;
	if (strncmp(path, "Music/", 6) || !path[6] || in_media(path)) return NULL;
	return path;
}

/* The picture's path for the thing at `rel`: its whole name for a folder
 * ("Vol. 2" is an album), the name without its ending for a file */
static bool cover_name(const char *rel, bool folder, const char *end, char *out, size_t size)
{
	const char *leaf = strrchr(rel, '/'), *dot;
	size_t len;

	if (!leaf) return false;
	len = strlen(leaf + 1);
	if (!folder && (dot = strrchr(leaf + 1, '.'))) len = (size_t)(dot - (leaf + 1));
	if (!len) return false;
	return snprintf(out, size, "%.*s/.media/%.*s.%s", (int)(leaf - rel), rel, (int)len, leaf + 1, end) < (int)size;
}

/* One more picture that goes, unless one before it has the same old or
 * the same new place: two songs of one name share a picture, and it goes
 * once. False only with no memory. */
static bool cover_add(cover_go **v, int *m, int *cap, const char *now, const char *to, const struct stat *st)
{
	cover_go *g;
	int k;

	for (k = 0; k < *m; k++) {
		if (!strcmp((*v)[k].now, now)) return true;
		if (!strcmp((*v)[k].to, to)) {
			fprintf(stderr, "mp4: the picture %s stays where it is: %s has its new name first\n", now, (*v)[k].now);
			return true;
		}
	}
	if (*m == *cap) {
		const int more = *cap ? *cap * 2 : 16;

		if (!(g = realloc(*v, (size_t)more * sizeof *g))) return false;
		*v = g;
		*cap = more;
	}
	g = &(*v)[*m];
	g->now = strdup(now);
	g->to = strdup(to);
	g->st = *st;
	g->at = CG_FREE;
	g->state = CG_GOES;
	if (!g->now || !g->to) {
		free(g->now);
		free(g->to);
		return false;
	}
	(*m)++;
	return true;
}

/* The waiting name of the picture that goes to `to`: in the same .media,
 * with the new name in it */
static bool cover_waits_at(const char *to, char *out, size_t size)
{
	const char *slash = strrchr(to, '/');

	if (slash && snprintf(out, size, "%.*s/" COVER_WAITS "%s", (int)(slash - to), to, slash + 1) < (int)size) return true;
	errno = ENAMETOOLONG;
	return false;
}

/* A picture that an earlier go left under its waiting name (the power was
 * cut in a swap), for a thing that brings none: landed, where nothing is
 * at its place */
static void cover_left_lands(int card, const char *to)
{
	char wait[PM_PATH];
	struct stat st;

	if (at_lstat(card, to, &st) == 0 || errno != ENOENT || !cover_waits_at(to, wait, sizeof wait)) return;
	if (at_lstat(card, wait, &st) == 0 && S_ISREG(st.st_mode)) at_rename(card, wait, to);
}

/* The go's first places, sorted, so that "does any pair hold this path"
 * is a few looks and not a walk through the go: a go of thousands of pairs
 * asks it twice a pair */
static int from_cmp(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

/* Whether a pair's first place is `path` or a folder above it. Not which
 * pair, and not whether it is the first that does: the one who asks goes
 * on to the go's own rule (mp4moved_rel) only where this says yes. */
static bool cover_held(const char *const *froms, int n, const char *path)
{
	char part[PM_PATH];
	const char *key = part;
	char *slash;

	if (!froms || snprintf(part, sizeof part, "%s", path) >= (int)sizeof part) return true;
	while (part[0]) {
		if (bsearch(&key, froms, (size_t)n, sizeof *froms, from_cmp)) return true;
		if (!(slash = strrchr(part, '/'))) break;
		*slash = '\0';
	}
	return false;
}

/* A .media folder's names, read once for the go. A go of thousands of
 * songs asks for two pictures a song, and nearly every answer is "none":
 * the names say that with no question to the card. They only ever say
 * "it may be there", never "it is": the card is asked then, as before.
 * A few folders are kept, the one not used longest making room. */
typedef struct {
	char dir[PM_PATH];   /* under the card's top */
	char **name;
	int n;
	bool is;             /* read */
	bool plain;          /* every name is plain ASCII, so a look without regard to capitals is as the card's own */
	bool waits;          /* a picture under a waiting name may be in it */
	unsigned used;
} media_dir;

static media_dir g_media[4];
static unsigned g_media_tick;

static int name_cmp(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

static void media_drop(media_dir *d)
{
	int i;

	for (i = 0; i < d->n; i++) free(d->name[i]);
	free(d->name);
	memset(d, 0, sizeof *d);
}

static void media_forget(void)
{
	size_t i;

	for (i = 0; i < sizeof g_media / sizeof g_media[0]; i++) media_drop(&g_media[i]);
}

/* What could not be read whole says "it may be there" to every question */
static void media_read(int card, media_dir *d)
{
	struct dirent *e;
	const char *c;
	char **more;
	int fd, cap = 0;
	DIR *dir;

	d->is = d->plain = true;
	if ((fd = at_dir(card, d->dir, false)) < 0) {
		if (errno != ENOENT && errno != ENOTDIR) d->plain = false, d->waits = true;
		return;
	}
	if (!(dir = fdopendir(fd))) {
		close(fd);
		d->plain = false;
		d->waits = true;
		return;
	}
	/* readdir answers NULL at the folder's end and at an error alike: only
	 * errno tells them apart, and names read up to an error are no list */
	while ((errno = 0, e = readdir(dir))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (!strncmp(e->d_name, COVER_WAITS, sizeof COVER_WAITS - 1)) d->waits = true;
		for (c = e->d_name; *c; c++)
			if ((unsigned char)*c >= 0x80) d->plain = false;
		if (d->n == cap) {
			if (!(more = realloc(d->name, (size_t)(cap ? cap * 2 : 32) * sizeof *more))) break;
			d->name = more;
			cap = cap ? cap * 2 : 32;
		}
		if (!(d->name[d->n] = strdup(e->d_name))) break;
		d->n++;
	}
	if (e || errno) d->plain = false, d->waits = true;
	closedir(dir);
	qsort(d->name, (size_t)d->n, sizeof *d->name, name_cmp);
}

/* The .media beside the thing at `rel` */
static media_dir *media_of(int card, const char *rel)
{
	char dir[PM_PATH];
	const char *slash = strrchr(rel, '/');
	media_dir *d, *old = &g_media[0];
	size_t i;

	if (!slash || snprintf(dir, sizeof dir, "%.*s/.media", (int)(slash - rel), rel) >= (int)sizeof dir) return NULL;
	for (i = 0; i < sizeof g_media / sizeof g_media[0]; i++) {
		d = &g_media[i];
		if (d->is && !strcmp(d->dir, dir)) {
			d->used = ++g_media_tick;
			return d;
		}
		if (d->used < old->used) old = d;
	}
	media_drop(old);
	snprintf(old->dir, sizeof old->dir, "%s", dir);
	old->used = ++g_media_tick;
	media_read(card, old);
	return old;
}

static bool media_may_have(const media_dir *d, const char *name)
{
	return !d || !d->plain || bsearch(&name, d->name, (size_t)d->n, sizeof *d->name, name_cmp);
}

/* Whether pair `i`'s thing can have a picture to take along, or one that
 * waits for it, asked of the names alone: false is sure, true is "ask the
 * card". True too where a pair of the go names a picture or a folder above
 * it, since the names are then not where the pictures are. */
static bool cover_may_be(int card, const char *const *froms, int n, const char *from, const char *to)
{
	char rel[PM_PATH], whole[PM_PATH];
	const media_dir *was = media_of(card, from), *new = media_of(card, to);
	size_t e;
	int folder;

	if (!was || !new || new->waits) return true;
	for (e = 0; e < sizeof COVER_END / sizeof COVER_END[0]; e++) {
		for (folder = 0; folder < 2; folder++) {
			if (!cover_name(from, folder, COVER_END[e], rel, sizeof rel)) continue;
			if (snprintf(whole, sizeof whole, "%s/%s", g_card, rel) >= (int)sizeof whole || cover_held(froms, n, whole) ||
			    media_may_have(was, strrchr(rel, '/') + 1))
				return true;
		}
	}
	return false;
}

/* The pictures of pair `i`'s thing, each where it is now */
static bool cover_find(int card, const pm_pair *p, int n, const char *const *froms, int i, cover_go **v, int *m, int *cap)
{
	const char *from = music_rel(p[i].from), *to = music_rel(p[i].to);
	char was[PM_PATH], now[PM_PATH], new[PM_PATH], whole[PM_PATH];
	struct stat st, pic;
	size_t e;
	int j;

	if (!from || !to || !cover_may_be(card, froms, n, from, to)) return true;
	/* What the thing is, the card says: its last place is there */
	if (at_lstat(card, to, &st) != 0 || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) return true;
	for (e = 0; e < sizeof COVER_END / sizeof COVER_END[0]; e++) {
		if (!cover_name(from, S_ISDIR(st.st_mode), COVER_END[e], was, sizeof was) ||
		    !cover_name(to, S_ISDIR(st.st_mode), COVER_END[e], new, sizeof new) ||
		    snprintf(whole, sizeof whole, "%s/%s", g_card, was) >= (int)sizeof whole)
			continue;
		if (!cover_held(froms, n, whole)) {
			/* No pair names the picture or a folder above it: it is where it was */
			snprintf(now, sizeof now, "%s", was);
		} else {
			/* The go says where this picture went itself */
			for (j = 0; j < n && strcmp(p[j].from, whole); j++) { }
			if (j < n) continue;
			switch (mp4moved_rel(g_card, p, n, was, now, sizeof now)) {
			case 0: snprintf(now, sizeof now, "%s", was); break;
			case 1: break;
			default: continue;    /* gone to another card with its folder, or a path with no room */
			}
		}
		if (!strcmp(now, new)) continue;
		if (at_lstat(card, now, &pic) != 0 || !S_ISREG(pic.st_mode)) {
			cover_left_lands(card, new);
			continue;
		}
		if (!cover_add(v, m, cap, now, new, &pic)) return false;
	}
	return true;
}

static bool same_file(const struct stat *a, const struct stat *b) { return a->st_dev == b->st_dev && a->st_ino == b->st_ino; }

/* What each new place has, as the card is before any picture goes; and the
 * pictures that cannot go taken out, with those that waited for their
 * places */
static void cover_places(int card, cover_go *v, int m)
{
	struct stat b;
	bool again = true;
	int j, k;

	for (k = 0; k < m; k++) {
		/* The picture itself under other capitals is no other picture */
		if (at_lstat(card, v[k].to, &b) != 0 || same_file(&b, &v[k].st)) continue;
		v[k].at = CG_TAKEN;
		for (j = 0; j < m; j++)
			if (j != k && same_file(&b, &v[j].st)) { v[k].at = j; break; }
	}
	while (again) {
		again = false;
		for (k = 0; k < m; k++) {
			if (v[k].state == CG_OUT || (v[k].at != CG_TAKEN && (v[k].at < 0 || v[v[k].at].state != CG_OUT))) continue;
			v[k].state = CG_OUT;
			again = true;
		}
	}
}

/* The .media of a picture's new place, made where it is not */
static void cover_folder(int card, const char *to)
{
	char dir[PM_PATH];
	const char *slash = strrchr(to, '/');
	int fd;

	if (!slash || snprintf(dir, sizeof dir, "%.*s", (int)(slash - to), to) >= (int)sizeof dir) return;
	if ((fd = at_dir(card, dir, true)) >= 0) close(fd);
}

/* A rename that did not work. A picture is not worth a go that is asked
 * for at every start for ever, so only an error that another start can
 * be without makes the listener say no. A card that cannot be written now
 * is one: the stores beside this one say no for it too, and are told
 * again when it can. */
static void cover_failed(const char *what, int err, bool *ok)
{
	fprintf(stderr, "mp4: the picture %s stays where it is: %s\n", what, strerror(err));
	if (err == EIO || err == ENOSPC || err == ENOMEM || err == EBUSY || err == EINTR || err == EAGAIN || err == EROFS ||
	    err == EACCES)
		*ok = false;
}

/* From its waiting name to its new place, or back where it was */
static void cover_lands(int card, cover_go *v, int k, bool there, bool *ok)
{
	char wait[PM_PATH];

	if (!cover_waits_at(v[k].to, wait, sizeof wait)) return;
	if (there && at_rename(card, wait, v[k].to) == 0) {
		v[k].state = CG_LEFT;
		return;
	}
	if (there) cover_failed(v[k].to, errno, ok);
	if (at_rename(card, wait, v[k].now) != 0) cover_failed(wait, errno, ok);
	v[k].state = CG_STAYS;
}

static bool covers_go(int card, cover_go *v, int m)
{
	char wait[PM_PATH];
	bool ok = true, again = true;
	int i, k, left;

	cover_places(card, v, m);
	/* Those whose place another picture leaves stand aside first: after
	 * this, each place that will be free is free */
	for (k = 0; k < m; k++) {
		if (v[k].state != CG_GOES || v[k].at < 0) continue;
		cover_folder(card, v[k].to);
		if (cover_waits_at(v[k].to, wait, sizeof wait) && at_rename(card, v[k].now, wait) == 0) {
			v[k].state = CG_WAITS;
		} else {
			if (errno != ENOENT) cover_failed(v[k].now, errno, &ok);
			v[k].state = CG_STAYS;
		}
	}
	for (k = 0; k < m; k++) {
		if (v[k].state != CG_GOES) continue;
		cover_folder(card, v[k].to);
		if (at_rename(card, v[k].now, v[k].to) == 0) {
			v[k].state = CG_LEFT;
		} else {
			if (errno != ENOENT) cover_failed(v[k].now, errno, &ok);
			v[k].state = CG_STAYS;
		}
	}
	/* Those that wait: each lands once the picture at its place has left,
	 * and goes back where that one stays after all. Where none can, each
	 * one left waits for one that waits, so following them leads into a
	 * ring (a swap): all of a ring stands aside, every place of it is
	 * free, and one of it lands first. Never one that only waits FOR a
	 * ring: the ring's picture could still come back to that place. */
	while (again) {
		again = false;
		left = -1;
		for (k = 0; k < m; k++) {
			if (v[k].state != CG_WAITS) continue;
			if (v[v[k].at].state == CG_WAITS) {
				if (left < 0) left = k;
				continue;
			}
			cover_lands(card, v, k, v[v[k].at].state == CG_LEFT, &ok);
			again = true;
		}
		if (!again && left >= 0) {
			for (i = 0; i < m; i++) left = v[left].at;
			cover_lands(card, v, left, true, &ok);
			again = true;
		}
	}
	return ok;
}

static bool covers_moved(const pm_pair *p, int n)
{
	const char **froms;
	cover_go *v = NULL;
	bool ok = true;
	int card, i, m = 0, cap = 0;

	/* A go with nothing of Music's in it does not open the card */
	for (i = 0; i < n && (!music_rel(p[i].from) || !music_rel(p[i].to)); i++) { }
	if (i == n || (card = at_root(g_card)) < 0) return true;
	if ((froms = malloc((size_t)n * sizeof *froms))) {
		for (i = 0; i < n; i++) froms[i] = p[i].from;
		qsort(froms, (size_t)n, sizeof *froms, from_cmp);
	}
	for (i = 0; i < n && ok; i++) ok = cover_find(card, p, n, froms, i, &v, &m, &cap);
	free(froms);
	/* Before any picture goes: the names are of the card as it was */
	media_forget();
	if (ok) ok = covers_go(card, v, m);
	for (i = 0; i < m; i++) {
		free(v[i].now);
		free(v[i].to);
	}
	free(v);
	close(card);
	return ok;
}

const pm_listener MP4MOVED[] = {
	{ .name = "the playlists", .moved = lists_moved },
	{ .name = "the plays", .moved = plays_moved },
	{ .name = "the songs asked for their words", .moved = asked_moved },
	{ .name = "the queue kept for the next start", .moved = kept_moved },
	{ .name = "the pictures beside the songs and the albums", .moved = covers_moved },
};
const int MP4MOVED_N = (int)(sizeof MP4MOVED / sizeof MP4MOVED[0]);
