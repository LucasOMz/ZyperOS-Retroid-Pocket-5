/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RAPLAYING_H
#define ZYPEROS_RAPLAYING_H
#include <stdbool.h>

/* What is being played, told to RetroAchievements while it is played: the
 * profile's "currently playing", and what reads it (a Discord status made
 * from the account, for one).
 *
 * Two requests, the ones every RetroAchievements client makes: `startsession`
 * once the game runs, then a `ping` with "Playing <title>" at 30 seconds and
 * every two minutes after. All of it on a thread of its own, after the game
 * is on screen, so a start waits for none of it. Nothing is kept for later:
 * with no network, or signed out, nothing is said, and a network that comes
 * up in the middle of a game is found at the next look.
 *
 * Only a game with an achievement set is told, since the set is where its
 * RetroAchievements id comes from. Main thread only, all of these, and none
 * of them waits. */

/* MENU > Connections > RetroAchievements > Show Game on Profile, in the
 * device database as "on" or "off". On as it ships, as in other clients. Off,
 * neither request is made, and a game running then is not told again. */
#define RA_PLAYING_KEY "cheevos.playing"
bool ra_playing_shown(void);
void ra_playing_show(bool on);

/* The game now running: its RetroAchievements id, its ROM's hash ("" or NULL
 * where unknown) and its title. Replaces the one before. */
void ra_playing_start(int game, const char *hash, const char *title);
/* A menu, the lock or a shut lid holds the game: no pings until it goes on */
void ra_playing_pause(bool paused);
/* The game is over */
void ra_playing_stop(void);
/* The launcher is on its way out: told, not waited for */
void ra_playing_quit(void);

#endif
