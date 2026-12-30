/* SPDX-License-Identifier: GPL-3.0-only */
/* A deterministic output for the actual worker. No audio device or window.
 * Including the implementation also lets us exercise four queues at the
 * same instant, independently of how the OS schedules the producers. */
#include "../src/mixbus.c"
#include <assert.h>
#include <limits.h>

static const mix_levels together = { MIX_BOTH, MIX_LEVELS, MIX_LEVELS };
static int trace = -1, opens, closes;
static int16_t samples[2 * MIX_PERIOD];
static int count;
static long latency;

bool pcm_out_open(pcm_out *o, const char *device)
{
	assert(!o->pcm);
	if (!strcmp(device, "bt_refused")) {
		assert(trace >= 0 && write(trace, "F", 1) == 1);
		return false;
	}
	assert(!strcmp(device, (opens == 1 || opens == 2) ? "bt_test" : "default"));
	o->pcm = o;
	opens++;
	return true;
}

void pcm_out_close(pcm_out *o, bool drain)
{
	assert(o->pcm);
	if (trace >= 0 && !drain) assert(write(trace, "C", 1) == 1);
	o->pcm = NULL;
	closes++;
}

bool pcm_out_write(pcm_out *o, const int16_t *buf, int frames)
{
	assert(o->pcm && frames > 0 && frames <= (int)MIX_PERIOD);
	assert(opens == closes + 1);
	count = frames;
	memcpy(samples, buf, 2 * frames * sizeof *buf);
	if (trace >= 0)
		assert(write(trace, samples, 2 * frames * sizeof *buf) == (ssize_t)(2 * frames * sizeof *buf));
	return true;
}

long pcm_out_delay(pcm_out *o) { assert(o->pcm); return latency; }

static void block(int16_t *buf, int n, int v)
{
	for (int i = 0; i < n; i++) {
		buf[2 * i] = (int16_t)v;
		buf[2 * i + 1] = (int16_t)-v;
	}
}

