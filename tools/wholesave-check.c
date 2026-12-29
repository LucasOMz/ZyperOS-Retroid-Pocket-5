/* SPDX-License-Identifier: GPL-3.0-only */
/* A save written over the one before (src/wholesave.h), the power gone at
 * every step of it, on scratch folders.
 *
 * The header's own calls to the system are this file's: each write, each
 * new length, each new name goes on a list, and an fsync says which of them are out.
 * A cut leaves what is out and any part of the rest, in any order: writes out and
 * others not, one cut in two at a sector, a length with zeros or with an
 * older file's bytes in it, a name with no file behind it. Such a card is made for real,
 * the next start's wholesave_mend runs on it, and the save has to be the one before
 * or the new one, all files of one of them; the new one alone once the
 * writer said that it is done. The next start is cut the same way.
 *
 * The card has a table of its places in use too, as FAT32 and exFAT: Linux
 * writes it at any fsync, but after the entry of the file that is synced. An
 * entry out before the table that has the file's new places is a save lost.
 *
 * Every fsync there is needed: with any one of them a lie, a save is lost
 * in some cut, or the run says so (the last rows).
 *
 *   wholesave-check [SEED]            the rows
 *   wholesave-check --mend ROOT       wholesave_mend on a folder, its answer
 *                                     (for cards made from a core's own calls) */
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static int s_open(const char *p, int fl, ...);
static int s_close(int fd);
static int s_dup(int fd);
static ssize_t s_pwrite(int fd, const void *b, size_t n, off_t at);
static int s_ftruncate(int fd, off_t n);
static int s_fsync(int fd);
static int s_mkdir(const char *p, mode_t m);
static int s_fstatvfs(int fd, struct statvfs *f);
static time_t s_time(time_t *t);
#define open s_open
#define close s_close
#define dup s_dup
#define pwrite s_pwrite
#define ftruncate s_ftruncate
#define fsync s_fsync
#define mkdir s_mkdir
#define fstatvfs s_fstatvfs
#define time s_time
#include "../src/wholesave.h"
#undef open
#undef close
#undef dup
#undef pwrite
#undef ftruncate
#undef fsync
#undef mkdir
#undef fstatvfs
#undef time

#define PATHS 24
#define STEPS 400
#define FDS   256

enum { WRITE, LENGTH, NAME };
/* made, out: the moments it was made and was out on the card, as clock_ counts them */
typedef struct { int kind, path; off_t at; size_t n; unsigned char *b; int made, out; } step;
#define NOT_OUT (1 << 30)
static struct { char p[600]; bool dir; unsigned char *b; size_t n; bool there; } base[PATHS];   /* what the card had before the list */
static int nbase;
static step steps[STEPS]; static int nsteps, clock_;
static int fd_path[FDS];
static bool watched; static char card[300];
static bool grown[PATHS]; static int ahead;     /* new places that the table on the card has not; entries that went out before it */
static int fail_write, fail_with, lie, syncs; static bool no_room; static time_t later;
static unsigned rnd = 1;
static unsigned roll(unsigned n) { rnd = rnd * 1103515245u + 12345u; return (rnd >> 8) % n; }

