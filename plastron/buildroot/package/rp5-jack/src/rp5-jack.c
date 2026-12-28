/* SPDX-License-Identifier: GPL-3.0-or-later */
/* rp5-jack: the Retroid Pocket 5's sound follows its headphone jack.
 *
 * The mix (/etc/asound.conf) plays into the DSP's MultiMedia2, which goes to
 * the speakers' port (WSA_CODEC_DMA_RX_0) or to the headphone codec's
 * (RX_CODEC_DMA_RX_0). The kernel's q6routing.c keeps one port a stream and
 * asks the DSP for it only as the stream is prepared, so a change of route
 * under a playing mix is heard once the mix starts again. It is made to by
 * an underrun (the PCM's xrun_injection in /proc, CONFIG_SND_PCM_XRUN_DEBUG):
 * alsa-lib's dmix and every player on it recover from one by themselves, so
 * the launcher, Diatom and a port need to know nothing of the jack.
 *
 * Everybody writes the volume to the speakers' two gains. They are copied to
 * the headphones' as they change: the same scale, 84 at 0 dB. */
#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define SPK_ROUTE "WSA_CODEC_DMA_RX_0 Audio Mixer MultiMedia2"
#define HP_ROUTE  "RX_CODEC_DMA_RX_0 Audio Mixer MultiMedia2"
#define PCM_PROC  "/proc/asound/card0/pcm1p/sub0/"
#define SETTLE_MS 150      /* a plug bounces as it goes in */

static const char *const GAIN[2][2] = {
	{ "WSA_RX0 Digital Volume", "RX_RX0 Digital Volume" },
	{ "WSA_RX1 Digital Volume", "RX_RX1 Digital Volume" },
};

static snd_ctl_t *ctl;

/* A control's value read, or -1 */
static long get(const char *name)
{
	snd_ctl_elem_value_t *v;

	snd_ctl_elem_value_alloca(&v);
	snd_ctl_elem_value_set_interface(v, SND_CTL_ELEM_IFACE_MIXER);
	snd_ctl_elem_value_set_name(v, name);
	if (snd_ctl_elem_read(ctl, v) < 0) return -1;
	return snd_ctl_elem_value_get_integer(v, 0);
}

static void set(const char *name, long value)
{
	snd_ctl_elem_value_t *v;
	int err;

	snd_ctl_elem_value_alloca(&v);
	snd_ctl_elem_value_set_interface(v, SND_CTL_ELEM_IFACE_MIXER);
	snd_ctl_elem_value_set_name(v, name);
	snd_ctl_elem_value_set_integer(v, 0, value);
	err = snd_ctl_elem_write(ctl, v);
	if (err < 0) fprintf(stderr, "rp5-jack: '%s' did not take %ld: %s\n", name, value, snd_strerror(err));
}

static void gains_copy(void)
{
	for (int i = 0; i < 2; i++) {
		const long v = get(GAIN[i][0]);

		if (v >= 0 && v != get(GAIN[i][1])) set(GAIN[i][1], v);
	}
}

/* The mix started again where it is playing; the next one to start finds the
 * route as it is */
static void restart(void)
{
	char state[64] = "";
	int fd = open(PCM_PROC "status", O_RDONLY | O_CLOEXEC);

	if (fd >= 0) {
		if (read(fd, state, sizeof state - 1) < 0) state[0] = 0;
		close(fd);
	}
	if (!strstr(state, "RUNNING")) return;
	fd = open(PCM_PROC "xrun_injection", O_WRONLY | O_CLOEXEC);
	if (fd < 0 || write(fd, "1\n", 2) < 0)
		fprintf(stderr, "rp5-jack: the mix was not started again: %s\n", strerror(errno));
	if (fd >= 0) close(fd);
}

static void route(int plug)
{
	FILE *k;

	/* The old one off first: the driver takes off only the port it has */
	gains_copy();
	set(plug ? SPK_ROUTE : HP_ROUTE, 0);
	set(plug ? HP_ROUTE : SPK_ROUTE, 1);
	restart();
	if ((k = fopen("/dev/kmsg", "we"))) {
		fprintf(k, "rp5-jack: the sound to the %s\n", plug ? "headphones" : "speakers");
		fclose(k);
	}
}

/* The jack's input device: the one whose switches have a headphone's */
static int jack_open(void)
{
	for (int i = 0; i < 32; i++) {
		unsigned long sw = 0;
		char path[32];
		int fd;

		snprintf(path, sizeof path, "/dev/input/event%d", i);
		if ((fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) continue;
		if (ioctl(fd, EVIOCGBIT(EV_SW, sizeof sw), &sw) >= 0 && (sw >> SW_HEADPHONE_INSERT & 1)) return fd;
		close(fd);
	}
	return -1;
}

/* 1 a plug in, 0 none, -1 when it cannot be read */
static int jack_in(int fd)
{
	unsigned long sw = 0;

	if (ioctl(fd, EVIOCGSW(sizeof sw), &sw) < 0) return -1;
	return sw >> SW_HEADPHONE_INSERT & 1;
}

int main(void)
{
	int jack, was = -1;
	struct pollfd p[2];

	/* init starts it again: the card comes when the DSP has started */
	if (snd_ctl_open(&ctl, "hw:0", SND_CTL_NONBLOCK) < 0 || snd_ctl_subscribe_events(ctl, 1) < 0 ||
	    (jack = jack_open()) < 0 || snd_ctl_poll_descriptors_count(ctl) != 1) {
		sleep(2);
		return 1;
	}
	snd_ctl_poll_descriptors(ctl, &p[0], 1);
	p[1] = (struct pollfd){ .fd = jack, .events = POLLIN };
	gains_copy();
	for (;;) {
		struct input_event e[16];
		snd_ctl_event_t *ev;
		int now = jack_in(jack);

		if (now < 0) return 1;
		if (now != was) {
			/* At the start the route is the speakers', as init.d/sound
			 * left it, or, after a restart of this, the last one */
			if (was >= 0 || now != (get(HP_ROUTE) == 1)) route(now);
			was = now;
		}
		if (poll(p, 2, -1) < 0 && errno != EINTR) return 1;
		if ((p[0].revents | p[1].revents) & (POLLERR | POLLHUP | POLLNVAL)) return 1;
		if (p[1].revents & POLLIN) {
			usleep(SETTLE_MS * 1000);
			while (read(jack, e, sizeof e) > 0) { }
		}
		if (p[0].revents & POLLIN) {
			bool moved = false;

			snd_ctl_event_alloca(&ev);
			while (snd_ctl_read(ctl, ev) > 0) {
				const char *n;

				if (snd_ctl_event_get_type(ev) != SND_CTL_EVENT_ELEM) continue;
				n = snd_ctl_event_elem_get_name(ev);
				if (!strcmp(n, GAIN[0][0]) || !strcmp(n, GAIN[1][0])) moved = true;
			}
			if (moved) gains_copy();
		}
	}
}
