/* A game's clock over a restart on a kernel with no time namespaces
 * (src/procclock.h): the offset that makes this kernel's clock go on from
 * the game's, a load that fails, and the environment the game alone gets. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../src/procstates.h"
/* What the handheld is, the test says */
static bool t_time, t_here = true;
#define procstates_time_at(p) (t_time)
#define procstates_here()     (t_here)
#include "../src/procclock.c"

static int fails;
static void ck(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

static char dir[] = "/tmp/procclock-XXXXXX";

/* The game's time: what the library adds up */
static int64_t game(void)
{
	int64_t off = 0;

	offset_get(&off);
	return now() + off;
}
static bool near(int64_t a, int64_t b) { return a - b < 500000000LL && b - a < 500000000LL; }

static void state(int64_t at)
{
	char p[256];
	FILE *f;

	snprintf(p, sizeof p, "%s/clock", dir);
	f = fopen(p, "w");
	fprintf(f, "%lld\n", (long long)at);
	fclose(f);
}

int main(void)
{
	const int64_t hour = 3600LL * 1000000000LL;
	char f[256], cmd[300];
	int64_t before, was;

	if (!mkdtemp(dir)) return 1;
	snprintf(f, sizeof f, "%s/offset", dir);
	setenv("DIATOM_CLOCK_FILE", f, 1);
	unsetenv("LD_PRELOAD");

	printf("a kernel with time namespaces:\n");
	t_time = true;
	pc_starts();
	ck(!getenv("LD_PRELOAD") && !getenv("ZYPEROS_CLOCK") && access(f, F_OK) != 0, "the game starts with no library");
	pc_started();
	ck(pc_save(dir) && pc_load(dir, &before) && access(f, F_OK) != 0, "and nothing is kept or written");

	printf("one without:\n");
	t_time = false;
	t_here = false;
	pc_starts();
	ck(!getenv("LD_PRELOAD"), "no states on this handheld: no library either");
	pc_started();
	t_here = true;
	pc_starts();
	ck(getenv("LD_PRELOAD") && !strcmp(getenv("LD_PRELOAD"), procstates_clock()) && getenv("ZYPEROS_CLOCK") &&
	   !strcmp(getenv("ZYPEROS_CLOCK"), f) && offset_get(&before) && before == 0, "the game starts with it, at offset 0");
	pc_started();
	ck(!getenv("LD_PRELOAD") && !getenv("ZYPEROS_CLOCK"), "and nothing else does");
	setenv("LD_PRELOAD", "/x.so", 1);
	pc_starts();
	ck(strstr(getenv("LD_PRELOAD"), ":/x.so") != NULL, "beside one that is there");
	pc_started();
	ck(!strcmp(getenv("LD_PRELOAD"), "/x.so"), "which stays as it was");
	unsetenv("LD_PRELOAD");

	state(now() + hour);
	ck(pc_load(dir, &before) && near(game(), now() + hour), "saved an hour further on, loaded after a restart: goes on from there");
	was = game();
	ck(pc_save(dir) && pc_load(dir, &before) && near(game(), was), "saved and loaded again: no jump");
	state(now() > hour ? now() - hour : 1);
	ck(pc_load(dir, &before) && game() < was, "one from before, loaded in the same run: back to its time");
	pc_back(before);
	ck(near(game(), was), "a load that failed: the game that runs has its own time back");
	unlink(f);
	state(hour);
	ck(pc_load(dir, &before) && before == 0 && near(game(), hour), "the first thing after a restart: the file is made");
	snprintf(cmd, sizeof cmd, "%s/clock", dir);
	unlink(cmd);
	was = game();
	ck(!pc_load(dir, &before) && near(game(), was), "a state with no time in it is not loaded, and nothing changes");
	pc_back(before);
	ck(near(game(), was), "and the game that runs on keeps its time");
	state(-5);
	ck(!pc_load(dir, &before) && near(game(), was), "nor one with a wrong time");

	snprintf(cmd, sizeof cmd, "rm -r '%s'", dir);
	if (system(cmd)) return 1;
	printf(fails ? "procclock: %d failed\n" : "ok: a game's clock over a restart\n", fails);
	return fails != 0;
}