static int path_id(const char *p)
{
	int i;

	for (i = 0; i < nbase; i++) if (!strcmp(base[i].p, p)) return i;
	if (nbase == PATHS) { printf("too many paths\n"); exit(2); }
	memset(&base[nbase], 0, sizeof base[0]);
	snprintf(base[nbase].p, sizeof base[0].p, "%s", p);
	return nbase++;
}
static void put_step(int kind, int path, off_t at, const void *b, size_t n)
{
	step *s = &steps[nsteps++];

	if (nsteps == STEPS) { printf("too many steps\n"); exit(2); }
	*s = (step){ kind, path, at, n, NULL, clock_, NOT_OUT };
	if (b) { s->b = malloc(n + 1); memcpy(s->b, b, n); }
	clock_++;
}
static int s_open(const char *p, int fl, ...)
{
	struct stat st; bool new = watched && (fl & O_CREAT) && lstat(p, &st);
	int fd = open(p, fl, 0666);

	if (fd >= FDS) { printf("too many files\n"); exit(2); }
	if (fd >= 0) { fd_path[fd] = watched ? path_id(p) : -1; if (new) put_step(NAME, fd_path[fd], 0, NULL, 0); }
	return fd;
}
static int s_close(int fd) { fd_path[fd] = -1; return close(fd); }
static int s_dup(int fd) { int n = dup(fd); if (n >= 0) fd_path[n] = fd_path[fd]; return n; }
static ssize_t s_pwrite(int fd, const void *b, size_t n, off_t at)
{
	if (fail_write && !--fail_write) { errno = fail_with; return -1; }
	if (watched) {
		struct stat st;

		if (!fstat(fd, &st) && at + (off_t)n > st.st_size) grown[fd_path[fd]] = true;
		put_step(WRITE, fd_path[fd], at, b, n);
	}
	return pwrite(fd, b, n, at);
}
static int s_ftruncate(int fd, off_t n) { if (watched) put_step(LENGTH, fd_path[fd], n, NULL, 0); return ftruncate(fd, n); }
static int s_mkdir(const char *p, mode_t m)
{
	int r = mkdir(p, m);

	if (!r && watched) { base[path_id(p)].dir = true; put_step(NAME, path_id(p), 0, NULL, 0); }
	return r;
}
static int s_fsync(int fd)
{
	char dir[600], real_[1200]; struct stat st; int i;

	if (!watched) return 0;
	if (++syncs == lie) { clock_++; return 0; }
	if (fstat(fd, &st)) return -1;
	ahead += S_ISREG(st.st_mode) && grown[fd_path[fd]];
	memset(grown, 0, sizeof grown);
	for (i = 0; i < nsteps; i++) {
		step *s = &steps[i];

		if (s->out != NOT_OUT) continue;
		if (!S_ISDIR(st.st_mode)) { if (s->kind != NAME && s->path == fd_path[fd]) s->out = clock_; continue; }
		if (s->kind != NAME) continue;
		/* The folder alone that has the name in it */
		snprintf(dir, sizeof dir, "%s", base[s->path].p); *strrchr(dir, '/') = 0;
		snprintf(real_, sizeof real_, "%s", base[fd_path[fd]].p);
		{ struct stat a, b; if (!stat(dir, &a) && !stat(real_, &b) && a.st_ino == b.st_ino) s->out = clock_; }
	}
	clock_++;
	return 0;
}
static int s_fstatvfs(int fd, struct statvfs *f) { int r = fstatvfs(fd, f); if (no_room) f->f_bavail = 0; return r; }
static time_t s_time(time_t *t) { (void)t; return time(NULL) + later; }

/* ---- files ---- */
static void *slurp(const char *p, size_t *n)
{
	struct stat st; unsigned char *b; int fd = open(p, O_RDONLY);

	if (fd < 0) return NULL;
	fstat(fd, &st); b = malloc((size_t)st.st_size + 1); *n = (size_t)st.st_size;
	if (read(fd, b, *n) != (ssize_t)*n) { printf("cannot read %s\n", p); exit(2); }
	close(fd); return b;
}
static void spill(const char *p, const void *b, size_t n)
{
	int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0666);

	if (fd < 0 || write(fd, b, n) != (ssize_t)n) { printf("cannot write %s\n", p); exit(2); }
	close(fd);
}
/* The names a card of this check can have, folders last */
static const char *const ALL[] = { WHOLESAVE_NAME, "SAVEDATA/GAME00/PARAM.SFO", "SAVEDATA/GAME00/DATA.BIN", "SAVEDATA/GAME00/ICON0.PNG",
	"SAVEDATA/OTHER01/DATA.BIN", "SAVEDATA/GAME00", "SAVEDATA/OTHER01", "SAVEDATA" };
