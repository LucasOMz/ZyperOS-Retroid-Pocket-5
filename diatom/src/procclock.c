/* See procclock.h. */
#include "procclock.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "procstates.h"

#define LIBRARY_VAR "LD_PRELOAD"
#define FILE_VAR    "ZYPEROS_CLOCK"

static char *g_preload;   /* what LIBRARY_VAR was, NULL for nothing */
static bool  g_set;

/* A test's own file */
static const char *file(void)
{
	const char *p = getenv("DIATOM_CLOCK_FILE");

	return p && p[0] ? p : PC_FILE;
}

static int64_t now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000000LL + t.tv_nsec;
}

static bool offset_get(int64_t *v)
{
	int  fd = open(file(), O_RDONLY | O_CLOEXEC);
	bool ok = fd >= 0 && pread(fd, v, sizeof *v, 0) == (ssize_t)sizeof *v;

	if (fd >= 0) close(fd);
	return ok;
}

/* In place and never cut short: the game that runs has it mapped */
static bool offset_put(int64_t v)
{
	int  fd = open(file(), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	bool ok = fd >= 0 && pwrite(fd, &v, sizeof v, 0) == (ssize_t)sizeof v;

	if (fd >= 0 && close(fd)) ok = false;
	return ok;
}

static bool needed(void)
{
	return !procstates_time_at("/proc");
}

void pc_starts(void)
{
	const char *was = getenv(LIBRARY_VAR);
	char  both[1024];

	if (g_set || !needed() || !procstates_here() || !offset_put(0)) return;
	if (was && was[0]) snprintf(both, sizeof both, "%s:%s", procstates_clock(), was);
	else snprintf(both, sizeof both, "%s", procstates_clock());
	g_preload = was ? strdup(was) : NULL;
	setenv(FILE_VAR, file(), 1);
	setenv(LIBRARY_VAR, both, 1);
	g_set = true;
}

void pc_started(void)
{
	if (!g_set) return;
	if (g_preload) setenv(LIBRARY_VAR, g_preload, 1);
	else unsetenv(LIBRARY_VAR);
	unsetenv(FILE_VAR);
	free(g_preload);
	g_preload = NULL;
	g_set = false;
}

static void name(const char *work, char *out, size_t n)
{
	snprintf(out, n, "%s/clock", work);
}

bool pc_save(const char *work)
{
	char    path[2048];
	int64_t off;
	FILE   *f;
	bool    ok;

	if (!needed()) return true;
	name(work, path, sizeof path);
	if (!offset_get(&off) || !(f = fopen(path, "we"))) return false;
	ok = fprintf(f, "%lld\n", (long long)(now() + off)) > 0;
	return fclose(f) == 0 && ok;
}

bool pc_load(const char *work, int64_t *before)
{
	char  path[2048];
	long long at;
	FILE *f;
	bool  ok;

	*before = 0;
	if (!needed()) return true;
	/* First, for pc_back after any end of this. No file yet: no game has
	 * started since the handheld did */
	if (!offset_get(before)) *before = 0;
	name(work, path, sizeof path);
	if (!(f = fopen(path, "re"))) return false;
	ok = fscanf(f, "%lld", &at) == 1 && at >= 0;
	fclose(f);
	return ok && offset_put(at - now());
}

void pc_back(int64_t before)
{
	if (needed()) offset_put(before);
}
