/* SPDX-License-Identifier: GPL-3.0-only */
#include "../src/mp4home.h"
#include "../src/mp4queue.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
	const mh_item all[] = { MH_FEATURE, MH_MUSIC, MH_VIDEO, MH_BOOKS, MH_SEARCH };
	const mh_item only[] = { MH_FEATURE, MH_VIDEO, MH_SHOWS, MH_FILMS, MH_SEARCH };
	const mh_item video[] = { MH_MIX, MH_CONTINUE, MH_CLIPS, MH_SHOWS, MH_FILMS, MH_FOLDERS };
	const mh_item sparse[] = { MH_CONTINUE, MH_SHOWS, MH_FOLDERS };
	muq q = { 0 };
	int i, j;

	assert(mh_step(all, 5, 0, 0, 1, false, MH_VIDEO) == 2);
	assert(mh_step(all, 5, 2, 0, -1, false, MH_VIDEO) == 0);
	assert(mh_step(all, 5, 4, 1, 0, true, MH_VIDEO) == 4);
	assert(mh_step(all, 5, 4, 1, 0, false, MH_VIDEO) == 1);
	assert(mh_step(only, 5, 0, 0, 1, false, MH_VIDEO) == 1);
	assert(mh_step(video, 6, 0, 0, 1, false, MH_VIDEO) == 2);
	assert(mh_step(video, 6, 1, 0, 1, false, MH_VIDEO) == 3);
	assert(mh_step(video, 6, 3, 0, -1, false, MH_VIDEO) == 1);
	assert(mh_step(video, 6, 2, -1, 0, false, MH_VIDEO) == 5);
	assert(mh_step(sparse, 3, 0, 0, 1, false, MH_VIDEO) == 1);
	assert(mh_step(sparse, 3, 2, 0, -1, false, MH_VIDEO) == 0);
	assert(mh_step(sparse, 1, 0, 1, 0, false, MH_VIDEO) == 0);
	assert(mh_step(NULL, 0, 0, 0, 1, false, MH_VIDEO) == 0);
	assert(muq_init(&q, 17, 8, MUQ_SHUFFLE, 42));
	for (i = 0; i < 17; ++i) {
		assert(q.order[i] >= 0 && q.order[i] < 17);
		for (j = 0; j < i; ++j) assert(q.order[j] != q.order[i]);
	}
	assert(q.order[0] == 8);
	muq_free(&q);
	puts("mp4home: category focus, held edges, two shortcuts, sparse rows and shuffled permutation passed");
	return 0;
}