#define ALL_N (int)(sizeof ALL / sizeof *ALL)
/* An empty card, with its SAVEDATA */
static void blank(const char *root, bool game)
{
	char p[700];

	for (int i = 0; i < ALL_N; i++) { snprintf(p, sizeof p, "%s/%s", root, ALL[i]); if (remove(p) && errno != ENOENT) { printf("%s stays\n", p); exit(2); } }
	mkdir(root, 0777); snprintf(p, sizeof p, "%s/SAVEDATA", root); if (mkdir(p, 0777)) { printf("no %s\n", p); exit(2); }
	if (game) { snprintf(p, sizeof p, "%s/SAVEDATA/GAME00", root); mkdir(p, 0777); }
}
static void twin(const char *from, const char *to)
{
	char a[700], b[700]; struct stat st;

	blank(to, false);
	for (int i = ALL_N - 2; i >= 0; i--) {
		snprintf(a, sizeof a, "%s/%s", from, ALL[i]); snprintf(b, sizeof b, "%s/%s", to, ALL[i]);
		if (stat(a, &st)) continue;
		if (S_ISDIR(st.st_mode)) mkdir(b, 0777); else { size_t n; void *d = slurp(a, &n); spill(b, d, n); free(d); }
	}
}

/* ---- a save, old and new ---- */
#define N 3
static const char *const REL[N] = { "SAVEDATA/GAME00/PARAM.SFO", "SAVEDATA/GAME00/DATA.BIN", "SAVEDATA/GAME00/ICON0.PNG" };
typedef struct { const char *what; size_t was[N], is[N]; bool same2, before; } sort;   /* was 0: no such file; before: a longer save went first */
static const sort SORTS[] = {
	{ "the same lengths", { 4912, 40000, 9000 }, { 4912, 40000, 9000 }, false, true },
	{ "the picture as it was", { 4912, 40000, 9000 }, { 4912, 40000, 9000 }, true, true },
	{ "longer", { 4912, 20000, 700 }, { 4912, 60000, 9000 }, false, false },
	{ "shorter", { 4912, 60000, 9000 }, { 4000, 300, 700 }, false, true },
	/* the fifth: see the fsyncs that are not needed, below */
	{ "a file more", { 4912, 20000, 0 }, { 4912, 20000, 9000 }, false, true },
	{ "the first one of all", { 0, 0, 0 }, { 4912, 20000, 9000 }, false, false },
	{ "the first one of a game", { 0, 0, 0 }, { 4912, 20000, 9000 }, false, true },
};
#define SORTS_N (int)(sizeof SORTS / sizeof *SORTS)
static unsigned char *data[2][N];
static void fill(unsigned char *b, size_t n, unsigned seed) { for (size_t i = 0; i < n; i++) b[i] = (unsigned char)(seed * 37 + i * 7 + (i >> 9)); }
static void make(const sort *s)
{
	for (int i = 0; i < N; i++)
		for (int k = 0; k < 2; k++) {
			size_t n = k ? s->is[i] : s->was[i];

			free(data[k][i]); data[k][i] = malloc(n + 1); fill(data[k][i], n, k && !(s->same2 && i == 2) ? 91u + (unsigned)i : 5u + (unsigned)i);
		}
}
static bool save_steps(const char *root, wholesave *w, const sort *s, bool stop)
{
	wholesave_file f[N];

	for (int i = 0; i < N; i++) f[i] = (wholesave_file){ REL[i], data[1][i], s->is[i] };
	if (!wholesave_copy(w, root, f, N)) return false;
	if (stop) return true;
	return wholesave_count(w) && wholesave_put(w) && wholesave_done(w);
}
/* 0 the one before, 1 the new one, -1 neither */
static int which(const char *root, const sort *s)
{
	bool is[2] = { true, true };

	for (int i = 0; i < N; i++) {
		char p[600]; size_t n = 0; unsigned char *b;

		snprintf(p, sizeof p, "%s/%s", root, REL[i]); b = slurp(p, &n);
		for (int k = 0; k < 2; k++) {
			size_t want = k ? s->is[i] : s->was[i];

			/* No file of a first save: also when only its name came */
			if (!want) is[k] &= !b || !n; else is[k] &= b && n == want && !memcmp(b, data[k][i], n);
		}
		free(b);
	}
	return is[1] ? 1 : is[0] ? 0 : -1;
}

