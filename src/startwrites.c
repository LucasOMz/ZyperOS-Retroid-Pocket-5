/* The start's writes, after the first frame (src/startwrites.h) */
#include "startwrites.h"

#include <pthread.h>
#include <stdio.h>
#include <time.h>

static struct {
	const char *name;
	void (*fn)(void);
} g_list[STARTWRITES_MAX];
static int g_n;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond = PTHREAD_COND_INITIALIZER;
static bool g_began, g_done;
static pthread_t g_thread;
static bool g_joined;

static unsigned now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

static void *run(void *arg)
{
	(void)arg;
	for (int i = 0; i < g_n; i++) {
		unsigned t0 = now_ms(), took;

		g_list[i].fn();
		took = now_ms() - t0;
		/* The card's answer to one small write, said when it is slow: the
		 * next report then names what waited */
		if (took >= 500)
			fprintf(stderr, "start: slow: %s took %u ms, after the first frame\n", g_list[i].name, took);
	}
	pthread_mutex_lock(&g_lock);
	g_done = true;
	pthread_cond_broadcast(&g_cond);
	pthread_mutex_unlock(&g_lock);
	return NULL;
}

bool startwrites_add(const char *name, void (*fn)(void))
{
	bool kept = false;

	pthread_mutex_lock(&g_lock);
	if (!g_began && g_n < STARTWRITES_MAX) {
		g_list[g_n].name = name;
		g_list[g_n].fn = fn;
		g_n++;
		kept = true;
	}
	pthread_mutex_unlock(&g_lock);
	if (!kept) fn();
	return kept;
}

void startwrites_go(void)
{
	pthread_mutex_lock(&g_lock);
	if (g_began) {
		pthread_mutex_unlock(&g_lock);
		return;
	}
	g_began = true;
	if (!g_n) {
		g_done = true;
		pthread_mutex_unlock(&g_lock);
		return;
	}
	pthread_mutex_unlock(&g_lock);
	/* No thread to be had: the list here and now, as a start did it before */
	if (pthread_create(&g_thread, NULL, run, NULL) != 0) {
		g_joined = true;
		run(NULL);
	}
}

unsigned startwrites_wait_all(void)
{
	unsigned t0 = now_ms();

	startwrites_go();
	pthread_mutex_lock(&g_lock);
	while (!g_done) pthread_cond_wait(&g_cond, &g_lock);
	pthread_mutex_unlock(&g_lock);
	/* The thread itself is over too, so nothing of it runs as the launcher
	 * leaves for a port or ends */
	if (g_n && !g_joined) {
		g_joined = true;
		pthread_join(g_thread, NULL);
	}
	return now_ms() - t0;
}

bool startwrites_done(void)
{
	bool d;

	pthread_mutex_lock(&g_lock);
	d = g_done || (!g_began && !g_n);
	pthread_mutex_unlock(&g_lock);
	return d;
}