static void simultaneous(void)
{
	static mix_ring rings[MIX_COUNT];
	static int16_t buf[2 * (MIX_CAP + 1)];
	input sources[INPUTS] = { 0 };
	mix_client client[MIX_COUNT] = { 0 };
	struct pollfd fds[INPUTS] = { 0 };
	pcm_out out = { 0 };
	int gain = PCMMIX_UNITY;

	assert(pcm_out_open(&out, "default"));
	for (unsigned i = MIX_GAME; i <= MIX_UI; i++) {
		sources[i].q = client[i].q = &rings[i];
		sources[i].source = i;
		sources[i].local_gain = 1;
		/* Deliberately wrap the unsigned cursor AND the ring. */
		rings[i].read = rings[i].written = UINT_MAX - 100;
		block(buf, MIX_CAP + 1, i * 100);
		assert(mix_write(&client[i], buf, MIX_CAP + 1) == MIX_CAP);
		assert(mix_write(&client[i], buf, 1) == 0);
	}
	assert(render(fds, sources, &out, &gain, false, true, together));
	assert(count == MIX_PERIOD);
	for (int i = 0; i < count; i++) assert(samples[2*i] == 1000 && samples[2*i+1] == -1000);
	/* 512 frames in the decoder, including a partially handed-off
	 * block. Crossing a seek must immediately forget the old cursor. */
	unsigned submitted = rings[MIX_PLAYER].written + 512;
	assert(mix_outstanding(&client[MIX_PLAYER], submitted, false) == MIX_CAP - MIX_PERIOD + 512);
	mix_discard(&client[MIX_PLAYER]);
	assert(mix_outstanding(&client[MIX_PLAYER], submitted, false) == 512);
	assert(render(fds, sources, &out, &gain, false, true, together));
	assert(samples[0] == 800 && mix_queued(&client[MIX_PLAYER]) == 0);
	assert(mix_queued(&client[MIX_GAME]) == MIX_CAP - 2 * MIX_PERIOD);
	assert(render(fds, sources, &out, &gain, true, true, together));
	assert(!gain && !samples[2 * count - 1]);
	for (unsigned i = MIX_GAME; i <= MIX_UI; i++) mix_discard(&client[i]);
	assert(render(fds, sources, &out, &gain, false, true, together));
	block(buf, 300, 30000);
	assert(mix_write(&client[MIX_PLAYER], buf, 300) == 300);
	assert(mix_write(&client[MIX_GAME], buf, 300) == 300);
	gain = PCMMIX_UNITY;
	assert(render(fds, sources, &out, &gain, false, false, together));
	assert(count == 300 && samples[0] > 32000 && samples[1] < -32000);
	/* Controller messages alone never mute the game. No samples from
	 * the player means no music, even when its connection stays open. */
	mix_discard(&client[MIX_PLAYER]);
	const mix_levels only = MIX_DEFAULTS;
	const mix_levels balance = { MIX_BOTH, 5, 2 };
	block(buf, MIX_PERIOD, 1000);
	assert(mix_write(&client[MIX_GAME], buf, MIX_PERIOD) == MIX_PERIOD);
	assert(render(fds, sources, &out, &gain, false, false, only));
	assert(samples[2*MIX_PERIOD-2] == 1000);
	for (int turn = 0; turn < 4; turn++) {
		mix_levels levels = turn < 2 ? only : balance;
		block(buf, MIX_PERIOD, 1000);
		assert(mix_write(&client[MIX_GAME], buf, MIX_PERIOD) == MIX_PERIOD);
		block(buf, MIX_PERIOD, 500);
		assert(mix_write(&client[MIX_PLAYER], buf, MIX_PERIOD) == MIX_PERIOD);
		assert(render(fds, sources, &out, &gain, false, false, levels));
		int want = turn < 2 ? 500 : 599; /* 0.2 in Q15 rounds down */
		assert(samples[2*MIX_PERIOD-2] == want && samples[2*MIX_PERIOD-1] == -want);
		if (turn == 1 || turn == 3)
			for (int k = 0; k < count; k++) assert(samples[2*k] == want);
	}
	/* Off takes effect even before the player's pause reaches its queue.
	 * The game keeps its own level, even at full player volume. */
	const mix_levels off = { MIX_OFF, 5, MIX_LEVELS };
	for (int turn = 0; turn < 2; turn++) {
		block(buf, MIX_PERIOD, 1000);
		assert(mix_write(&client[MIX_GAME], buf, MIX_PERIOD) == MIX_PERIOD);
		block(buf, MIX_PERIOD, 500);
		assert(mix_write(&client[MIX_PLAYER], buf, MIX_PERIOD) == MIX_PERIOD);
		assert(render(fds, sources, &out, &gain, false, turn == 0, off));
		assert(samples[2*MIX_PERIOD-2] == 500 && samples[2*MIX_PERIOD-1] == -500);
		assert(!mix_queued(&client[MIX_PLAYER]));
		if (turn) for (int k = 0; k < count; k++) assert(samples[2*k] == 500);
	}
	/* A late music period must not briefly unmute a running game. */
	for (int i = 0; i < 2; ++i) {
		assert(mix_write(&client[MIX_GAME], buf, MIX_PERIOD) == MIX_PERIOD);
		assert(render(fds, sources, &out, &gain, false, false, only));
		assert(samples[2*MIX_PERIOD-2] == 0);
	}
	mix_discard(&client[MIX_PLAYER]);
	assert(mix_write(&client[MIX_GAME], buf, MIX_PERIOD) == MIX_PERIOD);
	assert(render(fds, sources, &out, &gain, false, false, only));
	assert(samples[2*MIX_PERIOD-2] == 500);
	/* A hardware queue full of music must never count against an
	 * idle game's queue or get billed to it on the next launch. */
	latency = MIX_CAP;
	assert(mix_write(&client[MIX_PLAYER], buf, MIX_PERIOD) == MIX_PERIOD);
	assert(render(fds, sources, &out, &gain, false, false, together));
	assert(!mix_pending(&client[MIX_GAME]) && mix_pending(&client[MIX_PLAYER]) > 0);
	latency = 0;
	sources[MIX_GAME].local_gain = 0.5f;
	assert(mix_write(&client[MIX_GAME], buf, MIX_PERIOD) == MIX_PERIOD);
	assert(render(fds, sources, &out, &gain, false, true, together));
	assert(samples[2*MIX_PERIOD-2] == 250);
	assert(mix_write(&client[MIX_GAME], buf, MIX_PERIOD) == MIX_PERIOD);
	assert(render(fds, sources, &out, &gain, false, false, together));
	assert(samples[2*MIX_PERIOD-2] == 500);
	pcm_out_close(&out, false);
}

