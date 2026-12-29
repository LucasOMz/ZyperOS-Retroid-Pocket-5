/* SPDX-License-Identifier: GPL-3.0-only */
/* Does the launcher's loop ever wait for a slow card because of an upload?
 *
 *     make check-cardwait
 *
 * File Transfer's server is a slice of the loop that draws the screen and reads
 * the buttons (src/httpd.h: nothing inside a frame is allowed to wait). A card
 * can stop taking bytes for seconds, and with a transfer's bytes before them a
 * sync or a delete waits for all of those: a loop that waits with it draws
 * nothing, and after two minutes the launcher's own watchdog (src/wdog.h)
 * starts the handheld again.
 *
 * A real server, a real client and a real folder, and a gate in the card's
 * calls (the Makefile's -D of each): shut, the card takes nothing until it is
 * opened again. No time is measured. The loop's own thread in a card's call
 * while the gate is shut is the fault, and it is let through so that the check
 * can say where. */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "../src/hare.h"
#include "../src/monoclock.h"

/* A wait below ends as soon as what it waits for holds; this long only when it never does */
#define WAIT_MS 20000
#define FILE_BYTES (12u << 20)

static int failures;
#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

/* ---- the card's gate ------------------------------------------------------ */

static char            g_root[PATH_MAX], g_card[PATH_MAX], g_roms[PATH_MAX], g_shared[PATH_MAX], g_web[PATH_MAX];
static pthread_t       g_loop;              /* the launcher's thread */
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_c = PTHREAD_COND_INITIALIZER;
static bool            g_shut;
static int             g_held;              /* calls that wait at the gate now */
static int             g_loop_waits;        /* the loop's own, in this part of the check */
static char            g_where[64];
static atomic_bool     g_lose;              /* the next write of a file's bytes fails */

static bool on_card(int fd)
{
	char p[PATH_MAX];
#ifdef __APPLE__
	if (fcntl(fd, F_GETPATH, p) != 0) return false;
#else
	char l[64];
	ssize_t n;

	snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
	if ((n = readlink(l, p, sizeof p - 1)) < 0) return false;
	p[n] = '\0';
#endif
	return !strncmp(p, g_card, strlen(g_card));
}

static void gate(int fd, const char *what)
{
	int err = errno;

	pthread_mutex_lock(&g_m);
	if (g_shut && on_card(fd)) {
		if (pthread_equal(pthread_self(), g_loop)) {
			if (!g_loop_waits++) snprintf(g_where, sizeof g_where, "%s", what);
		} else {
			g_held++;
			while (g_shut) pthread_cond_wait(&g_c, &g_m);
			g_held--;
		}
	}
	pthread_mutex_unlock(&g_m);
	errno = err;
}

static void shut(bool on)
{
	pthread_mutex_lock(&g_m);
	g_shut = on;
	pthread_cond_broadcast(&g_c);
	pthread_mutex_unlock(&g_m);
}

