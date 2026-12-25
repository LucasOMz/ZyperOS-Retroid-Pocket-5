/* The start's writes, after the first frame (src/startwrites.h): each case in a process of its own, since the
 * list is one a launcher. A "slow card" is a write that waits on a gate the test opens. */
#include "../src/startwrites.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int order[16], norder;
static pthread_t ran_on[16];
static volatile int gate_open;

static void note(int id) { ran_on[norder] = pthread_self(); order[norder++] = id; }
static void w1(void) { note(1); }
static void w2(void) { note(2); }
static void w3(void) { note(3); }
static void slow(void) { while (!gate_open) usleep(2000); note(9); }

static int in_child(int (*f)(void))
{
	pid_t p = fork();
	int st = -1;

	if (p == 0) _exit(f());
	alarm(20);
	if (p < 0 || waitpid(p, &st, 0) != p) return 99;
	return WIFEXITED(st) ? WEXITSTATUS(st) : 98;
}

/* Nothing runs before the first frame; then all, in order, on another thread */
static int c_order(void)
{
	pthread_t me = pthread_self();

	if (!startwrites_add("one", w1) || !startwrites_add("two", w2) || !startwrites_add("three", w3)) return 1;
	usleep(50000);
	if (norder != 0) return 2;                 /* nothing before the first frame */
	if (startwrites_done()) return 3;          /* and the list is not done */
	startwrites_go();
	startwrites_wait_all();
	if (norder != 3 || order[0] != 1 || order[1] != 2 || order[2] != 3) return 4;
	if (pthread_equal(ran_on[0], me)) return 5; /* not on the launcher's thread */
	if (!startwrites_done()) return 6;
	startwrites_go();                          /* a second go does nothing */
	startwrites_wait_all();
	if (norder != 3) return 7;
	return 0;
}

/* A card that answers a write after seconds: the caller of go comes back at once, the home can draw */
static int c_slow(void)
{
	startwrites_add("slow", slow);
	startwrites_add("two", w2);
	startwrites_go();
	usleep(100000);
	if (norder != 0 || startwrites_done()) return 1;   /* go did not wait, and nothing passed the slow write */
	gate_open = 1;
	if (startwrites_wait_all() > 5000) return 2;
	if (norder != 2 || order[0] != 9 || order[1] != 2) return 3;
	return 0;
}

/* The power-off, or the launcher's end, before any first frame: the list still reaches the card */
static int c_no_frame(void)
{
	startwrites_add("one", w1);
	startwrites_add("two", w2);
	startwrites_wait_all();
	return norder == 2 && order[0] == 1 && order[1] == 2 && startwrites_done() ? 0 : 1;
}

/* No write at all: nothing waits, nothing starts */
static int c_empty(void)
{
	if (!startwrites_done()) return 1;
	startwrites_go();
	if (!startwrites_done() || startwrites_wait_all() > 1000) return 2;
	return 0;
}

/* A write that comes after the list began, or beyond its size, runs at once, as before this list */
static int c_late(void)
{
	pthread_t me = pthread_self();
	int i;

	for (i = 0; i < STARTWRITES_MAX; i++)
		if (!startwrites_add("fill", w1)) return 1;
	if (startwrites_add("over", w2)) return 2;            /* over the size: not kept... */
	if (norder != 1 || order[0] != 2 || !pthread_equal(ran_on[0], me)) return 3;   /* ...and done here, now */
	startwrites_go();
	startwrites_wait_all();
	if (startwrites_add("after", w3)) return 4;
	if (order[norder - 1] != 3) return 5;
	return 0;
}

int main(void)
{
	static const struct { const char *what; int (*f)(void); } cases[] = {
		{ "nothing before the first frame, then all in order on another thread, once", c_order },
		{ "a write the card answers late does not hold the caller, and the order holds", c_slow },
		{ "an end or a power-off before any first frame still writes the list", c_no_frame },
		{ "an empty list waits for nothing", c_empty },
		{ "a write over the list's size or after it began runs at once", c_late },
	};
	int fails = 0;

	for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
		int r = in_child(cases[i].f);

		if (r) { printf("  FAIL %s (step %d)\n", cases[i].what, r); fails++; }
	}
	if (fails) { printf("FAIL: %d of the start's writes\n", fails); return 1; }
	puts("ok: the start's writes wait for the first frame and reach the card");
	return 0;
}
