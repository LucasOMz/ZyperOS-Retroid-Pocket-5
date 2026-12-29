/* SPDX-License-Identifier: GPL-3.0-only */
/* Music in Games > Off beside an older MP4 (src/mp4c.h, mp4c_game_hold): the
 * real client, src/mp4c.c, against a stand-in for its daemon that says one
 * number after another in READY. GAME_HOLD is 11's. A player below it is not
 * sent it and plays as it always did; one that has it is told at once, and
 * again when it is a new one.
 *
 *     mp4hold-check FOLDER */
#include "../src/mp4c.h"
#include "../src/mp4lib.h"
#include "../src/platform.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int fails, checks;

static void ck(int ok, int proto, const char *what)
{
	checks++;
	if (!ok) { printf("  FAIL a player at %d: %s\n", proto, what); fails++; }
}

/* ---- what mp4c.c needs of the launcher ---- */

static unsigned g_ms = 1000;
unsigned plat_now_ms(void) { return g_ms; }
bool plat_spawn_detached(char *const argv[], const char *const envkv[], const char *workdir)
{
	(void)argv; (void)envkv; (void)workdir;
	return true;
}
void ml_track_name(const char *file, char *out, int n) { snprintf(out, (size_t)n, "%s", file); }

/* ---- the daemon ---- */

static int g_ls = -1, g_c = -1, g_proto;
static char g_in[8192], g_said[8192];
static size_t g_have;

static void say(const char *l)
{
	if (g_c >= 0 && send(g_c, l, strlen(l), 0) < 0) return;
}

static void heard(const char *l)
{
	const char *path = strstr(l, "\tpath=");
	char out[700];

	snprintf(g_said + strlen(g_said), sizeof g_said - strlen(g_said), "%s\n", l);
	if (!strcmp(l, "STOP")) say("STATE\tstate=stopped\tpath=\n");
	if (strncmp(l, "PLAY\t", 5) || !path) return;
	snprintf(out, sizeof out, "STATE\tstate=playing\tpath=%.*s\nPOS\tat=0.0\tlen=100.0\n",
	         (int)strcspn(path + 6, "\t"), path + 6);
	say(out);
}

static void turn(void)
{
	for (int i = 0; i < 20; i++) {
		int c;
		ssize_t k;
		char *nl, l[64];

		mp4c_poll();
		if ((c = accept(g_ls, NULL, NULL)) >= 0) {
			if (g_c >= 0) close(g_c);
			g_c = c;
			fcntl(c, F_SETFL, O_NONBLOCK);
			g_have = 0;
			snprintf(l, sizeof l, "READY\tproto=%d\n", g_proto);
			say(l);
			say("STATE\tstate=stopped\tpath=\nSINK\tdevice=default\n");
		}
		while (g_c >= 0 && (k = recv(g_c, g_in + g_have, sizeof g_in - 1 - g_have, 0)) > 0) {
			g_have += (size_t)k;
			g_in[g_have] = '\0';
			while ((nl = strchr(g_in, '\n'))) {
				*nl = '\0';
				heard(g_in);
				g_have -= (size_t)(nl + 1 - g_in);
				memmove(g_in, nl + 1, g_have + 1);
			}
		}
		g_ms += 5;
	}
}

/* The daemon goes, and one that says `proto` is there for the next song */
static void player(int proto)
{
	g_proto = proto;
	g_said[0] = '\0';
	if (g_c >= 0) close(g_c);
	g_c = -1;
	turn();
	g_ms += 3000;
}

static int count(const char *what)
{
	int n = 0;

	for (const char *p = g_said; (p = strstr(p, what)); p += strlen(what)) n++;
	return n;
}

int main(int argc, char **argv)
{
	/* 1.1.2 says 7, 1.1.3-rc.1 9, then PLAY's play=, then GAME_HOLD; and the
	 * way back, a player older than the one before it */
	static const int SAYS[] = { 7, 9, 10, 11, 10, 11, 12 };
	static const char *const SONG[] = { "Music/A/01.mp3" };
	struct sockaddr_un sa = { .sun_family = AF_UNIX };

	if (argc != 2) return 2;
	signal(SIGPIPE, SIG_IGN);      /* the daemon's word to a client that has gone */
	snprintf(sa.sun_path, sizeof sa.sun_path, "%s/mp4hold.sock", argv[1]);
	setenv("ZYPEROS_MP4_SOCKET", sa.sun_path, 1);
	g_ls = socket(AF_UNIX, SOCK_STREAM, 0);
	if (bind(g_ls, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(g_ls, 4) != 0) { perror("socket"); return 1; }
	fcntl(g_ls, F_SETFL, O_NONBLOCK);
	mp4c_init("/nothing", "/card");

	for (size_t i = 0; i < sizeof SAYS / sizeof *SAYS; i++) {
		const int p = SAYS[i];
		const bool has = p >= 11;

		mp4c_game_hold(true);
		player(p);
		mp4c_play(SONG, 1, 0, 0, false, 1.0, "", "");
		turn();
		ck(count("PLAY\t") == 1 && mp4c_playing(), p, "a song asked for plays");
		ck(count("GAME_HOLD\ton=1\n") == (has ? 1 : 0), p, has ? "told of the hold as it comes" : "not sent a message it does not have");
		if (has) ck(count("GAME_HOLD") && strstr(g_said, "GAME_HOLD") < strstr(g_said, "PLAY\t"), p, "and before the song");
		mp4c_game_hold(false);
		turn();
		mp4c_game_hold(true);
		turn();
		ck(count("GAME_HOLD") == (has ? 3 : 0), p, "each change after it, and nothing below 11");
		mp4c_toggle();
		turn();
		ck(count("PAUSE\n") == 1, p, "a pause goes to it as before");
		/* Stopped before it goes: a song that plays as its player ends
		 * is asked of the next one again */
		mp4c_stop();
		turn();
	}
	printf("mp4hold: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
