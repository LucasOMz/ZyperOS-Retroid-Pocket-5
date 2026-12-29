/* SPDX-License-Identifier: GPL-3.0-only */
/* A port's own libraries that cannot load here: src/portown.h */
#include "portown.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "card2io.h"
#include "portinfo.h"

/* As far down as a port's libraries are looked for: "folder/lib/aarch64/x" is
 * two folders below its own. PortMaster's 1,107 arm64 ports have none lower */
#define DEEP 3
/* More of either is a port that is not read: with a part of its libraries
 * unread, one that is there would count as missing */
#define MAX_FILES 512
#define MAX_ENTRIES 20000
#define MAX_NEEDS 96

typedef struct {
	char *path;              /* the file */
	const char *name;        /* its last part: what the loader opens it by */
	int bits;                /* 64 or 32; 0 for one that could not be read; OTHER */
	char *needs[MAX_NEEDS];  /* DT_NEEDED */
	int nneeds;
	const char *asks;        /* what nobody has, once it surely cannot load */
} own_lib;
#define OTHER (-1)               /* a program's or library's for another system */

typedef struct {
	own_lib lib[MAX_FILES];
	int n, entries;
	bool over;               /* more than are read */
	bool weston;
} own_port;

static uint64_t rd(const unsigned char *p, int bytes)
{
	uint64_t v = 0;
	int i;

	for (i = bytes - 1; i >= 0; i--) v = v << 8 | p[i];
	return v;
}

static bool at(int fd, void *buf, size_t n, uint64_t off)
{
	return off < (uint64_t)1 << 40 && pread(fd, buf, n, (off_t)off) == (ssize_t)n;
}

/* Where in the file the address `v` is, from the segments that are loaded */
static bool in_file(const unsigned char *ph, int count, size_t one, bool wide, uint64_t v, uint64_t *off)
{
	int i;

	for (i = 0; i < count; i++, ph += one) {
		uint64_t from = wide ? rd(ph + 16, 8) : rd(ph + 8, 4);
		uint64_t size = wide ? rd(ph + 32, 8) : rd(ph + 16, 4);

		if (rd(ph, 4) != 1 || v < from || v - from >= size) continue;    /* PT_LOAD */
		*off = (wide ? rd(ph + 8, 8) : rd(ph + 4, 4)) + (v - from);
		return true;
	}
	return false;
}

/* What the file asks for, read as the loader reads it: its segments, its
 * dynamic table, the names. OTHER is a computer's, and one that asks for
 * another C library than this system's: Android's (libc.so), which a port
 * loads with a loader of its own */
static void read_lib(own_lib *l)
{
	unsigned char h[64], ph[56 * 32], dyn[16 * 512];
	uint64_t phoff, doff = 0, dsize = 0, strtab = 0, str;
	uint64_t name[MAX_NEEDS];
	size_t one, step, k;
	int count, i, n = 0, bits;
	bool wide, ours = false, other = false;
	int fd = card2io_open(l->path, O_RDONLY | O_CLOEXEC, 0);

	if (fd < 0) return;
	if (!at(fd, h, 52, 0) || memcmp(h, "\177ELF", 4) || h[5] != 1) goto out;
	wide = h[4] == 2;
	if (rd(h + 18, 2) != (wide ? 183u : 40u)) { l->bits = OTHER; goto out; }
	if (wide && !at(fd, h, 64, 0)) goto out;
	bits = wide ? 64 : 32;
	phoff = wide ? rd(h + 32, 8) : rd(h + 28, 4);
	one = (size_t)rd(h + (wide ? 54 : 42), 2);
	count = (int)rd(h + (wide ? 56 : 44), 2);
	if (one != (wide ? 56u : 32u) || count < 1 || count > 32 || !at(fd, ph, one * (size_t)count, phoff)) goto out;
	for (i = 0; i < count; i++) {
		const unsigned char *p = ph + one * (size_t)i;

		if (rd(p, 4) != 2) continue;                                      /* PT_DYNAMIC */
		doff = wide ? rd(p + 8, 8) : rd(p + 4, 4);
		dsize = wide ? rd(p + 32, 8) : rd(p + 16, 4);
	}
	if (!dsize) goto out;
	if (dsize > sizeof dyn) dsize = sizeof dyn;
	if (!at(fd, dyn, (size_t)dsize, doff)) goto out;
	step = wide ? 16 : 8;
	for (k = 0; k + step <= dsize; k += step) {
		uint64_t tag = rd(dyn + k, (int)step / 2), v = rd(dyn + k + step / 2, (int)step / 2);

		if (!tag) break;
		if (tag == 5) strtab = v;                                          /* DT_STRTAB */
		if (tag != 1) continue;                                            /* DT_NEEDED */
		if (n == MAX_NEEDS) goto out;
		name[n++] = v;
	}
	if (!n || !in_file(ph, count, one, wide, strtab, &str)) goto out;
	for (i = 0; i < n; i++) {
		char s[128];
		ssize_t got = name[i] < (uint64_t)1 << 32 ? pread(fd, s, sizeof s, (off_t)(str + name[i])) : -1;

		if (got <= 0 || !memchr(s, '\0', (size_t)got) || !(l->needs[i] = strdup(s))) goto out;
		l->nneeds = i + 1;
		if (!strcmp(s, "libc.so.6")) ours = true;
		if (!strncmp(s, "libc.so", 7) || !strncmp(s, "libc.musl", 9)) other = true;
	}
	if (ours) l->bits = bits;
	else if (other) l->bits = OTHER;
out:
	close(fd);
}