#undef fsync
#undef ftruncate
#undef unlinkat
#undef write
#undef pwrite
#undef fwrite
#undef fclose
int fsync(int fd);
int ftruncate(int fd, off_t n);
int unlinkat(int dir, const char *name, int flags);
ssize_t write(int fd, const void *b, size_t n);
ssize_t pwrite(int fd, const void *b, size_t n, off_t at);
size_t fwrite(const void *b, size_t s, size_t n, FILE *f);
int fclose(FILE *f);
int gate_fsync(int fd);
int gate_fsync(int fd) { gate(fd, "fsync"); return fsync(fd); }
int gate_ftruncate(int fd, off_t n);
int gate_ftruncate(int fd, off_t n) { gate(fd, "ftruncate"); return ftruncate(fd, n); }
int gate_unlinkat(int dir, const char *name, int flags);
int gate_unlinkat(int dir, const char *name, int flags) { gate(dir, "unlinkat"); return unlinkat(dir, name, flags); }
ssize_t gate_write(int fd, const void *b, size_t n);
ssize_t gate_write(int fd, const void *b, size_t n) { gate(fd, "write"); return write(fd, b, n); }
ssize_t gate_pwrite(int fd, const void *b, size_t n, off_t at);
ssize_t gate_pwrite(int fd, const void *b, size_t n, off_t at)
{
	gate(fd, "pwrite");
	/* A card that takes the length and loses the bytes, and says so once */
	if (on_card(fd) && atomic_exchange(&g_lose, false)) {
		void *no = calloc(1, n);

		(void)!pwrite(fd, no, n, at);
		free(no);
		errno = EIO;
		return -1;
	}
	return pwrite(fd, b, n, at);
}
size_t gate_fwrite(const void *b, size_t s, size_t n, FILE *f);
size_t gate_fwrite(const void *b, size_t s, size_t n, FILE *f) { gate(fileno(f), "fwrite"); return fwrite(b, s, n, f); }
int gate_fclose(FILE *f);
int gate_fclose(FILE *f)
{
	if ((fcntl(fileno(f), F_GETFL) & O_ACCMODE) != O_RDONLY) gate(fileno(f), "fclose");
	return fclose(f);
}

/* ---- the browser ----------------------------------------------------------- */

static char g_cookie[128];
static char g_bytes[FILE_BYTES];

static int dial(void)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((unsigned short)hare_port()) };
	struct timeval tv = { WAIT_MS / 1000, 0 };
	int fd = socket(AF_INET, SOCK_STREAM, 0);
#ifdef SO_NOSIGPIPE
	int on = 1;

	setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
	if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
	return fd;
}

#ifdef MSG_NOSIGNAL
#define QUIET MSG_NOSIGNAL
#else
#define QUIET 0
#endif

typedef struct {
	char         head[1024];
	const char  *body;
	size_t       len;
	int          fd;
	char         said[4096];
	int          status;
	_Atomic long sent;
	atomic_bool  over;
	pthread_t    th;
} ask;

static void *asking(void *u)
{
	ask *q = u;
	size_t got = 0, n = strlen(q->head), at = 0;
	const char *b;
	ssize_t w;

	while (at < n && (w = send(q->fd, q->head + at, n - at, QUIET)) > 0) at += (size_t)w;
	while ((size_t)q->sent < q->len &&
	       (w = send(q->fd, q->body + q->sent, q->len - (size_t)q->sent, QUIET)) > 0) q->sent += w;
	while (got + 1 < sizeof q->said && (w = recv(q->fd, q->said + got, sizeof q->said - 1 - got, 0)) > 0) {
		long cl = 0;

		got += (size_t)w;
		q->said[got] = '\0';
		if (!(b = strstr(q->said, "\r\n\r\n"))) continue;
		if (strstr(q->said, "Content-Length: ")) cl = atol(strstr(q->said, "Content-Length: ") + 16);
		if (got >= (size_t)(b + 4 - q->said) + (size_t)cl) break;
	}
	sscanf(q->said, "HTTP/1.1 %d", &q->status);
	q->over = true;
	return NULL;
}

/* A request on a thread of its own, as a browser's is beside the loop */
static ask *start(const char *method, const char *path, const char *body, size_t len)
{
	ask *q = calloc(1, sizeof *q);

	snprintf(q->head, sizeof q->head, "%s %s HTTP/1.1\r\nHost: x\r\nCookie: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
	         method, path, g_cookie, len);
	q->body = body;
	q->len = len;
	q->fd = dial();
	pthread_create(&q->th, NULL, asking, q);
	return q;
}

static int end(ask *q, char *said, size_t n)
{
	int status;

	pthread_join(q->th, NULL);
	close(q->fd);
	status = q->status;
	if (said) snprintf(said, n, "%s", q->said);
	free(q);
	return status;
}

/* The browser gone in the middle of a request */
static void hang_up(ask *q)
{
	shutdown(q->fd, SHUT_RDWR);
	(void)end(q, NULL, 0);
}

