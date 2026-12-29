/* SPDX-License-Identifier: GPL-3.0-only */
/* One owner of the physical PCM. The launcher publishes the resolved
 * destination and its connection generation. No game or song owns it. */
#include "mixbus.h"
#ifdef __linux__
#include "pcm_out.h"
#include "pcmmix.h"

#include "spawn.h"
#include <sys/stat.h>

/* Bind before spawning. The kernel queues registrations while the worker
 * starts. The launcher never waits for an ALSA open or a worker reply. */
static int start_worker(void)
{
	int listener = mix_socket(true);
	char *args[] = { "/proc/self/exe", "--audio-mix", NULL };

	if (listener < 0) {
		if (errno == EADDRINUSE) return mix_socket(false);  /* music survived the launcher */
		return -1;
	}
	long pid = spawn_server(args, listener);
	int err = errno;
	close(listener);
	if (pid < 0) { errno = err; return -1; }
	return mix_socket(false);
}

static int control_fd = -1;
static bool stopped;

/* A standalone port opens a Bluetooth PCM itself. The launcher exits
 * before that process starts. Only this exclusive transfer needs an
 * acknowledgement. Diatom, MP4 and UI never wait for a handover. */
bool mix_release(void)
{
	if (control_fd < 0) return !stopped;
	struct pollfd pfd = { .fd = control_fd, .events = POLLIN };
	mix_request end = { .source = MIX_CONTROL };
	char ack;
	int r = -1;
	if (!mix_send(control_fd, &end, -1)) {
		do r = poll(&pfd, 1, -1); while (r < 0 && errno == EINTR);
	}
	bool ok = r > 0 && recv(control_fd, &ack, 1, 0) == 1 && ack == 'd';
	close(control_fd);
	control_fd = -1;
	stopped = true;
	return ok;
}

bool mix_route(const char *device, const char *link, bool mute, mix_levels levels)
{
	static mix_request sent;
	mix_request req = { .source = MIX_CONTROL, .mute = mute, .levels = levels };

	snprintf(req.device, sizeof req.device, "%s", *device ? device : "default");
	snprintf(req.link, sizeof req.link, "%s", link);
	if (stopped) return false;
	if (control_fd < 0) control_fd = start_worker();
	if (control_fd < 0) {
		perror("mix: starting worker");
		stopped = true;
		return false;
	}
	if (!memcmp(&req, &sent, sizeof req)) return true;
	if (mix_send(control_fd, &req, -1)) {
		perror("mix: sending route");
		close(control_fd);
		control_fd = -1;
		stopped = true;
		return false;
	}
	sent = req;
	return true;
}

typedef struct {
	mix_ring *q;
	unsigned source, generation;
	float local_gain;
	int gain;
	bool started;
} input;

static bool receive(int fd, input *in, mix_request *route)
{
	mix_request msg;
	struct iovec iov = { .iov_base = &msg, .iov_len = sizeof msg };
	union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof(int))]; } control;
	struct msghdr m = { .msg_control = control.buf, .msg_controllen = sizeof control.buf,
	                     .msg_iov = &iov, .msg_iovlen = 1 };
	ssize_t n = recvmsg(fd, &m, MSG_CMSG_CLOEXEC);
	struct cmsghdr *c = CMSG_FIRSTHDR(&m);

	if (n < 0) { perror("mix: receiving request"); return false; }
	if (!n) return false;
	if (!c) {
		if (n == 1 && in->q) return true;  /* wake */
		if (n != sizeof msg || msg.source != MIX_CONTROL || in->q ||
		    msg.levels.mode >= MIX_MODES || msg.levels.game > MIX_LEVELS || msg.levels.player > MIX_LEVELS ||
		    !memchr(msg.device, 0, sizeof msg.device) || !memchr(msg.link, 0, sizeof msg.link))
			return false;
		*route = msg;
		return true;
	}
	if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS ||
	    c->cmsg_len != CMSG_LEN(sizeof(int))) return false;
	int mem;
	struct stat st;
	memcpy(&mem, CMSG_DATA(c), sizeof mem);
	bool valid = n == sizeof msg && msg.source > MIX_CONTROL && msg.source < MIX_COUNT &&
	             msg.local_gain > 0 && msg.local_gain <= 1 &&
	             !in->q && !fstat(mem, &st) && st.st_size == sizeof(mix_ring);
	if (valid) {
		mix_ring *q = mmap(NULL, sizeof *q, PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0);
		if (q == MAP_FAILED) valid = false;
		else { in->source = msg.source; in->local_gain = msg.local_gain; in->q = q; }
	}
	close(mem);
	return valid;
}

/* Single consumer. A seek discards at most the outstanding data of that
 * source. A previously consumed cursor can never move read backwards. */
