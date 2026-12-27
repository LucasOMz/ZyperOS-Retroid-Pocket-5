/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/sharesign.h, which is where it is changed. Copy it
 * back here whole, below this note, when it changes there: make check fails
 * while the two differ (tools/check-copies.py). */
#ifndef ZYPEROS_SHARESIGN_H
#define ZYPEROS_SHARESIGN_H

/* Whether somebody watches this screen live, for whoever draws it (DESIGN.md
 * 11.61): the launcher, Diatom over a game and portkeys over a port. While
 * somebody does there is always a sign of it on the panel, the pill's second
 * kind (src/recpill.h).
 *
 * The two programs that send the screen each keep a small file: zystream for
 * browsers, zycast for a TV. A file outlives a program that crashed, and its
 * number is given to another program in time, so a number is only believed
 * where the program that has it now is called what the sender is.
 *
 * Under either license above, as src/recpill.h: Diatom carries a copy. Plain
 * C, no allocation, all of it here. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

/* The check has its own */
#ifndef SHARESIGN_STREAM
#define SHARESIGN_STREAM "/tmp/zyperos-share.state"
#define SHARESIGN_TV     "/tmp/zyperos-sharetv.state"
#endif

#define SHARESIGN_MOST    4            /* browsers at once */
#define SHARESIGN_LOOK_MS 1000

/* What one of the files says */
typedef struct {
	int  pid;                      /* 0 for none that can be a sender's */
	int  viewers;                  /* 0 to SHARESIGN_MOST */
	bool watching;                 /* the TV has the picture */
} sharesign_said;

/* A whole number and nothing else, `n` characters of it; -1 for anything else */
static inline int sharesign_number(const char *s, size_t n)
{
	int v = 0;

	if (n < 1 || n > 9) return -1;
	for (size_t i = 0; i < n; i++) {
		if (s[i] < '0' || s[i] > '9') return -1;
		v = v * 10 + (s[i] - '0');
	}
	return v;
}

/* A file's text: a word, a space and the rest on each line. Lines it does not
 * know, and numbers that are none, are as if they were not there. */
static inline sharesign_said sharesign_parse(const char *text)
{
	sharesign_said f = { 0, 0, false };

	while (*text) {
		const size_t n = strcspn(text, "\n");

		if (n > 4 && !memcmp(text, "pid ", 4)) {
			const int pid = sharesign_number(text + 4, n - 4);

			/* 0 is a whole group of programs and 1 is init */
			f.pid = pid > 1 ? pid : 0;
		} else if (n > 8 && !memcmp(text, "viewers ", 8)) {
			const int v = sharesign_number(text + 8, n - 8);

			f.viewers = v < 0 ? 0 : v > SHARESIGN_MOST ? SHARESIGN_MOST : v;
		} else if (n > 6 && !memcmp(text, "state ", 6)) {
			f.watching = n == 14 && !memcmp(text + 6, "watching", 8);
		}
		text += n + (text[n] == '\n');
	}
	return f;
}

/* The start of a file, with a 0 after it: "" for none. What it says of a
 * sender is in its first lines. */
static inline void sharesign_read(const char *path, char *out, size_t size)
{
	const int fd = open(path, O_RDONLY | O_CLOEXEC);
	size_t n = 0;

	while (fd >= 0 && n < size - 1) {
		const ssize_t got = read(fd, out + n, size - 1 - n);

		if (got < 0 && errno == EINTR) continue;
		if (got <= 0) break;
		n += (size_t)got;
	}
	if (fd >= 0) close(fd);
	out[n] = '\0';
	/* A line cut in two is another number */
	if (n == size - 1) {
		char *end = strrchr(out, '\n');

		if (end) end[1] = '\0';
		else out[0] = '\0';
	}
}

/* `pid` runs, and is called `name` */
static inline bool sharesign_lives(int pid, const char *name)
{
	if (pid <= 1 || (kill(pid, 0) < 0 && errno != EPERM)) return false;
#ifdef __linux__
	{
		char path[48], comm[64];

		snprintf(path, sizeof path, "/proc/%d/comm", pid);
		sharesign_read(path, comm, sizeof comm);
		return !strncmp(comm, name, strlen(name));
	}
#else
	(void)name;
	return true;
#endif
}

/* One of the two files, its pid 0 where its sender does not run */
static inline sharesign_said sharesign_file(const char *path, const char *name)
{
	char text[1024];
	sharesign_said f;

	sharesign_read(path, text, sizeof text);
	f = sharesign_parse(text);
	if (!sharesign_lives(f.pid, name)) memset(&f, 0, sizeof f);
	return f;
}

/* How many browsers watch now, 0 to SHARESIGN_MOST, and whether a TV does */
static inline int sharesign_now(bool *tv)
{
	*tv = sharesign_file(SHARESIGN_TV, "zycast").watching;
	return sharesign_file(SHARESIGN_STREAM, "zystream").viewers;
}

/* sharesign_now for whoever asks at every frame: looked at once a second, and
 * the last answer in between. All zeros to begin with; `now_ms` is any clock
 * that goes on, and one that began again is a new second. */
typedef struct {
	bool    looked, tv;
	int     n;
	int64_t at;
} sharesign;

static inline int sharesign_look(sharesign *s, int64_t now_ms, bool *tv)
{
	if (!s->looked || now_ms < s->at || now_ms - s->at >= SHARESIGN_LOOK_MS) {
		s->looked = true;
		s->at = now_ms;
		s->n = sharesign_now(&s->tv);
	}
	*tv = s->tv;
	return s->n;
}

/* The screen is shared at all, watched or not: asked before a recording */
static inline bool sharesign_on(void)
{
	return sharesign_file(SHARESIGN_STREAM, "zystream").pid || sharesign_file(SHARESIGN_TV, "zycast").pid;
}

/* The senders are asked to end. Their files are theirs and the launcher's to
 * take away. */
static inline void sharesign_stop(void)
{
	const int stream = sharesign_file(SHARESIGN_STREAM, "zystream").pid;
	const int tv = sharesign_file(SHARESIGN_TV, "zycast").pid;

	if (stream) kill(stream, SIGTERM);
	if (tv) kill(tv, SIGTERM);
}

/* One at a time (DESIGN.md 11.61): asked by whoever is held for a recording.
 * True while the screen is shared, for a hold that only says so; one more
 * within SHARESIGN_AGAIN_MS ends the share, and records. `said` is the asker's
 * own, 0 to begin with; `now_ms` as sharesign_look's. */
#define SHARESIGN_AGAIN_MS 8000
static inline bool sharesign_first(int64_t *said, int64_t now_ms)
{
	const int64_t before = *said;

	*said = 0;
	if (!sharesign_on()) return false;
	if (before && now_ms >= before && now_ms - before < SHARESIGN_AGAIN_MS) {
		sharesign_stop();
		return false;
	}
	*said = now_ms ? now_ms : 1;
	return true;
}

#endif
