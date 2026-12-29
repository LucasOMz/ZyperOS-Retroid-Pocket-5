/* The tape a rewind goes back along (src/rewind.h), on a machine of the
 * test's own: its memory is a function of every button it was ever told, so
 * one wrong bit, one frame too many or one answer out of place is another
 * machine, and shows. Links src/rewind.c and LZ4 and nothing else. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rewind.h"

static int g_fail, g_pass;

static void ck(int cond, const char *what)
{
	if (cond) { g_pass++; return; }
	g_fail++;
	printf("  FAIL %s\n", what);
}

enum { MEM = 60000, W = 64, H = 48, LONGEST = 6000 };
static struct { uint32_t frame, sum; size_t n; uint8_t mem[MEM]; } M;
static uint32_t sums[LONGEST];          /* the machine at each moment, as it was first */
static uint16_t px[W * H];
static bool vary, refuse;
/* This plays thousands of frames a second, which leaves the packing behind and
 * pictures out, as designed. `steady`: not here, each frame packed before the next. */
static bool steady;
static int  dupes;                      /* which of every two frames draws nothing: 1 or 2 */

static size_t size(void *c) { (void)c; return 16 + M.n; }
static bool take(void *c, void *to, size_t n)
{
	(void)c;
	if (refuse || n != 16 + M.n) return false;
	memset(to, 0, 16);
	memcpy(to, &M.frame, 4);
	memcpy((uint8_t *)to + 4, &M.sum, 4);
	memcpy((uint8_t *)to + 16, M.mem, M.n);
	return true;
}
static bool put(void *c, const void *from, size_t n)
{
	(void)c;
	memcpy(&M.frame, from, 4);
	memcpy(&M.sum, (const uint8_t *)from + 4, 4);
	M.n = n - 16;
	memset(M.mem, 0, sizeof M.mem);
	memcpy(M.mem, (const uint8_t *)from + 16, M.n);
	return true;
}
static uint64_t now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
static const rw_core CORE = { size, take, put, NULL, now_us };

static int16_t asked(int16_t v)
{
	if (rw_replaying()) return rw_replay_input();
	rw_input(v);
	return v;
}
static uint32_t whole(void)
{
	uint32_t h = M.sum ^ M.frame;
	size_t i;

	for (i = 0; i < M.n; i++) h = h * 16777619u ^ M.mem[i];
	return h;
}
/* One frame: a number of questions that is not the same each time */
static void run(void)
{
	int i, q = 1 + (int)(M.frame % 5);

	for (i = 0; i < q; i++) M.sum = M.sum * 31u + (uint16_t)asked((int16_t)(rand() & 0x7fff));
	for (i = 0; i < 40; i++) M.mem[(M.sum + (uint32_t)i * 977u) % M.n] ^= (uint8_t)(M.sum >> (i % 24));
	/* Past its end there is nothing, as a state says nothing of it */
	if (vary && M.frame % 37 == 0) {
		M.n = MEM - (M.sum % 5000);
		memset(M.mem + M.n, 0, MEM - M.n);
	}
	M.frame++;
	for (i = 0; i < W * H; i++) px[i] = (uint16_t)(M.frame + (uint32_t)i / 9u);
}
static void play(int n)
{
	while (n--) {
		rw_frame_begin(1e9);
		run();
		rw_frame_end(dupes && M.frame % 2 == (unsigned)dupes - 1 ? NULL : px, W, H, W * 2, 2);
		if (steady) {
			rw_stats s;

			rw_figures(&s);
		}
		sums[rw_last()] = whole();
	}
}
/* Lets go at `at`: the machine there is the one that was there */
static bool land(long at)
{
	int behind, i;

	if (!rw_land(at, &behind)) return false;
	for (i = 0; i < behind; i++) { rw_replay(i); run(); }
	rw_replay_end();
	return whole() == sums[at] && rw_last() == at;
}
static void fresh(double seconds, size_t room)
{
	rw_stop();
	memset(&M, 0, sizeof M);
	M.n = MEM - 100;
	sums[0] = whole();
	ck(rw_start(&CORE, seconds, 60.0, room), "it starts");
}