static unsigned available(input *in, unsigned *read)
{
	mix_ring *q = in->q;
	unsigned r = MIX_LOAD(&q->read), gen = MIX_LOAD(&q->generation);
	if (gen != in->generation) {
		r = MIX_LOAD(&q->discard);
		in->generation = gen;
		in->started = false;
		MIX_STORE(&q->presented, 0);
	}
	unsigned w = MIX_LOAD(&q->written);
	*read = r;
	/* A seek across this snapshot invalidates its write cursor. The next
	 * render starts at discard. Never replay a post-seek prefix twice. */
	return MIX_LOAD(&q->generation) == gen ? w - r : 0;
}

#define INPUTS (2 * MIX_COUNT)   /* old connections may be closing on a new session */
#define RAMP_STEP ((int)((PCMMIX_UNITY + MIX_PERIOD - 1) / MIX_PERIOD))

/* One scale per stereo frame. A level change takes effect on the next
 * block without a PCM handover, including on an already open headset. */
static void add_source(input *in, unsigned *r, unsigned n, int32_t *acc,
                       unsigned level, bool local)
{
	int target = (int)(level * PCMMIX_UNITY / MIX_LEVELS);
	if (local) target = (int)(target * in->local_gain);
	if (!in->started) { in->gain = target; in->started = true; }
	if (in->gain == PCMMIX_UNITY && target == PCMMIX_UNITY) {
		pcmmix_take(in->q->data, MIX_CAP, r, *r + n, acc, (int)n);
		return;
	}
	for (unsigned k = 0; k < n; k++) {
		const int16_t *pair = &in->q->data[2 * ((*r)++ % MIX_CAP)];
		int d = target - in->gain;
		in->gain += d > RAMP_STEP ? RAMP_STEP : d < -RAMP_STEP ? -RAMP_STEP : d;
		acc[2*k]     += pair[0] * in->gain / PCMMIX_UNITY;
		acc[2*k + 1] += pair[1] * in->gain / PCMMIX_UNITY;
	}
}

static bool render(struct pollfd *fds, input *inputs, pcm_out *out, int *gain,
                   bool mute, bool local, mix_levels levels)
{
	int32_t acc[2 * MIX_PERIOD] = { 0 };
	int16_t pcm[2 * MIX_PERIOD];
	unsigned ends[INPUTS] = { 0 }, used[INPUTS] = { 0 };
	unsigned frames = 0;
	bool music = false;

	/* Snapshot every input before deciding what is audible. The player
	 * can be connected for hours while stopped. Only actual samples
	 * take the game out of the mix, never a pending PLAY or a failed file. */
	for (int i = 1; i < INPUTS; i++) {
		input *in = &inputs[i];
		if (!in->q) continue;
		unsigned n = available(in, &ends[i]);
		if (n > MIX_CAP) return false;
		used[i] = n < MIX_PERIOD ? n : MIX_PERIOD;
		if (used[i] > frames) frames = used[i];
		/* Keep Music Only through a short decoder underrun. A pause,
		 * stop, seek or end clears started through the discard cursor. */
		if (in->source == MIX_PLAYER && (n || in->started)) music = true;
	}
	for (int i = 1; i < INPUTS; i++) {
		input *in = &inputs[i];
		if (!used[i]) continue;
		/* Fade any music already queued while the player takes its pause. */
		unsigned level = MIX_LEVELS;
		if (in->source == MIX_GAME)
			level = music && levels.mode == MIX_MUSIC_ONLY ? 0 : levels.game;
		else if (in->source == MIX_PLAYER)
			level = levels.mode == MIX_OFF ? 0 : levels.player;
		add_source(in, &ends[i], used[i], acc, level, local);
	}
	/* A short final write must not insert zeros between batches. Keep
	 * unity for a quiet mix, including a game muted over a song. Limit
	 * both channels together on simultaneous peaks, before narrowing. */
	int peak = 0;
	for (unsigned i = 0; i < frames * 2; i++)
		if (abs(acc[i]) > peak) peak = abs(acc[i]);
	int ceiling = peak > 32767 ? (int)(32767LL * PCMMIX_UNITY / peak) : PCMMIX_UNITY;
	if (*gain > ceiling) *gain = ceiling;
	pcmmix_out(acc, pcm, (int)frames, gain, mute ? 0 : ceiling, RAMP_STEP);
	if (frames && !pcm_out_write(out, pcm, (int)frames)) return false;
	long delay = pcm_out_delay(out);
	uint64_t now = mix_clock();
	for (int i = 1; i < INPUTS; i++) {
		mix_ring *q = inputs[i].q;
		if (!q) continue;
		MIX_STORE(&q->read, ends[i]);
		if (used[i]) {
			long tail = delay - (long)(frames - used[i]);
			MIX_STORE(&q->presented, tail > 0 ? now + (uint64_t)tail : 0);
		}
		MIX_STORE(&q->accepted, inputs[i].generation);
		if (__atomic_exchange_n(&q->waiting, 0, __ATOMIC_SEQ_CST) &&
		    send(fds[i].fd, "r", 1, MSG_NOSIGNAL) != 1 && errno != EPIPE && errno != ECONNRESET) {
			perror("mix: signalling room");
			return false;
		}
	}
	return true;
}

