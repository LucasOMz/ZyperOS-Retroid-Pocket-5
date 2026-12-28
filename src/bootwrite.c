/* SPDX-License-Identifier: GPL-3.0-only */
/* The boot screen's words, written on a thread of their own (src/bootwrite.h) */
#include "bootwrite.h"

#include <pthread.h>
#include <stdio.h>
#include <time.h>

#include "boottheme.h"

typedef struct {
	char file[BOOTTHEME_MAX], line[BOOTTHEME_MAX];
	void (*write)(const char *file, const char *line);
} words;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static words g_next;            /* the latest, while g_waits */
static bool g_waits, g_running; /* one is to be written; run() is at work */
static pthread_t g_thread;      /* the launcher's thread's own, with g_threaded */
static bool g_threaded;         /* g_thread is there to be joined */

static unsigned now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

static void *run(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_lock);
	while (g_waits) {
		words w = g_next;
		unsigned t0, took;

		g_waits = false;
		pthread_mutex_unlock(&g_lock);
		t0 = now_ms();
		w.write(w.file, w.line);
		took = now_ms() - t0;
		if (took >= 500) fprintf(stderr, "boot theme: slow: the card took %u ms for it\n", took);
		pthread_mutex_lock(&g_lock);
	}
	g_running = false;
	pthread_mutex_unlock(&g_lock);
	return NULL;
}

static void join(void)
{
	if (g_threaded) pthread_join(g_thread, NULL);
	g_threaded = false;
}

void bootwrite_put(const char *file, const char *line, void (*write)(const char *file, const char *line))
{
	bool begin;

	pthread_mutex_lock(&g_lock);
	snprintf(g_next.file, sizeof g_next.file, "%s", file);
	snprintf(g_next.line, sizeof g_next.line, "%s", line);
	g_next.write = write;
	g_waits = true;
	begin = !g_running;
	g_running = true;
	pthread_mutex_unlock(&g_lock);
	if (!begin) return;
	join();                 /* an earlier one: past its last write */
	g_threaded = pthread_create(&g_thread, NULL, run, NULL) == 0;
	if (!g_threaded) run(NULL);
}

bool bootwrite_done(void)
{
	bool d;

	pthread_mutex_lock(&g_lock);
	d = !g_running;
	pthread_mutex_unlock(&g_lock);
	return d;
}

unsigned bootwrite_wait(void)
{
	unsigned t0 = now_ms();

	join();                 /* it ends only with nothing left to write */
	return now_ms() - t0;
}
