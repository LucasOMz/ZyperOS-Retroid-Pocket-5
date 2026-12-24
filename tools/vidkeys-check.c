/* SPDX-License-Identifier: GPL-3.0-only */
/* check-vidkeys: what is kept of a video follows its file (src/vidkeys.h), in
 * a database of the handheld's own kind: a file renamed, a folder moved with
 * all that is in it, a name that only begins the same left alone, and a file
 * that takes another's name taking its place too. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/db.h"
#include "../src/vidkeys.h"

static int fails;
static db *d;

static void is(const char *key, const char *want)
{
	char v[64];

	db_get_str(d, key, v, sizeof v, "(none)");
	if (!strcmp(v, want)) return;
	printf("  FAIL %s is %s, want %s\n", key, v, want);
	fails++;
}

static void moved(const char *from, const char *to, int want)
{
	const int got = vidkeys_moved(d, from, to);

	if (got == want) return;
	printf("  FAIL %s to %s: %d rows moved, want %d\n", from, to, got, want);
	fails++;
}

#define S1 "Videos/Night Ferry/Season 1/"

int main(void)
{
	char dir[] = "/tmp/vidkeys-check-XXXXXX", path[64], cmd[96];

	if (!mkdtemp(dir)) return 2;
	snprintf(path, sizeof path, "%s/device.db", dir);
	if (!(d = db_open(path, DB_DEVICE))) return 2;
	db_set_str(d, "video." S1 "01.mp4", "900.0");
	db_set_str(d, "videoseen." S1 "01.mp4", "4 0");
	db_set_str(d, "videodelay." S1 "01.mp4", "2");
	db_set_str(d, "videoseen." S1 "02.mp4", "3 1");
	db_set_str(d, "video.Videos/Night Ferry 2/01.mp4", "77.0");
	db_set_str(d, "video.mode", "repeat one");

	moved(S1 "01.mp4", S1 "01 Low Tide.mp4", 3);
	is("video." S1 "01 Low Tide.mp4", "900.0");
	is("videoseen." S1 "01 Low Tide.mp4", "4 0");
	is("videodelay." S1 "01 Low Tide.mp4", "2");
	is("video." S1 "01.mp4", "(none)");
	is("videoseen." S1 "02.mp4", "3 1");

	moved("Videos/Night Ferry", "Videos/TV/Night Ferry", 4);
	is("video.Videos/TV/Night Ferry/Season 1/01 Low Tide.mp4", "900.0");
	is("videoseen.Videos/TV/Night Ferry/Season 1/02.mp4", "3 1");
	is("videoseen." S1 "02.mp4", "(none)");
	is("video.Videos/Night Ferry 2/01.mp4", "77.0");
	is("video.mode", "repeat one");

	/* Over a file that was there: that one's place is not the new one's */
	moved("Videos/Night Ferry 2/01.mp4", "Videos/TV/Night Ferry/Season 1/01 Low Tide.mp4", 1);
	is("video.Videos/TV/Night Ferry/Season 1/01 Low Tide.mp4", "77.0");
	is("videoseen.Videos/TV/Night Ferry/Season 1/01 Low Tide.mp4", "(none)");
	is("videodelay.Videos/TV/Night Ferry/Season 1/01 Low Tide.mp4", "(none)");
	is("videoseen.Videos/TV/Night Ferry/Season 1/02.mp4", "3 1");

	moved("Videos/Nothing.mp4", "Videos/Else.mp4", 0);
	moved("Videos/TV", "Videos/TV", 0);
	moved("", "Videos/TV", 0);

	db_close(d);
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
	if (system(cmd)) return 2;
	if (fails) { printf("check-vidkeys: %d failed\n", fails); return 1; }
	printf("check-vidkeys: a video's place, mark and delay go where its file or its folder goes\n");
	return 0;
}