int mix_worker(int listener)
{
	/* Only a socket passed by the launcher can start this mode. */
	int accepting = 0;
	socklen_t len = sizeof accepting;
	if (getsockopt(listener, SOL_SOCKET, SO_ACCEPTCONN, &accepting, &len) || !accepting) {
		fprintf(stderr, "mix: no listener\n");
		return 1;
	}
	struct pollfd fds[INPUTS];
	input inputs[INPUTS] = { 0 };
	mix_request route = { 0 }, playing = { 0 };
	pcm_out out = { .who = "mix", .rate = 48000, .buffer_us = 40000, .start = 1 };
	int gain = 0, peers = 0;
	bool busy = false, failed = false;

	for (int i = 0; i < INPUTS; i++)
		fds[i] = (struct pollfd){ .fd = i ? -1 : listener, .events = POLLIN };
	for (;;) {
		int count = poll(fds, INPUTS, busy ? 0 : -1);
		if (count < 0 && errno == EINTR) continue;
		if (count < 0) { perror("mix: poll"); return 1; }
		for (int i = 1; i < INPUTS; i++) {
			if (!fds[i].revents) continue;
			if ((fds[i].revents & POLLIN) && receive(fds[i].fd, &inputs[i], &route)) {
				if (!inputs[i].q && !route.device[0]) {
					if (out.pcm) pcm_out_close(&out, false);
					if (send(fds[i].fd, "d", 1, MSG_NOSIGNAL) != 1) {
						perror("mix: releasing output");
						return 1;
					}
					return 0;
				}
				continue;
			}
			if (inputs[i].q) munmap(inputs[i].q, sizeof(mix_ring));
			inputs[i] = (input){ 0 };
			close(fds[i].fd);
			fds[i].fd = -1;
			peers--;
		}
		if (fds[0].revents & POLLIN) {
			int fd = accept(listener, NULL, NULL);
			if (fd < 0) { perror("mix: accept"); return 1; }
			struct ucred cred;
			socklen_t credlen = sizeof cred;
			if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &credlen) || cred.uid != geteuid()) {
				close(fd);
				continue;
			}
			int i = 1;
			while (i < INPUTS && fds[i].fd >= 0) i++;
			if (i == INPUTS) { fprintf(stderr, "mix: no free input\n"); close(fd); continue; }
			fds[i].fd = fd;
			peers++;
		}
		if (!peers) break;
		bool changed = strcmp(route.device, playing.device) || strcmp(route.link, playing.link);
		if (changed) {
			/* Once a route is revoked, never take another source block
			 * for it. Start the replacement at silence and ramp in. */
			if (out.pcm) pcm_out_close(&out, false);
			playing = route;
			failed = false;
			gain = 0;
		}
		busy = false;
		for (int i = 1; i < INPUTS; i++) {
			mix_ring *q = inputs[i].q;
			if (!q) continue;
			if (changed) MIX_STORE(&q->presented, 0);
			MIX_STORE(&q->failed, failed);
			__atomic_exchange_n(&q->sleeping, 1, __ATOMIC_SEQ_CST);
			if (MIX_LOAD(&q->written) != MIX_LOAD(&q->read)) busy = true;
		}
		if (!busy || !route.device[0]) {
			busy = false;
			continue;
		}
		if (!failed && !out.pcm) {
			if (pcm_out_open(&out, route.device)) {
				/* Recheck the control socket before taking any samples.
				 * A replacement route may have arrived during open. */
				continue;
			}
			failed = true;
		}
		if (!failed && !render(fds, inputs, &out, &gain, route.mute, !strcmp(route.device, "default"), route.levels)) {
			fprintf(stderr, "mix: write to %s failed\n", route.device);
			pcm_out_close(&out, false);
			failed = true;
		}
		if (failed) {
			/* One failure for the whole route. Wake all writers. Never
			 * open a private speaker for one failed headset input. */
			for (int i = 1; i < INPUTS; i++) {
				mix_ring *q = inputs[i].q;
				if (!q) continue;
				MIX_STORE(&q->failed, 1);
				MIX_STORE(&q->read, MIX_LOAD(&q->written));
				if (__atomic_exchange_n(&q->waiting, 0, __ATOMIC_SEQ_CST) &&
				    send(fds[i].fd, "e", 1, MSG_NOSIGNAL) != 1)
					perror("mix: reporting route failure");
			}
			busy = false;
		}
	}
	if (out.pcm) pcm_out_close(&out, true);
	return 0;
}
#endif