static void watch(const char *root, const sort *s)
{
	char p[600];

	for (int i = 0; i < nsteps; i++) free(steps[i].b);
	for (int i = 0; i < nbase; i++) free(base[i].b);
	nsteps = nbase = clock_ = syncs = 0; watched = true; memset(grown, 0, sizeof grown);
	for (int i = -1; i < N; i++) {
		struct stat st; int k;

		snprintf(p, sizeof p, "%s/%s", root, i < 0 ? WHOLESAVE_NAME : REL[i]); k = path_id(p);
		if ((base[k].there = !stat(p, &st))) base[k].b = slurp(p, &base[k].n);
	}
	snprintf(p, sizeof p, "%s/SAVEDATA/GAME00", root); { struct stat st; int k = path_id(p); base[k].dir = true; base[k].there = !stat(p, &st); }
	(void)s;
}
/* A file beside of a save long before this one, as it was in the middle of it: on
 * the places that a new one gets, a player having removed that one meanwhile */
static unsigned char *stale; static size_t stale_n;
/* A card as a cut after step `at` can leave it, in `to`: what is out by then, and of the rest what `way` says */
static void cut(const char *root, const char *to, int at, int way)
{
	size_t l = strlen(root); bool name[PATHS];

	blank(to, false);
	for (int i = 0; i < nbase; i++) name[i] = base[i].there;
	for (int i = 0; i < nsteps && steps[i].made < at; i++)
		if (steps[i].kind == NAME && (steps[i].out < at || way == 1 || (way > 1 && roll(2)))) name[steps[i].path] = true;
	for (int pass = 0; pass < 2; pass++)
	for (int i = 0; i < nbase; i++) {
		char p[600]; unsigned char *b; size_t n = base[i].n, room = base[i].n;

		if (base[i].dir != !pass || !name[i] || strlen(base[i].p) < l) continue;
		snprintf(p, sizeof p, "%s%s", to, base[i].p + l);
		if (base[i].dir) { if (strcmp(base[i].p, root) && strchr(base[i].p + l, '/')) mkdir(p, 0777); continue; }
		for (int k = 0; k < nsteps && steps[k].made < at; k++) if (steps[k].path == i && steps[k].kind == WRITE && (size_t)steps[k].at + steps[k].n > room) room = (size_t)steps[k].at + steps[k].n;
		for (int k = 0; k < nsteps && steps[k].made < at; k++) if (steps[k].path == i && steps[k].kind == LENGTH && (size_t)steps[k].at > room) room = (size_t)steps[k].at;
		/* A name in a folder that has none yet: nothing finds it */
		{ char up[600]; struct stat st; snprintf(up, sizeof up, "%s", p); *strrchr(up, '/') = 0; if (stat(up, &st)) continue; }
		b = calloc(1, room + 1); if (base[i].b) memcpy(b, base[i].b, base[i].n);
		for (int k = 0; k < nsteps && steps[k].made < at; k++) {
			step *s = &steps[k]; bool out = s->out < at; int part = 0;

			if (s->path != i || s->kind == NAME) continue;
			if (!out) { if (way == 0) continue; if (way > 1) { part = (int)roll(5); if (part == 0) continue; } }
			if (s->kind == LENGTH) { if ((size_t)s->at > n) memset(b + n, 0, (size_t)s->at - n); n = (size_t)s->at; continue; }
			if ((size_t)s->at > n) memset(b + n, way > 1 && roll(2) ? 0xA5 : 0, (size_t)s->at - n);
			if (!i && !out && way > 1 && (size_t)s->at > n && n < stale_n && roll(2)) memcpy(b + n, stale + n, stale_n - n < (size_t)s->at - n ? stale_n - n : (size_t)s->at - n);
			size_t had = n;                     /* below it the file has its places, with what it had there */
			if ((size_t)s->at + s->n > n) n = (size_t)s->at + s->n;
			if (part == 1) memset(b + s->at, 0, s->n);                        /* its length alone */
			else if (part == 2) {                                             /* and what was on its places */
				memset(b + s->at, 0xA5, s->n);
				size_t from = had > (size_t)s->at ? had : (size_t)s->at, to = n < stale_n ? n : stale_n;

				if (!i && from < to) memcpy(b + from, stale + from, to - from);
			}
			else if (part == 3 && s->n > 512) memcpy(b + s->at, s->b, (1 + roll((unsigned)(s->n / 512))) * 512 > s->n ? s->n : 512);
			else memcpy(b + s->at, s->b, s->n);
		}
		spill(p, b, n); free(b);
	}
}