/* A producer in a different process. The silent game must neither block
 * music nor reopen the device. Verify every sample over several wraps. */
int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "--audio-mix")) {
		trace = STDOUT_FILENO;
		return mix_worker(3);
	}
	alarm(15);
	simultaneous();
	int pipefd[2];
	char name[64];
	mix_client game = { 0 }, player = { 0 };
	int16_t buf[2 * MIX_PERIOD], got[2 * MIX_PERIOD];

	assert(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, pipefd) == 0);
	int saved = dup(STDOUT_FILENO);
	assert(saved >= 0 && dup2(pipefd[1], STDOUT_FILENO) >= 0);
	snprintf(name, sizeof name, "mix-test-%ld", (long)getpid());
	assert(!setenv("ZYPEROS_MIX_V1", name, 1));
	assert(mix_route("", "", false, together));
	assert(dup2(saved, STDOUT_FILENO) >= 0);
	close(saved);
	assert(mix_join(&game, MIX_GAME));
	assert(mix_join(&player, MIX_PLAYER));
	close(pipefd[1]);
	for (int k = 0; k < 60; k++) {
		int n = k % 2 == 0 ? MIX_PERIOD : 173;
		mix_client *s = k < 10 || k >= 48 ? &game : &player;
		block(buf, n, 100 + k);
		assert(mix_write_all(s, buf, n));
		size_t need = 2 * n * sizeof *got;
		assert(read(pipefd[0], got, sizeof got) == (ssize_t)need);
		if (k) assert(!memcmp(buf, got, need));
	}
	/* The fake device announces a physical close. A same-peer reconnect
	 * with a new generation must get a fresh PCM too. The producers and
	 * their cursors survive all three changes. */
	for (int k = 0; k < 3; k++) {
		char event;
		assert(mix_route(k == 2 ? "" : "bt_test", k == 0 ? "1" : k == 1 ? "2" : "", false, together));
		assert(read(pipefd[0], &event, 1) == 1 && event == 'C');
		block(buf, MIX_PERIOD, 1000);
		assert(mix_write_all(&game, buf, MIX_PERIOD));
		assert(read(pipefd[0], got, sizeof got) == sizeof got);
		assert(got[0] < 1000 && got[2 * MIX_PERIOD - 2] == 1000);
	}
	/* Fail the next headset open. Both waiting producers must receive
	 * the same failure. Neither may send a private block to the codec. */
	char event;
	assert(mix_route("bt_refused", "3", false, together));
	assert(read(pipefd[0], &event, 1) == 1 && event == 'C');
	MIX_STORE(&game.q->waiting, 1);
	MIX_STORE(&player.q->waiting, 1);
	assert(mix_write(&game, buf, MIX_PERIOD) == MIX_PERIOD);
	assert(read(pipefd[0], &event, 1) == 1 && event == 'F');
	mix_client *clients[] = { &game, &player };
	for (int i = 0; i < 2; i++) {
		mix_client *s = clients[i];
		struct pollfd f = { .fd = s->fd, .events = POLLIN };
		assert(poll(&f, 1, -1) == 1);
		assert(recv(s->fd, &event, 1, 0) == 1 && event == 'e');
		assert(MIX_LOAD(&s->q->failed) && !mix_queued(s));
		assert(mix_write(s, buf, MIX_PERIOD) == 0);
	}
	assert(mix_release());
	mix_leave(&game, true);
	mix_leave(&player, true);
	close(pipefd[0]);
	puts("ok: stereo mix, levels, ducking, wrap, backpressure, seek, mute, peaks, delay, reconnect and output failure");
	return 0;
}
