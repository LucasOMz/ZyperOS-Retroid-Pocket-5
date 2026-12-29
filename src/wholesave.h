/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
#ifndef ZYPEROS_WHOLESAVE_H
#define ZYPEROS_WHOLESAVE_H
/* A save of one file or more, written over the one before: at every moment
 * the card has one of the two whole.
 *
 * A core that writes a save in place, one file after another, leaves some of
 * the new one and some of the old one when the power goes in between. So all
 * that is new goes into one file beside the saves first, WHOLESAVE_NAME:
 *
 *   copy    the new files into it, one after another. Nothing of the save is
 *           touched. A full card ends it here
 *   count   its head, with the names, lengths and sums, and all of it out on
 *           the card. From here on the new save counts
 *   put     the save's own files written over, in place
 *   done    those out on the card, then the head emptied, that out too
 *
 *   mend    at a start: a head whose sums are right belongs to a save that a
 *           cut stopped after "count", and it is put again. Any other head
 *           is one that never counted, and the save before is untouched
 *
 * No file is renamed and none is removed. On FAT32 and exFAT a rename is more
 * than one write to the card, and a cut inside it can leave both names on one
 * data, or neither (src/leftover.h); a removal gives places free that a name
 * on the card may still have after a cut. So the file beside stays, and the
 * next save writes over it: it is as long as the longest save was. Its name
 * is one that Sync leaves alone, now and in every version before.
 *
 * The files themselves are what they always were: any version reads them.
 *
 * mk/patches/ppsspp-save-whole.patch and mk/patches/fake08-save-whole.patch
 * have this file as it is here, for their cores (check-wholesave compares).
 * C and C++, POSIX only. */

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define WHOLESAVE_NAME  ".save.zyperos-new"
#define WHOLESAVE_FILES 15
#define WHOLESAVE_REL   240
#define WHOLESAVE_ROOT  1024
#define WHOLESAVE_HEAD  4096                /* one head's room; there are two */
#define WHOLESAVE_DATA  (2 * WHOLESAVE_HEAD)
#define WHOLESAVE_BUF   16384
/* A file of the save written this long after its copy is a later one, by a
 * version that knows nothing of the copy or by another handheld: it stays */
#define WHOLESAVE_LATER 120

/* One file of the save: its path below the root, and what is to be in it */
typedef struct {
	const char *rel;
	const void *data;
	size_t len;
} wholesave_file;

typedef struct {
	char magic[8];
	uint32_t n, spare;
	int64_t at;                         /* when it was made, unix seconds */
	struct {
		uint64_t len, sum;
		char rel[WHOLESAVE_REL];
	} f[WHOLESAVE_FILES];
	uint64_t sum;                       /* of all before it */
} wholesave_head;

typedef struct {
	int fd;                             /* the file beside; -1 nothing to do */
	bool made;                          /* it was not there before */
	bool grew;                          /* a file here has, since the last fsync */
	int slot;                           /* where its head goes */
	int out[WHOLESAVE_FILES];           /* the save's files, open since "put" */
	bool named[WHOLESAVE_FILES];        /* its name is new */
	size_t up[WHOLESAVE_FILES];         /* how long the path is of the first folder made for it, 0 none */
	char root[WHOLESAVE_ROOT];
	wholesave_head head;
} wholesave;

static inline uint64_t wholesave_sum(uint64_t h, const void *data, size_t n)
{
	const unsigned char *p = (const unsigned char *)data;

	while (n--) h = (h ^ *p++) * 1099511628211ull;
	return h;
}
#define WHOLESAVE_SUM0 14695981039346656037ull

static inline bool wholesave_write(int fd, const void *data, size_t n, off_t at)
{
	const char *p = (const char *)data;

	while (n) {
		ssize_t w = pwrite(fd, p, n, at);

		if (w < 0 && errno == EINTR) continue;
		if (w <= 0) {
			if (!w) errno = ENOSPC;
			return false;
		}
		p += w;
		at += w;
		n -= (size_t)w;
	}
	return true;
}