/* ---- the loop --------------------------------------------------------------- */

static hare_stats g_st;
static void turn(void) { hare_poll(); hare_status(&g_st); usleep(300); }

/* The loop goes round until `cond` holds: false when it never did */
#define UNTIL(cond) ({ unsigned t0_ = now_ms32(); while (!(cond) && now_ms32() - t0_ < WAIT_MS) turn(); (bool)(cond); })

static int run(ask *q, char *said, size_t n)
{
	CHECK(UNTIL(q->over), "a request had no answer: %.60s", q->head);
	return end(q, said, n);
}

static bool there(const char *rel, struct stat *st)
{
	char p[PATH_MAX * 2];
	struct stat s;

	snprintf(p, sizeof p, "%s/%s", g_roms, rel);
	return stat(p, st ? st : &s) == 0;
}

static bool whole(const char *rel)
{
	static char got[FILE_BYTES + 1];
	char p[PATH_MAX * 2];
	size_t n = 0;
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", g_roms, rel);
	if ((f = fopen(p, "rb"))) { n = fread(got, 1, sizeof got, f); fclose(f); }
	return n == FILE_BYTES && !memcmp(got, g_bytes, FILE_BYTES);
}

/* The lines of the list of part-files (PARTS_LIST) */
static int listed(void)
{
	char p[PATH_MAX * 2];
	int c, n = 0;
	FILE *f;

	snprintf(p, sizeof p, "%s/transfer-parts.txt", g_shared);
	if (!(f = fopen(p, "r"))) return -1;
	while ((c = fgetc(f)) != EOF) n += c == '\n';
	fclose(f);
	return n;
}

/* An upload as the page asks for it, each a sending of its own (run=) */
static const char *put_path(const char *name, long from)
{
	static char p[4][256];
	static int i;

	i++;
	snprintf(p[i % 4], sizeof p[0], "/api/file?p=roms/PSP/%s&size=%u&mod=1700000000&run=%d&from=%ld", name, FILE_BYTES, i,
	         from);
	return p[i % 4];
}

/* What the page asks of that file besides: GET how much is there, DELETE to let go of it */
static ask *about(const char *method, const char *name)
{
	char p[256];

	snprintf(p, sizeof p, "/api/upload%s", strchr(put_path(name, 0), '?'));
	return start(method, p, NULL, 0);
}

static bool open_up(void)
{
	char said[4096], *c;
	ask *q;

	if (!hare_start(g_roms, g_card, g_shared, g_web)) return false;
	g_cookie[0] = '\0';
	q = start("POST", "/api/auth", hare_pin(), strlen(hare_pin()));
	if (run(q, said, sizeof said) != 200 || !(c = strstr(said, "Set-Cookie: "))) return false;
	snprintf(g_cookie, sizeof g_cookie, "%.*s", (int)strcspn(c + 12, ";\r\n"), c + 12);
	/* A card with no list yet is walked first */
	return UNTIL(listed() >= 0);
}

/* As the page does after a break: how much is there, and the rest of it, until it is in */
static void go_on(const char *name, long least)
{
	char said[4096], rel[64], *h;

	for (int tries = 0; tries < 5; tries++) {
		long have = -1;

		CHECK(run(about("GET", name), said, sizeof said) == 200, "what is there of %s: %.40s", name, said);
		if ((h = strstr(said, "\"have\":"))) have = atol(h + 7);
		CHECK(have >= least && have < (long)FILE_BYTES, "%s: %ld bytes kept", name, have);
		if (have < 0) break;
		if (run(start("PUT", put_path(name, have), g_bytes + have, sizeof g_bytes - (size_t)have), said, sizeof said) == 200) break;
	}
	snprintf(rel, sizeof rel, "PSP/%s", name);
	CHECK(whole(rel), "%s went on, and is not what was sent", name);
}