/* Every library's name in `path` and the folders below it. Their files are
 * read only when one of them may give way */
static void walk(own_port *p, const char *path, int deep)
{
	DIR *d = card2io_opendir(path);
	struct dirent *e;

	if (!d) return;
	while (!p->over && (e = readdir(d))) {
		char sub[1024];
		struct stat st;
		bool lib = strstr(e->d_name, ".so") != NULL;

		if (e->d_name[0] == '.') continue;
		if (++p->entries > MAX_ENTRIES) { p->over = true; break; }
		if (!lib && (deep == DEEP || (e->d_type != DT_DIR && e->d_type != DT_UNKNOWN))) continue;
		if (snprintf(sub, sizeof sub, "%s/%s", path, e->d_name) >= (int)sizeof sub ||
		    card2io_lstat(sub, &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) {
			if (deep < DEEP) walk(p, sub, deep + 1);
		} else if (lib) {
			own_lib *l = &p->lib[p->n];

			if (p->n == MAX_FILES) { p->over = true; break; }
			if (!(l->path = strdup(sub))) { p->over = true; break; }
			l->name = strrchr(l->path, '/') + 1;
			p->n++;
		}
	}
	closedir(d);
}

/* The system's file of that name, where its loader looks */
static bool system_lib(int bits, const char *name, char *out, size_t n)
{
	static const char *const WIDE[] = { "/lib", "/usr/lib" };
	const char *root = getenv("ZYPEROS_LIBROOT");
	char path[1024];
	struct stat st;
	int i;

	for (i = 0; i < (bits == 64 ? 2 : 1); i++) {
		const char *dir = bits == 64 ? WIDE[i] : "/usr/lib32";

		if (snprintf(path, sizeof path, "%s%s/%s", root ? root : "", dir, name) >= (int)sizeof path) continue;
		if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || !st.st_size) continue;
		return !out || snprintf(out, n, "%s", path) < (int)n;
	}
	return false;
}

/* What Weston brings in the folder it is mounted on: a window system's
 * libraries and OpenGL for it (weston_pkg_0.2's lib_aarch64 and
 * mesa_x11_stub), which are nowhere before the port's script has started it */
static bool window_name(const char *name)
{
	static const char *const HEAD[] = { "libX", "libxcb", "libxkb", "libwayland", "libGL", "libEGL", "libICE", "libSM" };
	size_t i;

	for (i = 0; i < sizeof HEAD / sizeof *HEAD; i++)
		if (!strncmp(name, HEAD[i], strlen(HEAD[i]))) return true;
	return false;
}

/* The name nobody has that `l` cannot load for, NULL for none. A file of the
 * port's that could not be read, or that asks for no C library at all, counts
 * as one that loads, in 64-bit and in 32-bit */
static const char *lacks(const own_port *p, const own_lib *l)
{
	int i, k;

	for (i = 0; i < l->nneeds; i++) {
		const char *name = l->needs[i], *deeper = NULL;
		bool there = strchr(name, '/') || (p->weston && window_name(name)) || system_lib(l->bits, name, NULL, 0);

		for (k = 0; k < p->n && !there; k++) {
			const own_lib *o = &p->lib[k];

			if (strcmp(o->name, name) || (o->bits && o->bits != l->bits)) continue;
			if (o->asks) deeper = o->asks;
			else there = true;
		}
		if (!there) return deeper ? deeper : name;
	}
	return NULL;
}