static inline bool wholesave_read(int fd, void *data, size_t n, off_t at)
{
	char *p = (char *)data;

	while (n) {
		ssize_t r = pread(fd, p, n, at);

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) return false;
		p += r;
		at += r;
		n -= (size_t)r;
	}
	return true;
}

/* A path below the root and nowhere else: a head comes from a card */
static inline bool wholesave_below(const char *rel)
{
	size_t l = strnlen(rel, WHOLESAVE_REL);
	const char *p = rel;

	if (!l || l == WHOLESAVE_REL || *rel == '/') return false;
	for (;;) {
		size_t k = strcspn(p, "/");

		if (!k || (k == 1 && p[0] == '.') || (k == 2 && p[0] == '.' && p[1] == '.')) return false;
		if (!p[k]) return true;
		p += k + 1;
	}
}

static inline bool wholesave_path(char *out, const char *root, const char *rel)
{
	if (snprintf(out, WHOLESAVE_ROOT + WHOLESAVE_REL, "%s/%s", root, rel) < WHOLESAVE_ROOT + WHOLESAVE_REL) return true;
	errno = ENAMETOOLONG;
	return false;
}

/* A folder's names out on the card */
static inline bool wholesave_folder(const char *dir)
{
	int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC), r, err;

	if (fd < 0) return false;
	r = fsync(fd);
	err = errno;
	close(fd);
	errno = err;
	return !r;
}

/* Before the fsync of a file that has grown. Linux writes a FAT32's or exFAT's
 * table of the places in use after the entry of the file that is synced: cut
 * in between, the file is on places that count as free, and the next save can
 * get the same ones, or finds the card shut. A folder's fsync writes that
 * table and no file's entry, so it goes first. No answer to it is no fault */
static inline void wholesave_places(wholesave *w)
{
	if (w->grew && !wholesave_folder(w->root)) { }
	w->grew = false;
}

/* Before a file of `size` bytes grows. A cut after wholesave_places leaves it
 * more places on a FAT32 card than its length has, and Linux shuts the card
 * when such a file grows. Cut to the length it has, it gives them back */
static inline void wholesave_grows(int fd, off_t size)
{
	if (size && ftruncate(fd, size)) { }
}

static inline void wholesave_close(wholesave *w)
{
	int i, err = errno;

	for (i = 0; i < WHOLESAVE_FILES; i++) {
		if (w->out[i] >= 0) close(w->out[i]);
		w->out[i] = -1;
	}
	if (w->fd >= 0) close(w->fd);       /* and its lock with it */
	w->fd = -1;
	errno = err;
}

/* Both heads emptied: no save waits */
static inline bool wholesave_blank(int fd)
{
	static const char none[WHOLESAVE_DATA] = { 0 };

	return wholesave_write(fd, none, sizeof none, 0);
}
static inline bool wholesave_empty(int fd) { return wholesave_blank(fd) && !fsync(fd); }

/* The head in `slot`, true when it and all the data it names are whole */
static inline bool wholesave_head_ok(int fd, int slot, wholesave_head *h)
{
	char b[WHOLESAVE_BUF];
	off_t at = WHOLESAVE_DATA;
	uint32_t i;

	if (!wholesave_read(fd, h, sizeof *h, (off_t)slot * WHOLESAVE_HEAD) || memcmp(h->magic, "ZYSAVE1\n", 8) ||
	    !h->n || h->n > WHOLESAVE_FILES || h->sum != wholesave_sum(WHOLESAVE_SUM0, h, offsetof(wholesave_head, sum)))
		return false;
	for (i = 0; i < h->n; i++) {
		uint64_t sum = WHOLESAVE_SUM0, left = h->f[i].len;

		if (!wholesave_below(h->f[i].rel)) return false;
		while (left) {
			size_t k = left < sizeof b ? (size_t)left : sizeof b;

			if (!wholesave_read(fd, b, k, at)) return false;
			sum = wholesave_sum(sum, b, k);
			at += (off_t)k;
			left -= k;
		}
		if (sum != h->f[i].sum) return false;
	}
	return true;
}

