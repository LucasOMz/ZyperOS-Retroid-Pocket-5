/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_VIDKEYS_H
#define ZYPEROS_VIDKEYS_H

/* What the handheld's database keeps of a video by its path on the card, one
 * row each: where it was left, whether it is watched, and its subtitles'
 * delay. A file that moves or takes another name has them moved with it. */

#include "db.h"

#define VIDKEY_PLACE "video."
#define VIDKEY_SEEN  "videoseen."
#define VIDKEY_DELAY "videodelay."

/* `from` is now `to`, both relative to the card ("Videos/..."), a file or a
 * folder with all that is in it. What was kept of a file `to` replaced goes.
 * Returns how many rows moved. */
int vidkeys_moved(db *d, const char *from, const char *to);

#endif
