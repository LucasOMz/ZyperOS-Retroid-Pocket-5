/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MIXLEVELS_H
#define ZYPEROS_MIXLEVELS_H

/* The first two values are the original mixgames setting on existing cards.
 * Keep the mode field the same size on the mix-v1 control socket. */
enum { MIX_MUSIC_ONLY = 0, MIX_BOTH = 1, MIX_OFF = 2, MIX_MODES };

/* Levels are stored in tenths. Full scale is an exact bypass. */
#define MIX_LEVELS 10
typedef struct { unsigned mode, game, player; } mix_levels;
#define MIX_DEFAULTS { MIX_MUSIC_ONLY, MIX_LEVELS, MIX_LEVELS }

#endif