/* w->head into its slot, and the whole file out on the card */
static inline bool wholesave_count(wholesave *w)
{
	char up[WHOLESAVE_ROOT + 4];

	if (w->fd < 0) return true;
	wholesave_places(w);
	w->head.sum = wholesave_sum(WHOLESAVE_SUM0, &w->head, offsetof(wholesave_head, sum));
	if (!wholesave_write(w->fd, &w->head, sizeof w->head, (off_t)w->slot * WHOLESAVE_HEAD) || fsync(w->fd)) return false;
	if (!w->made) return true;
	/* Its name is out since wholesave_places, and the root's own with this */
	snprintf(up, sizeof up, "%s/..", w->root);
	return wholesave_folder(up);
}

/* The folders of `rel`, those that are not there made; *up as in wholesave */
static inline bool wholesave_folders(const char *root, const char *rel, size_t *up)
{
	char dir[WHOLESAVE_ROOT + WHOLESAVE_REL];
	size_t l = strlen(root) + 1;
	char *p;

	if (!wholesave_path(dir, root, rel)) return false;
	for (p = dir + l; (p = strchr(p, '/')); *p++ = '/') {
		*p = '\0';
		if (!mkdir(dir, 0777)) *up = *up ? *up : strlen(dir);
		else if (errno != EEXIST) return false;
	}
	return true;
}

/* The save's own files written over with what the file beside has. They stay
 * open, and are not known to be on the card before wholesave_done */
