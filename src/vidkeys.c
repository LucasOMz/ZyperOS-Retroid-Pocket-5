/* SPDX-License-Identifier: GPL-3.0-only */
/* See vidkeys.h. */
#include "vidkeys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	const char *from;
	size_t skip;            /* the prefix's length */
	char **key;
	int n, cap;
	bool short_of;          /* no memory for one of them */
} found;

/* `prefix`, `path` and `rest` as one key, for free(); NULL with no memory */
static char *key_of(const char *prefix, const char *path, const char *rest)
{
	const size_t n = strlen(prefix) + strlen(path) + strlen(rest) + 1;
	char *is = malloc(n);

	if (is) snprintf(is, n, "%s%s%s", prefix, path, rest);
	return is;
}

/* `from` itself, or in it */
static bool note(const char *key, const char *value, void *ctx)
{
	found *f = ctx;
	const char *path = key + f->skip;
	const size_t n = strlen(f->from);

	(void)value;
	if (strncmp(path, f->from, n) || (path[n] && path[n] != '/')) return true;
	if (f->n == f->cap) {
		const int more = f->cap ? f->cap * 2 : 16;
		char **bigger = realloc(f->key, (size_t)more * sizeof *bigger);

		if (!bigger) { f->short_of = true; return false; }
		f->key = bigger;
		f->cap = more;
	}
	if (!(f->key[f->n] = strdup(key))) { f->short_of = true; return false; }
	f->n++;
	return true;
}

int vidkeys_moved(db *d, const char *from, const char *to)
{
	static const char *const KINDS[] = { VIDKEY_PLACE, VIDKEY_SEEN, VIDKEY_DELAY };
	int moved = 0, i;
	size_t k;

	if (!d || !from || !to || !from[0] || !to[0] || !strcmp(from, to)) return 0;
	db_begin(d);
	for (k = 0; k < sizeof KINDS / sizeof KINDS[0]; k++) {
		found f = { .from = from, .skip = strlen(KINDS[k]) };
		char *was = key_of(KINDS[k], to, "");

		/* The file that had the name is gone, and its rows are not this one's */
		if (was) db_del(d, was);
		free(was);
		/* The keys first, then the moves: no write while the walk is open */
		db_each_prefix(d, KINDS[k], note, &f);
		if (f.short_of) fprintf(stderr, "mp4: no memory to move all that is kept of %s\n", from);
		for (i = 0; i < f.n; i++) {
			char *is = key_of(KINDS[k], to, f.key[i] + f.skip + strlen(from));

			if (is) moved += db_key_move(d, f.key[i], is);
			free(is);
			free(f.key[i]);
		}
		free(f.key);
	}
	db_commit(d);
	return moved;
}