/* A part of the check begins and ends: the loop never waited in it */
static void begin(void) { g_loop_waits = 0; g_where[0] = '\0'; }
static void never_waited(const char *when)
{
	CHECK(g_loop_waits == 0, "%s: the launcher's loop waited for the card, %d times, first in %s", when, g_loop_waits,
	      g_where);
}

/* A file on its way, and the card stops taking bytes in the middle of it */
static ask *stalled(const char *name)
{
	ask *q = start("PUT", put_path(name, 0), g_bytes, sizeof g_bytes);
	struct stat st;
	char part[64];

	snprintf(part, sizeof part, "PSP/%s.part", name);
	CHECK(UNTIL(there(part, &st) && st.st_size >= (2 << 20)), "%s did not begin", name);
	shut(true);
	for (int i = 0; i < 500; i++) turn();
	CHECK(!q->over, "%s ended with the card shut", name);
	return q;
}

static void rm(const char *dir)
{
	struct dirent *e;
	DIR *d = opendir(dir);

	while (d && (e = readdir(d))) {
		char p[PATH_MAX * 2];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		if (!lstat(p, &st) && S_ISDIR(st.st_mode)) rm(p);
		else unlink(p);
	}
	if (d) closedir(d);
	rmdir(dir);
}

int main(void)
{
	char tmp[] = "/tmp/zyperos-cardwait-XXXXXX", p[PATH_MAX * 2], said[4096];
	struct stat st;
	ask *q, *r;

	printf("cardwait-check: an upload never makes the launcher's loop wait for the card\n");
	if (!mkdtemp(tmp) || !realpath(tmp, g_root)) return 2;
	snprintf(g_card, sizeof g_card, "%.900s/card", g_root);
	snprintf(g_roms, sizeof g_roms, "%.900s/card/Roms", g_root);
	snprintf(g_shared, sizeof g_shared, "%.900s/card/shared", g_root);
	snprintf(g_web, sizeof g_web, "%.900s/web", g_root);
	mkdir(g_card, 0777); mkdir(g_roms, 0777); mkdir(g_shared, 0777); mkdir(g_web, 0777);
	snprintf(p, sizeof p, "%s/PSP", g_roms); mkdir(p, 0777);
	for (size_t i = 0; i < sizeof g_bytes; i++) g_bytes[i] = (char)(i * 31 + (i >> 13) * 7);
	g_loop = pthread_self();
	if (!open_up()) { printf("  FAIL: the server did not start\n"); return 1; }

	/* A card that takes everything: the file whole, its part and its line gone */
	begin();
	CHECK(run(start("PUT", put_path("plain.iso", 0), g_bytes, sizeof g_bytes), said, sizeof said) == 200, "plain: %.40s", said);
	CHECK(whole("PSP/plain.iso"), "the file is not what was sent");
	CHECK(!there("PSP/plain.iso.part", NULL), "its part stayed");
	CHECK(UNTIL(listed() == 0), "its line stayed on the list");

	/* The card stops in the middle: the page still answers, and Cancel Now and the close come back at once */
	begin();
	q = stalled("cancel.iso");
	r = start("GET", "/api/list?p=roms", NULL, 0);
	CHECK(run(r, said, sizeof said) == 200, "the page did not answer while the card stood: %.40s", said);
	never_waited("receiving");
	begin();
	hare_drop_paused();
	never_waited("Cancel Now");
	begin();
	hare_stop();
	never_waited("closing after Cancel Now");
	(void)end(q, NULL, 0);
	CHECK(there("PSP/cancel.iso.part", NULL), "the part went with the card shut: the gate does not hold what it should");
	/* Opened again at once, with the card still shut */
	begin();
	{
		/* its list is the card's too: nothing of it waits either */
		bool up = open_up();

		CHECK(up, "File Transfer did not open again");
		never_waited("opened again");
	}
	shut(false);
	CHECK(UNTIL(!there("PSP/cancel.iso.part", NULL)), "the stopped file's part stayed");
	CHECK(!there("PSP/cancel.iso", NULL), "a stopped file took its name");
	CHECK(UNTIL(listed() == 0), "the stopped file's line stayed on the list");

	/* The page's Stop sending, answered once the part is gone, and the same file sent anew meanwhile: the
	 * old part's end never takes the new one */
	begin();
	q = stalled("stop.iso");
	hang_up(q);
	r = about("DELETE", "stop.iso");
	for (int i = 0; i < 300; i++) turn();
	never_waited("Stop sending");
	q = start("PUT", put_path("stop.iso", 0), g_bytes, sizeof g_bytes);
	for (int i = 0; i < 300; i++) turn();
	never_waited("the same file sent again");
	shut(false);
	CHECK(run(r, said, sizeof said) == 200, "Stop sending: %.40s", said);
	CHECK(run(q, said, sizeof said) == 200, "sent again: %.40s", said);
	CHECK(whole("PSP/stop.iso"), "the file sent again is not what was sent");

	/* The card stops at the end: no name and no answer before the file is on it */
	begin();
	q = start("PUT", put_path("end.iso", 0), g_bytes, sizeof g_bytes);
	CHECK(UNTIL(there("PSP/end.iso.part", &st) && st.st_size >= (FILE_BYTES - (3 << 20))), "end.iso did not come");
	shut(true);
	for (int i = 0; i < 2000; i++) turn();
	CHECK(!q->over && !there("PSP/end.iso", NULL), "a file took its name before it was on the card");
	never_waited("the end of a file");
	shut(false);
	CHECK(run(q, said, sizeof said) == 200 && whole("PSP/end.iso"), "the end: %.40s", said);

	/* A connection that breaks with the card shut, and goes on from what is there */
	begin();
	q = stalled("broken.iso");
	hang_up(q);
	for (int i = 0; i < 300; i++) turn();
	never_waited("a broken connection");
	shut(false);
	go_on("broken.iso", 2 << 20);

	/* A write the card refuses: said, and what is kept ends before it, so the file that goes on is whole */
	q = start("PUT", put_path("lost.iso", 0), g_bytes, sizeof g_bytes);
	CHECK(UNTIL(there("PSP/lost.iso.part", &st) && st.st_size >= (2 << 20)), "lost.iso did not begin");
	g_lose = true;
	CHECK(run(q, said, sizeof said) != 200, "a file the card did not take was called received");
	CHECK(!g_lose, "no write was lost");
	go_on("lost.iso", 0);

	/* Closed with the card shut, the part kept, over a file of the same name: that one is as it was */
	begin();
	q = start("PUT", put_path("plain.iso", 0), g_bytes, 1 << 20);
	(void)run(q, said, sizeof said);
	CHECK(strstr(said, " 4"), "a taken name was not refused: %.40s", said);
	{
		char rep[256];

		snprintf(rep, sizeof rep, "%s&replace=1", put_path("plain.iso", 0));
		q = start("PUT", rep, g_bytes, sizeof g_bytes);
		CHECK(UNTIL(there("PSP/plain.iso.part", &st) && st.st_size >= (2 << 20)), "the new one did not begin");
		shut(true);
		for (int i = 0; i < 300; i++) turn();
	}
	begin();
	hare_stop();
	never_waited("closing");
	(void)end(q, NULL, 0);
	CHECK(whole("PSP/plain.iso"), "the file there before was not left as it was");
	shut(false);
	CHECK(open_up(), "File Transfer did not open again");
	hare_drop_paused();
	CHECK(UNTIL(!there("PSP/plain.iso.part", NULL)), "the dropped part stayed");
	CHECK(whole("PSP/plain.iso"), "the file there before went");
	hare_stop();

	rm(g_root);
	if (failures) { printf("cardwait-check: %d FAILED\n", failures); return 1; }
	printf("cardwait-check: ok\n");
	return 0;
}