int main(void)
{
	int i, bad = 0;
	uint32_t live, first;
	rw_pic p;

	srand(7);
	/* Every distance back, one after another from a new game each */
	for (i = 0; i < 40; i++) {
		fresh(30, 64u << 20);
		play(200);
		ck(rw_hold(), "it holds");
		bad += !land(200 - i);
	}
	ck(!bad, "any of the last 40 frames is landed on exactly");

	/* Long play, many rewinds, sizes that change, undone or not */
	for (vary = 0; ; vary = 1) {
		fresh(10, 64u << 20);
		bad = 0;
		play(900);
		for (i = 0; i < 25; i++) {
			long at;

			live = whole();
			bad += !rw_hold();
			if (whole() != live) bad++;
			ck(rw_last() - rw_first() >= (i ? 1 : 600) && rw_last() - rw_first() < 700, "10 seconds are kept");
			at = rw_first() + rand() % (rw_last() - rw_first() + 1);
			bad += !land(at);
			play(rand() % 500);
		}
		ck(!bad, vary ? "25 rewinds with a state that changes size" : "25 rewinds are exact");
		if (vary) break;
	}
	vary = false;

	steady = true;
	/* The picture: the one of the moment asked, or the one just before it */
	fresh(30, 64u << 20);
	play(300);
	rw_hold();
	for (bad = 0, i = 300; i >= 1; i--)
		bad += !rw_show(i, &p) || p.at > i || p.at < i - 1 ||
		       ((const uint16_t *)p.px)[0] != p.at || p.w != W || p.h != H || p.bpp != 2;
	for (i = 1; i <= 300; i++) bad += !rw_show(i, &p) || ((const uint16_t *)p.px)[0] != p.at || p.at < i - 1;
	ck(!bad, "each moment's picture, both ways");
	ck(rw_show(0, &p) && p.at == 1, "before the first picture, the first");

	/* A game that draws every other frame, the odd ones or the even */
	ck(land(100), "back 200 frames, before a new game");
	for (dupes = 1; dupes <= 2; dupes++) {
		fresh(30, 64u << 20);
		play(300);
		rw_hold();
		for (bad = 0, i = 300; i >= 3; i--) bad += !rw_show(i, &p) || p.at > i || p.at < i - 1;
		ck(!bad, "all the pictures of a game at half the rate");
		land(300);
	}
	dupes = 0;
	fresh(30, 64u << 20);
	play(300);
	rw_hold();

	/* Undo: back to the moment the rewind began, and the tape whole again */
	ck(land(100), "back 200 frames");
	ck(rw_can_undo(), "there is a rewind to undo");
	first = sums[140];
	play(50);
	ck(sums[140] != first, "played differently");
	ck(rw_undo() && whole() == sums[300] && rw_last() == 300, "undone");
	sums[140] = first;
	ck(!rw_can_undo(), "once");
	play(1);
	rw_hold();
	ck(land(140), "and the tape before it is whole");

	/* Two rewinds close together are one, whichever way the second goes */
	for (i = 0; i < 3; i++) {
		const long second = i == 0 ? 60 : i == 1 ? 130 : 100;
		uint32_t was;

		fresh(30, 64u << 20);
		play(300);
		was = whole();
		rw_hold();
		ck(land(100), "the first");
		play(60);
		rw_hold();
		ck(land(second), "the second");
		play(20);
		ck(rw_undo() && whole() == was && rw_last() == 300, "both undone at once");
	}
	/* What was seen of the old tape is there after it is undone */
	rw_hold();
	{
		ck(rw_show(90, &p) && p.at == 89, "its pictures");
	}
	land(300);

	/* Played on for longer than an undo is kept, or past where it began */
	fresh(30, 64u << 20);
	play(1500);
	rw_hold();
	land(600);
	play(RW_UNDO_SECONDS * 60);
	ck(rw_can_undo(), "10 seconds on, still");
	play(2);
	ck(!rw_can_undo(), "and not after");
	rw_hold();
	land(rw_last() - 100);
	play(100);
	ck(!rw_can_undo(), "nor past where the rewind began");

	/* A cut: the machine is another one between two frames */
	fresh(30, 64u << 20);
	play(100);
	M.sum ^= 0x5a5a;
	M.mem[7] ^= 1;
	rw_cut();
	play(100);
	rw_hold();
	ck(land(150), "after a state was loaded, exact");
	rw_hold();
	ck(land(60), "and before it");
	M.sum ^= 1;
	rw_cut();
	live = whole();
	ck(rw_hold() && land(rw_last()) == false && whole() == live, "a cut and a hold with no frame between");

	/* The room: the oldest go, and what is left is right */
	fresh(30, 200u << 10);
	play(1500);
	rw_hold();
	{
		rw_stats s;

		rw_figures(&s);
		ck(s.bytes <= (200u << 10) + 20000 && s.moments > 60 && s.moments < 1500, "it stays in its room");
	}
	ck(land(rw_first()), "the oldest there is, exact");

	/* A core that stops giving states: no rewind, and nothing else */
	refuse = true;
	play(30);
	ck(!rw_on() && !rw_hold(), "a core that refuses ends it");
	refuse = false;
	rw_stop();
	ck(!rw_on() && !rw_can_undo(), "stopped");

	printf("rewind: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail != 0;
}
