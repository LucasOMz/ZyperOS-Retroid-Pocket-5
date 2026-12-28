/* SPDX-License-Identifier: GPL-3.0-only */
/* The boot screen's words written on a thread of their own (src/boottheme.h).
 *
 * The boot partition is on the player's card, and the kernel has one writer
 * for the whole card: a small write there, a mount or an umount can wait
 * behind everything else the card still has to take. After a big copy over
 * Wi-Fi or the cable that is a minute on a slow card, and a step of the
 * brightness, which is one of the words, stood the home still for all of it
 * (an R36S, 2026-12-28). So the launcher's thread only hands the words over.
 *
 * The latest words win: those that come while a write goes on wait, one set
 * of them, and are written after it; a set replaced before its turn is never
 * written. One write at a time, so the order on the card is theirs. The
 * launcher's end, which a power-off, a port and Flash Drive all come through,
 * waits for the last of them (bootwrite_wait). A power cut before that leaves
 * the words of before, whole, as a cut write always did.
 *
 * All three are called from the launcher's thread. tools/bootwrite-check.c
 * holds the rules. */
#ifndef ZYPEROS_BOOTWRITE_H
#define ZYPEROS_BOOTWRITE_H

#include <stdbool.h>

/* `file` and `line` (boottheme_words') for `write`, which runs on the thread.
 * No thread to be had: here, at once */
void bootwrite_put(const char *file, const char *line, void (*write)(const char *file, const char *line));

/* Nothing waits and nothing is being written */
bool bootwrite_done(void);

/* Wait for that, and for the thread's end. Returns the ms it waited */
unsigned bootwrite_wait(void);

#endif
