/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_VIDEO_SCREEN_H
#define ZYPEROS_VIDEO_SCREEN_H

#include "app.h"

/* MP4's video pages (src/video_screen.c, DESIGN.md 11.93) */

/* The Videos page: Continue Watching, Shows, Films, Recently Added, each a
 * list. `now` opens straight onto the player, with the page under it. How it
 * was left. */
mp4_exit video_library(app *a, bool now);

/* A video of the queue, by its path: whether it is an episode of a show,
 * where it is among the library's tracks (-1 not there), and the name of its
 * season ("Season 2"). False with no season to name. */
bool video_is_episode(const char *track);
int  video_index(const char *track);
bool video_season_of(const char *track, char *out, size_t n);
/* What the next card says of `track`, after `now`: "4 · Two Lamps", with the
 * season before it where that one is new */
void video_next_name(const char *track, const char *now, char *out, size_t n);
/* `track` played to its end with nothing going on by itself: what is left to
 * say, the show's next episode or that it, or the film, is finished */
void video_end_words(const char *track, char *out, size_t n);

/* The page of show `al`: its episodes, a tab for each of its seasons on L1
 * and R1, the cursor on the episode to watch. `now` opens straight onto the
 * player, with the page under it. How it was left. */
mp4_exit video_show_page(app *a, int al, bool now);

/* What a video is called over its picture: "S1 E3 · Harbor Watch" for an
 * episode, a film's title. `track` is relative to the card. False for one
 * the library does not have. */
bool video_title(const char *track, char *out, size_t n);

/* For --shot (--music video-PAGE [N [ROW]]): one frame of the page `page`
 * ("library" on its row `arg`; "list" `arg`, 0 to 3; "show", the `arg`th on the
 * card), the cursor on `row`, a show's counted through every season */
void video_shot(app *a, const char *page, int arg, int row);

#endif