static int bad, cuts;
static bool row(bool good, const char *fmt, const char *a, long n) { printf(good ? "  ok   " : "  FAIL "); printf(fmt, a, n); printf("\n"); bad += !good; return good; }

/* The save `s` cut at every step, WAYS times each; with `deep` the next start cut too. The number of cuts that lost it */
#define WAYS 12
static int all_cuts(const sort *s, bool deep, bool *done_ok)
{
	char root[400], c1[400], c2[400]; wholesave w; int lost = 0, from[2] = { 0, 0 };

	snprintf(root, sizeof root, "%s/play", card); snprintf(c1, sizeof c1, "%s/cut", card); snprintf(c2, sizeof c2, "%s/again", card);
	watched = false; blank(root, false); ahead = 0;
	if (!stale) {   /* the same save, with neither its old bytes nor its new ones */
		sort x = SORTS[0]; char p[600];

		make(&x); for (int i = 0; i < N; i++) fill(data[1][i], x.is[i], 150);
		if (!save_steps(root, &w, &x, true) || !wholesave_count(&w)) return -1;
		wholesave_close(&w); snprintf(p, sizeof p, "%s/" WHOLESAVE_NAME, root); stale = slurp(p, &stale_n); blank(root, false);
	}
	make(s);
	if (s->before) {   /* a longer save of another game went before: the file beside is there, and not empty */
		static unsigned char other[90000]; wholesave_file f = { "SAVEDATA/OTHER01/DATA.BIN", other, sizeof other };

		fill(other, sizeof other, 200);
		if (!wholesave_copy(&w, root, &f, 1) || !wholesave_count(&w) || !wholesave_put(&w) || !wholesave_done(&w)) return -1;
	}
	for (int i = 0; i < N; i++) if (s->was[i]) { char p[600]; snprintf(p, sizeof p, "%s/SAVEDATA/GAME00", root); mkdir(p, 0777); snprintf(p, sizeof p, "%s/%s", root, REL[i]); spill(p, data[0][i], s->was[i]); }
	watch(root, s);
	if (!save_steps(root, &w, s, false)) return -1;
	watched = false;
	for (int at = 0; at <= clock_; at++) for (int way = 0; way < WAYS; way++) {
		static step kept[STEPS]; static __typeof__(base[0]) kept_base[PATHS]; int kn, kb, kc, r;
		cut(root, c1, at, way); cuts++;
		if (deep && way % 4 == 3) {   /* the next start, cut too */
			memcpy(kept, steps, sizeof kept); memcpy(kept_base, base, sizeof base); kn = nsteps; kb = nbase; kc = clock_;
			memset(steps, 0, sizeof steps); memset(base, 0, sizeof base); nsteps = nbase = 0;
			twin(c1, c2); watch(c2, s); wholesave_mend(c2); watched = false;
			for (int a2 = 0; a2 <= clock_; a2++) {
				char c3[400];

				snprintf(c3, sizeof c3, "%s/third", card); cut(c2, c3, a2, a2 % 3 == 0 ? 0 : a2 % 3 == 1 ? 1 : 2); cuts++;
				wholesave_mend(c3); r = which(c3, s); from[r > 0] += r >= 0;
				if (r < 0) lost++;
			}
			for (int i = 0; i < nsteps; i++) free(steps[i].b);
			for (int i = 0; i < nbase; i++) free(base[i].b);
			memcpy(steps, kept, sizeof kept); memcpy(base, kept_base, sizeof base); nsteps = kn; nbase = kb; clock_ = kc;
		}
		wholesave_mend(c1); r = which(c1, s);
		if (r < 0 || (at == clock_ && r != 1)) { lost++; if (at == clock_ && done_ok) *done_ok = false; }
		else from[r]++;
	}
	lost += ahead;
	if (!lost && (!from[0] || !from[1])) return -2;   /* a run that saw one of the two alone looked at nothing */
	return lost;
}