static bool starts_weston(const char *dir, const char *script)
{
	char path[1024], *text;
	bool found = false;
	FILE *f;
	size_t n;

	if (snprintf(path, sizeof path, "%s/%s", dir, script) >= (int)sizeof path ||
	    !(f = card2io_fopen(path, "rb"))) return false;
	if ((text = malloc((256u << 10) + 1))) {
		n = fread(text, 1, 256u << 10, f);
		text[n] = '\0';
		found = strstr(text, "weston") != NULL;
		free(text);
	}
	fclose(f);
	return found;
}

static int by_path(const void *a, const void *b)
{
	return strcmp(((const own_lib *)a)->path, ((const own_lib *)b)->path);
}

int portown_find(const char *dir, const char *script, portown_lib *out, int max)
{
	char (*mine)[PI_NAME] = malloc(PI_ITEMS * sizeof *mine);
	pi_port *ports = malloc(PI_MAX * sizeof *ports);
	own_port *p = calloc(1, sizeof *p);
	int i, k, nm = 0, n = 0;
	bool more = false;

	if (mine && ports && p && !pi_runtime(script))
		nm = pi_folders(dir, ports, pi_scan(dir, ports, PI_MAX), script, mine, PI_ITEMS);
	for (i = 0; i < nm; i++) {
		char folder[1024];

		if (snprintf(folder, sizeof folder, "%s/%s", dir, mine[i]) < (int)sizeof folder) walk(p, folder, 0);
	}
	/* Most ports bring none the system has too, and none of theirs is opened */
	for (i = 0; nm && !p->over && i < p->n && !more; i++)
		more = system_lib(64, p->lib[i].name, NULL, 0) || system_lib(32, p->lib[i].name, NULL, 0);
	if (more) {
		p->weston = starts_weston(dir, script);
		qsort(p->lib, (size_t)p->n, sizeof *p->lib, by_path);
		for (i = 0; i < p->n; i++) read_lib(&p->lib[i]);
	}
	/* One that cannot load may be what another asks for: round again until
	 * nothing changes. Two that ask for each other are not missing */
	while (more) {
		more = false;
		for (i = 0; i < p->n; i++) {
			own_lib *l = &p->lib[i];

			if (l->bits > 0 && !l->asks && (l->asks = lacks(p, l))) more = true;
		}
	}
	for (i = 0; p && !p->over && i < p->n && n < max; i++) {
		const own_lib *l = &p->lib[i];

		/* A tab or a line's end in a name would be another line of the list */
		if (!l->asks || strpbrk(l->path, "\t\n") || strpbrk(l->asks, "\t\n") ||
		    !system_lib(l->bits, l->name, out[n].ours, sizeof out[n].ours) ||
		    snprintf(out[n].theirs, sizeof out[n].theirs, "%s", l->path) >= (int)sizeof out[n].theirs) continue;
		snprintf(out[n].asks, sizeof out[n].asks, "%s", l->asks);
		n++;
	}
	for (i = 0; p && i < p->n; i++) {
		for (k = 0; k < p->lib[i].nneeds; k++) free(p->lib[i].needs[k]);
		free(p->lib[i].path);
	}
	free(p);
	free(ports);
	free(mine);
	return n;
}

int portown_write(const char *path, const char *dir, const char *script)
{
	portown_lib *l = malloc(PORTOWN_MAX * sizeof *l);
	int n = l ? portown_find(dir, script, l, PORTOWN_MAX) : 0, i;
	char part[1024];
	bool ok = l != NULL;
	FILE *f = NULL;

	unlink(path);
	if (n > 0) {
		ok = snprintf(part, sizeof part, "%s.part", path) < (int)sizeof part && (f = fopen(part, "w"));
		for (i = 0; ok && i < n; i++)
			ok = fprintf(f, "%s\t%s\t%s\n", l[i].ours, l[i].theirs, l[i].asks) > 0;
		if (f && fclose(f) != 0) ok = false;
		if (ok) ok = rename(part, path) == 0;
		if (!ok && f) unlink(part);
	}
	free(l);
	return ok ? n : -1;
}
