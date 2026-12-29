/* SPDX-License-Identifier: GPL-3.0-only */
/* What is being played, told to RetroAchievements (src/raplaying.c), with a
 * stand-in for curl that writes down what it is asked. Makes no request. */
#include "../src/raplaying.h"
#include "../src/net.h"
#include "../src/rafetch.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool g_in = true, g_up = true;
static int  g_http = 200, g_slow;
static char g_log[64][256];
static SDL_atomic_t g_n;
static int  g_bad;

bool ra_signed_in(void) { return g_in; }
void ra_creds_copy(char *u, size_t un, char *t, size_t tn) { snprintf(u, un, "me"); snprintf(t, tn, "tok"); }
bool net_online(void) { return g_up; }
long net_post_answer(const net_field *f, int n, char *out, size_t outn, int t, int *http)
{
	int at = SDL_AtomicGet(&g_n), i;
	(void)out; (void)outn; (void)t;
	g_log[at][0] = 0;
	for (i = 0; i < n; i++) {
		strcat(g_log[at], f[i].k); strcat(g_log[at], "="); strcat(g_log[at], f[i].v); strcat(g_log[at], "&");
	}
	SDL_AtomicAdd(&g_n, 1);
	if (g_slow) SDL_Delay(g_slow);
	*http = g_http;
	return g_http == 200 ? 2 : -1;
}
#define N SDL_AtomicGet(&g_n)
static void ok(bool c, const char *what)
{
	printf("%s: %s\n", c ? "ok" : "FAIL", what);
	if (!c) { g_bad++; for (int i = 0; i < N; i++) printf("   %d %s\n", i, g_log[i]); }
}
static void reset(void) { ra_playing_stop(); SDL_Delay(30); SDL_AtomicSet(&g_n, 0); }

int main(void)
{
	Uint32 t;
	/* first ping 100 ms, then every 200 */
	t = SDL_GetTicks(); g_slow = 60;
	ra_playing_start(14402, "abc", "Dragster & \"Co\"");
	ok(SDL_GetTicks() - t < 30, "a start waits for no request");
	SDL_Delay(30); 
	ok(N == 1 && !strcmp(g_log[0], "r=startsession&u=me&t=tok&g=14402&h=0&m=abc&"), "the session, with the game and its hash");
	g_slow = 0; SDL_Delay(170);
	ok(N == 2 && !strcmp(g_log[1], "r=ping&u=me&t=tok&g=14402&h=0&x=abc&m=Playing Dragster & \"Co\"&"), "the first ping, with the title");
	SDL_Delay(200); ok(N == 3, "then one an interval");
	ra_playing_pause(true); SDL_Delay(450); ok(N == 3, "none while the game is held");
	ra_playing_pause(false); SDL_Delay(40); ok(N == 4, "the one that came due, as it goes on");
	reset(); SDL_Delay(300); ok(N == 0, "none once the game is over");
	ra_playing_start(1, "", "A"); SDL_Delay(30); ra_playing_start(2, NULL, "B"); SDL_Delay(30);
	ok(N == 2 && strstr(g_log[1], "r=startsession&u=me&t=tok&g=2&h=0&") , "another game takes its place, with no hash");
	reset(); g_up = false; ra_playing_start(3, "h", "C"); SDL_Delay(250); ok(N == 0, "offline says nothing");
	g_up = true; SDL_Delay(130); ok(N == 1 && strstr(g_log[0], "startsession"), "a network that comes up is found");
	reset(); g_http = 401; ra_playing_start(4, "h", "D"); SDL_Delay(400); ok(N == 1, "a refusal is not asked again");
	reset(); g_http = 0; ra_playing_start(5, "h", "E"); SDL_Delay(250); ok(N >= 2 && N <= 4 && strstr(g_log[1], "startsession"), "no answer is asked again, the session first");
	g_http = 200; reset(); g_in = false; ra_playing_start(6, "h", "F"); SDL_Delay(200); ok(N == 0, "signed out says nothing");
	g_in = true; ra_playing_start(0, "h", "G"); SDL_Delay(100); ok(N == 0, "no id, nothing said");
	ra_playing_show(false); ra_playing_start(8, "h", "I"); SDL_Delay(250);
	ok(N == 0 && !ra_playing_shown(), "Show Game on Profile off: nothing said");
	ra_playing_show(true); ra_playing_start(8, "h", "I"); SDL_Delay(30); ok(N == 1, "on: said");
	ra_playing_show(false); SDL_Delay(300); ok(N == 1, "turned off in a game: no ping after");
	ra_playing_show(true);
	ra_playing_start(7, "h", "H"); ra_playing_quit();
	SDL_Delay(100);
	printf(g_bad ? "%d failed\n" : "all passed\n", g_bad);
	return g_bad != 0;
}