int main(int argc, char **argv)
{
	char root[400], p[600]; wholesave w; int total = 0;

	if (argc == 3 && !strcmp(argv[1], "--mend")) { memset(fd_path, -1, sizeof fd_path); return wholesave_mend(argv[2]) < 0; }
	if (argc > 1) rnd = (unsigned)atoi(argv[1]) + 1;
	snprintf(card, sizeof card, "%s/wholesave.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
	if (!mkdtemp(card)) return 2;
	memset(fd_path, -1, sizeof fd_path);
	snprintf(root, sizeof root, "%s/play", card);
	for (int i = 0; i < SORTS_N; i++) {
		bool end = true; int was = cuts, lost = all_cuts(&SORTS[i], true, &end);

		row(!lost, "%s: a cut at every step, and one at the next start: the one before or the new one, whole (%ld cuts)", SORTS[i].what, cuts - was);
		if (lost) printf("         lost in %d\n", lost);
		row(end, "%s: said to be done, it is the new one", SORTS[i].what, 0);
	}
	/* Each fsync a lie in turn: some cut has to lose the save, else that one is not needed */
	for (int i = 0; i < SORTS_N; i++) {
		int all, red = 0, idle = 0; char which_[80] = "";

		if (all_cuts(&SORTS[i], false, NULL)) { row(false, "%s: the run without a lie", SORTS[i].what, 0); continue; }
		all = syncs;
		for (int k = 1; k <= all; k++) {
			int l; lie = k; l = all_cuts(&SORTS[i], false, NULL); lie = 0;
			if (l > 0) red++; else { idle++; snprintf(which_ + strlen(which_), sizeof which_ - strlen(which_), " %d", k); }
		}
		total += red;
		/* The last one has a row of its own below. And where another fsync does the same here: a new file beside has its
		 * empty heads out first (no old save to lose), and the folder over the root, which this card has; a file that
		 * has not grown and is synced before one that has brings the table with it */
		bool ok = idle <= 1 + (SORTS[i].before ? 0 : 3) + (i == 4);
		bad += !ok;
		printf("  %s   %s: %d fsyncs, red without each of %d%s%s\n", ok ? "ok" : "FAIL", SORTS[i].what, all, red, idle ? "; no cut here needs number" : "", which_);
	}
	/* A full card: at each write, and by what the free room says */
	for (int i = 0; i < SORTS_N; i++) {
		const sort *s = &SORTS[i]; int k, kept = 0, half = 0, lost = 0;

		for (k = 1; k < 40; k++) {
			bool ok; int r;

			make(s); blank(root, s->was[0]);
			for (int j = 0; j < N; j++) if (s->was[j]) { snprintf(p, sizeof p, "%s/%s", root, REL[j]); spill(p, data[0][j], s->was[j]); }
			fail_write = k; fail_with = ENOSPC; ok = save_steps(root, &w, s, false); if (!ok) wholesave_close(&w);
			if (fail_write) { fail_write = 0; if (!ok) lost++; break; }
			r = which(root, s);
			if (ok) lost++;
			else if (r == 0) kept++;
			else {   /* stopped in the save's own files: the next save, or the next start, makes it whole first */
				half++;
				if (wholesave_mend(root) < 0 || which(root, s) != 1) lost++;
			}
			if (!save_steps(root, &w, s, false) || which(root, s) != 1) lost++;
		}
		row(!lost && kept && k > 3, "%s: a full card at each of its writes: the one before stays, and later the new one goes (%ld)", s->what, k - 1);
		(void)half;
	}
	{
		const sort *s = &SORTS[2]; struct stat st;

		make(s); blank(root, true);
		for (int j = 0; j < N; j++) { snprintf(p, sizeof p, "%s/%s", root, REL[j]); spill(p, data[0][j], s->was[j]); }
		no_room = true; row(!save_steps(root, &w, s, false) && errno == ENOSPC && which(root, s) == 0, "%s: no room to grow: nothing touched", "a card nearly full", 0); no_room = false;
		snprintf(p, sizeof p, "%s/" WHOLESAVE_NAME, root); row(!stat(p, &st) && st.st_size <= WHOLESAVE_DATA, "%s: and the room it took is given back", "a card nearly full", 0);
	}
	/* The save changed later by who knows nothing of the copy, or taken from another handheld: it stays */
	for (int k = 0; k < 2; k++) {
		const sort *s = &SORTS[0]; struct timeval t[2]; int r;

		make(s); blank(root, true);
		for (int j = 0; j < N; j++) { snprintf(p, sizeof p, "%s/%s", root, REL[j]); spill(p, data[0][j], s->was[j]); }
		row(save_steps(root, &w, s, true) && wholesave_count(&w), "%s", "a save copied, and the power gone", 0); wholesave_close(&w);
		gettimeofday(&t[0], NULL); t[0].tv_sec += k ? 3600 : 2; t[1] = t[0]; snprintf(p, sizeof p, "%s/%s", root, REL[1]); utimes(p, t);
		r = wholesave_mend(root);
		if (k) row(r == 0 && which(root, s) == 0 && wholesave_mend(root) == 0 && which(root, s) == 0, "%s", "an hour later a file of it is written: that one stays, and the copy is dropped", 0);
		else row(r == 1 && which(root, s) == 1 && wholesave_mend(root) == 0, "%s", "two seconds: it is the cut's own, and the save is made whole, once", 0);
	}
	{   /* Once done, the copy is no save's any more: the last fsync is for this */
		const sort *s = &SORTS[0]; char to[400]; int r[2], last = 0;

		for (int k = 0; k < 2; k++) {
			make(s); watched = false; blank(root, true);
			for (int j = 0; j < N; j++) { snprintf(p, sizeof p, "%s/%s", root, REL[j]); spill(p, data[0][j], s->was[j]); }
			watch(root, s); lie = k ? last : 0; if (!save_steps(root, &w, s, false)) bad++;
			watched = false; lie = 0; last = syncs; snprintf(to, sizeof to, "%s/cut", card); cut(root, to, clock_, 0);
			snprintf(p, sizeof p, "%s/%s", to, REL[1]); spill(p, "another handheld's", 18);
			r[k] = wholesave_mend(to); { size_t n; unsigned char *b = slurp(p, &n); if (r[k] || n != 18) r[k] = 1; free(b); }
		}
		row(!r[0] && r[1], "%s", "a save that came from another handheld after it was done stays, and by the last fsync alone", 0);
	}
	{   /* The same save once more: none of its files is written */
		const sort *s = &SORTS[0]; struct timeval t[2] = { { 1000000000, 0 }, { 1000000000, 0 } }; struct stat st; bool ok;

		make(s); blank(root, true);
		for (int j = 0; j < N; j++) { snprintf(p, sizeof p, "%s/%s", root, REL[j]); spill(p, data[1][j], s->is[j]); utimes(p, t); }
		ok = save_steps(root, &w, s, false) && w.fd < 0 && which(root, s) == 1;
		for (int j = 0; j < N; j++) { snprintf(p, sizeof p, "%s/%s", root, REL[j]); ok &= !stat(p, &st) && st.st_mtime == 1000000000; }
		row(ok, "%s", "the same save once more: none of its files is written", 0);
	}
	{   /* A head from a card names nothing outside */
		static const char *const OUT[] = { "../x", "/x", "a/../../x", "a//x", "", ".", "a/." }; int took = 0; wholesave_file f = { NULL, "x", 1 };

		for (size_t i = 0; i < sizeof OUT / sizeof *OUT; i++) { f.rel = OUT[i]; if (wholesave_copy(&w, root, &f, 1)) { took++; wholesave_close(&w); } }
		row(!took, "%s", "no name outside the folder is taken", 0);
	}
	for (int i = 0; i < 4; i++) { static const char *const D[] = { "play", "cut", "again", "third" }; snprintf(p, sizeof p, "%s/%s", card, D[i]); blank(p, false);
		snprintf(root, sizeof root, "%s/SAVEDATA", p); rmdir(root); rmdir(p); }
	rmdir(card);
	(void)total;
	if (bad) printf("wholesave-check: %d failed\n", bad); else printf("wholesave-check: all ok, %d cuts\n", cuts);
	return bad != 0;
}
