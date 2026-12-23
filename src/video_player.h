/* SPDX-License-Identifier: GPL-3.0-only */
/* What MP4's player has over a video beside its controls (DESIGN.md 11.93):
 * the card that names the next episode, what the pill says of where a video
 * goes on from, and X's More. The player itself, its keys, its picture and
 * its controls, is src/nowplaying_screen.c. */
#ifndef ZYPEROS_VIDEO_PLAYER_H
#define ZYPEROS_VIDEO_PLAYER_H

#include "app.h"

/* A queue of videos started, its first at second `at` */
void vplay_from(double at);
/* The player's screen opens, or stands still (locked): no card on it */
void vplay_still(void);
/* Each pass of the player with a video on it: true to draw a frame */
bool vplay_step(unsigned now);
/* The next card is up: A plays the next, B hides it */
bool vplay_card(void);
void vplay_card_hide(void);
/* The card, its foot at `foot`, with A's and B's hints on it (`keys`, 0 to
 * 1) where the controls that name them are away */
void vplay_draw(app *a, int foot, float keys);
/* The queue has played to its end: says what is next, or that it is finished */
void vplay_ended(void);
/* X: the video's More over `under`, which draws the player. True to lock. */
bool vplay_more(app *a, void (*under)(app *a, void *ctx));

/* The player on episode `ep` of show `al`, for a shot: `what` 0 the card
 * alone, 1 the card over the controls, 2 More, 3 More with the Sleep Timer at
 * the end, 4 the pill of a video that goes on from where it was left */
void vplay_shot(app *a, int al, int ep, int what);

#endif