static inline bool wholesave_put(wholesave *w)
{
	char p[WHOLESAVE_ROOT + WHOLESAVE_REL], b[WHOLESAVE_BUF];
	off_t at = WHOLESAVE_DATA;
	struct stat st;
	uint32_t i;

	if (w->fd < 0) return true;
	for (i = 0; i < w->head.n; i++) {
		uint64_t left = w->head.f[i].len;
		off_t to = 0;
		int fd;

		if (!wholesave_path(p, w->root, w->head.f[i].rel) ||
		    !wholesave_folders(w->root, w->head.f[i].rel, &w->up[i])) return false;
		/* Not emptied: its places on the card stay its own */
		fd = open(p, O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
		if (fd < 0 && errno == ENOENT) {
			fd = open(p, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0666);
			w->named[i] = true;
		}
		if (fd < 0) return false;
		w->out[i] = fd;
		if (fstat(fd, &st)) return false;
		if (left > (uint64_t)st.st_size) {
			wholesave_grows(fd, st.st_size);
			w->grew = true;
		}
		while (left) {
			size_t k = left < sizeof b ? (size_t)left : sizeof b;

			if (!wholesave_read(w->fd, b, k, at)) {
				errno = EIO;
				return false;
			}
			if (!wholesave_write(fd, b, k, to)) return false;
			at += (off_t)k;
			to += (off_t)k;
			left -= k;
		}
		if (fstat(fd, &st) || (st.st_size != to && ftruncate(fd, to))) return false;
	}
	return true;
}

/* The save's files out on the card, then the head emptied. Closes `w`. False
 * with the head as it is: the next start puts the save again */
static inline bool wholesave_done(wholesave *w)
{
	char dir[WHOLESAVE_ROOT + WHOLESAVE_REL], last[WHOLESAVE_ROOT + WHOLESAVE_REL] = "";
	bool ok = true;
	uint32_t i;

	if (w->fd < 0) return true;
	wholesave_places(w);
	for (i = 0; ok && i < w->head.n; i++) ok = !fsync(w->out[i]);
	for (i = 0; ok && i < w->head.n; i++) {
		if (!w->named[i]) continue;
		/* The folder that names it, once for all that it names now, and
		 * above it each one that names a folder made for it */
		ok = wholesave_path(dir, w->root, w->head.f[i].rel);
		*strrchr(dir, '/') = '\0';
		if (ok && strcmp(dir, last)) ok = wholesave_folder(dir);
		snprintf(last, sizeof last, "%s", dir);
		while (ok && w->up[i] && strlen(dir) >= w->up[i]) {
			*strrchr(dir, '/') = '\0';
			ok = wholesave_folder(dir);
		}
	}
	ok = ok && wholesave_empty(w->fd);
	wholesave_close(w);
	return ok;
}

/* Whether the file at `path` has these bytes and no others */
static inline bool wholesave_same(const char *path, const void *data, size_t len)
{
	char b[WHOLESAVE_BUF];
	const char *p = (const char *)data;
	struct stat st;
	size_t at = 0;
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	bool same = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && (uint64_t)st.st_size == len;

	while (same && at < len) {
		size_t k = len - at < sizeof b ? len - at : sizeof b;

		same = wholesave_read(fd, b, k, (off_t)at) && !memcmp(b, p + at, k);
		at += k;
	}
	if (fd >= 0) close(fd);
	return same;
}

/* A save that waits in the open file beside, put. 1 when there was one, 0 when there was none
 * or a later one is there, -1 with errno when it could not be: it waits on.
 * `w` has root and fd, and keeps them */
static inline int wholesave_mend_open(wholesave *w)
{
	char p[WHOLESAVE_ROOT + WHOLESAVE_REL];
	wholesave_head h[2];
	bool ok[2];
	int64_t now = (int64_t)time(NULL);
	struct stat st;
	int s, keep = w->fd;
	uint32_t i;

	for (s = 0; s < 2; s++) ok[s] = wholesave_head_ok(keep, s, &h[s]);
	if (!ok[0] && !ok[1]) return 0;
	s = !ok[0] || (ok[1] && h[1].at > h[0].at);
	for (i = 0; i < h[s].n; i++)
		if (wholesave_path(p, w->root, h[s].f[i].rel) && !stat(p, &st) &&
		    (int64_t)st.st_mtime > h[s].at + WHOLESAVE_LATER)
			return wholesave_empty(keep) ? 0 : -1;
	/* In the other place, with the time of now: a second cut finds the files
	 * that are written here no later than it */
	w->head = h[s];
	if (now > w->head.at) w->head.at = now;
	w->slot = !s;
	w->made = false;
	if (!wholesave_count(w) || !wholesave_put(w)) return -1;
	/* wholesave_done closes: a second number for the same open file */
	w->fd = dup(keep);
	if (w->fd < 0) {
		w->fd = keep;
		return -1;
	}
	s = wholesave_done(w) ? 1 : -1;
	w->fd = keep;
	return s;
}

static inline void wholesave_start(wholesave *w, const char *root)
{
	int i;

	memset(w, 0, sizeof *w);
	w->fd = -1;
	for (i = 0; i < WHOLESAVE_FILES; i++) w->out[i] = -1;
	snprintf(w->root, sizeof w->root, "%s", root);
}

/* The `n` files of a new save into the file beside those of `root`, a folder
 * that is there. Nothing when the save has all of it already; else all of
 * them, so that the files of one save have one time. Nothing of the save is
 * touched. False with errno when it does not fit, or could not be: `w` is
 * closed then, and the save before is as it was */
static inline bool wholesave_copy(wholesave *w, const char *root, const wholesave_file *f, int n)
{
	char p[WHOLESAVE_ROOT + WHOLESAVE_REL];
	uint64_t more = 0, unit, all = WHOLESAVE_DATA;
	off_t at = WHOLESAVE_DATA, was;
	struct statvfs fs;
	struct stat st;
	bool same = true;
	int i, err;

	wholesave_start(w, root);
	if (strlen(root) >= WHOLESAVE_ROOT || n > WHOLESAVE_FILES) {
		errno = ENAMETOOLONG;
		return false;
	}
	if (!wholesave_path(p, root, WHOLESAVE_NAME)) return false;
	w->fd = open(p, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (w->fd < 0 && errno == ENOENT) {
		w->fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0666);
		w->made = true;
	}
	if (w->fd < 0) return false;
	/* Its places can have been another such file's, whose head is then there
	 * until they are written: no byte of a save before the empty heads are out */
	if (w->made && !wholesave_blank(w->fd)) goto no;
	w->grew = w->made;
	wholesave_places(w);
	if (w->made && fsync(w->fd)) goto no;
	/* One save at a time. And one that a cut or a full card stopped goes first */
	while (flock(w->fd, LOCK_EX))
		if (errno != EINTR) goto no;
	{
		bool made = w->made;

		if (wholesave_mend_open(w) < 0) goto no;
		w->made = made;
	}
	if (fstat(w->fd, &st)) goto no;
	was = st.st_size;
	for (i = 0; i < n; i++) all += f[i].len;
	if (all > (uint64_t)was) wholesave_grows(w->fd, was);
	unit = st.st_blksize > 0 ? (uint64_t)st.st_blksize : 4096;   /* on FAT32 and exFAT a place of the card */
	memset(&w->head, 0, sizeof w->head);
	memset(w->named, 0, sizeof w->named);
	memset(w->up, 0, sizeof w->up);
	memcpy(w->head.magic, "ZYSAVE1\n", 8);
	w->head.at = (int64_t)time(NULL);
	w->slot = 0;
	for (i = 0; i < n; i++) {
		uint32_t k = w->head.n;
		uint64_t has = 0;

		if (strlen(f[i].rel) >= WHOLESAVE_REL || !wholesave_below(f[i].rel)) {
			errno = EINVAL;
			goto no;
		}
		if (!wholesave_path(p, root, f[i].rel)) goto no;
		same = same && wholesave_same(p, f[i].data, f[i].len);
		if (!stat(p, &st)) has = (uint64_t)st.st_size;
		if (f[i].len > has) more += (f[i].len + unit - 1) / unit - (has + unit - 1) / unit;
		snprintf(w->head.f[k].rel, WHOLESAVE_REL, "%s", f[i].rel);
		w->head.f[k].len = f[i].len;
		w->head.f[k].sum = wholesave_sum(WHOLESAVE_SUM0, f[i].data, f[i].len);
		if (!wholesave_write(w->fd, f[i].data, f[i].len, at)) goto full;
		at += (off_t)f[i].len;
		w->head.n++;
	}
	if (same) {                             /* nothing new: it never counts */
		wholesave_close(w);
		return true;
	}
	w->grew = at > was;
	/* What the save's files grow by has to fit too, before one is touched. Not
	 * asked for nothing: the first answer after a mount can read a FAT32 card's whole table */
	if (more && fstatvfs(w->fd, &fs)) goto no;
	if (more && (uint64_t)fs.f_bavail * fs.f_frsize < (more + 8) * unit) {
		errno = ENOSPC;
		goto full;
	}
	return true;
full:
	err = errno;
	if (ftruncate(w->fd, was)) { }          /* a full card gets back what this took */
	errno = err;
no:
	wholesave_close(w);
	return false;
}

/* At a start, with no game running: a save below `root` that a cut stopped is
 * made whole. As wholesave_mend_open; 0 too when a game saves just now */
static inline int wholesave_mend(const char *root)
{
	char p[WHOLESAVE_ROOT + WHOLESAVE_REL];
	wholesave w;
	int r = 0;

	wholesave_start(&w, root);
	if (strlen(root) >= WHOLESAVE_ROOT || !wholesave_path(p, root, WHOLESAVE_NAME)) return -1;
	w.fd = open(p, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (w.fd < 0) return errno == ENOENT || errno == ENOTDIR ? 0 : -1;
	if (!flock(w.fd, LOCK_EX | LOCK_NB)) r = wholesave_mend_open(&w);
	else if (errno != EWOULDBLOCK) r = -1;
	wholesave_close(&w);
	return r;
}

#endif
