/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DIATOM_MIXGAME_H
#define DIATOM_MIXGAME_H

/* A handheld's port in a session with one output for the game and the music
 * (ZyperOS's src/mixbus.h). The game has one input there. The volume's pop
 * has one of its own beside it, an interface sound's: it says how loud the
 * sound is now, and must be heard over a song with the game's level at 0,
 * and never be boosted with the game. */

#include "../../src/mixbus.h"

typedef struct {
	mix_client game, pop;
	float      headroom;    /* the codec's, 1 none */
} mix_game;

/* Connected, or connected again where the worker it had has ended. False
 * when there is none to connect to. */
static inline bool mixgame_join(mix_game *m, float headroom)
{
	m->headroom = headroom;
	if (m->game.q && mix_lost(&m->game)) mix_leave(&m->game, false);
	return mix_join_gain(&m->game, MIX_GAME, headroom);
}

/* The launcher states the device again after it started another worker */
static inline bool mixgame_there(const mix_game *m)
{
	return m->game.q && !mix_lost(&m->game);
}

static inline void mixgame_leave(mix_game *m)
{
	mix_leave(&m->game, false);
	mix_leave(&m->pop, false);
}

/* `n` frames of `mono` as one sound, in place of one still playing */
static inline bool mixgame_pop(mix_game *m, const int16_t *mono, size_t n, float left, float right)
{
	static int16_t pcm[2 * MIX_CAP];
	size_t i;

	if (!m->game.q) return false;
	if (m->pop.q && mix_lost(&m->pop)) mix_leave(&m->pop, false);
	if (!mix_join_gain(&m->pop, MIX_UI, m->headroom)) return true;   /* no output: no pop */
	if (n > MIX_CAP) n = MIX_CAP;
	for (i = 0; i < n; i++) {
		pcm[2 * i]     = (int16_t)((float)mono[i] * left);
		pcm[2 * i + 1] = (int16_t)((float)mono[i] * right);
	}
	mix_discard(&m->pop);
	mix_write(&m->pop, pcm, n);
	return true;
}

#endif
