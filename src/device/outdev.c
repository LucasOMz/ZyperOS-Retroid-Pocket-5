/* SPDX-License-Identifier: GPL-3.0-only */
/* The pads and keyboards plugged into the handheld, read beside its own keys:
 * included by the platform files whose port may be a USB host (pixel2.c,
 * brick.c on the handheld), as usbhost.c is. What each button is, is
 * src/outpad.h's; this opens, reads and lets go of the devices.
 *
 * Found by the kernel's own word for a node (its bus, in sysfs), so none of
 * the handheld's own is opened and closed again for it, which costs 10 to 50
 * ms each while the boot is busy (input_scan). A plug and an unplug come from
 * an inotify watch on /dev/input, in the poll set the shelf rests on, so one
 * is seen at once and nothing looks for it. A pad's nodes that say nothing of
 * use (its motion sensors, its touchpad) are left alone.
 *
 * USB alone: a Bluetooth headset's keys are not a pad's, and no handheld here
 * takes a Bluetooth pad yet. */
#include <sys/inotify.h>

#include "evown.h"
#include "outpad.h"

#define OUTDEV_DIR   "/dev/input"
#define OUTDEV_NODES 64
#define OUTDEV_LONGS ((KEY_MAX + 8 * (int)sizeof(long)) / (8 * (int)sizeof(long)))

static outpads outdev;
static int  outdev_fd[OUTPAD_MAX], outdev_node[OUTPAD_MAX];
static int  outdev_watch = -1;
static bool outdev_started, outdev_held_alone;

static void outdev_say(void *ctx, in_button b, bool down) { plat_in_out(ctx, b, down); }
static void outdev_hush(void *ctx, in_button b, bool down) { (void)ctx; (void)b; (void)down; }

/* Whether eventN is a USB device's */
static bool outdev_usb(int node)
{
	char path[64];
	unsigned bus = 0;
	FILE *f;

	snprintf(path, sizeof path, "/sys/class/input/event%d/device/id/bustype", node);
	if (!(f = fopen(path, "re"))) return false;
	if (fscanf(f, "%x", &bus) != 1) bus = 0;
	fclose(f);
	return bus == EVOWN_BUS_USB;
}

static void outdev_take(int node)
{
	unsigned long keys[OUTDEV_LONGS], abs[ABS_MAX / (8 * sizeof(long)) + 1];
	struct input_id id;
	char path[32], name[64] = "";
	int i, fd, code;

	for (i = 0; i < OUTPAD_MAX; i++)
		if (outdev.p[i].kind != OUTPAD_NONE && outdev_node[i] == node) return;
	if (node < 0 || node >= OUTDEV_NODES || !outdev_usb(node)) return;
	snprintf(path, sizeof path, OUTDEV_DIR "/event%d", node);
	if ((fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) return;
	memset(keys, 0, sizeof keys);
	memset(abs, 0, sizeof abs);
	memset(&id, 0, sizeof id);
	ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
	ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
	ioctl(fd, EVIOCGID, &id);
	ioctl(fd, EVIOCGNAME(sizeof name), name);
	if ((i = outpad_add(&outdev, keys, OUTDEV_LONGS, id.vendor)) < 0) {
		fprintf(stderr, "input: nothing to read on event%d, USB %04x:%04x \"%s\"\n", node, id.vendor, id.product, name);
		close(fd);
		return;
	}
	for (code = 0; code <= ABS_MAX; code++) {
		struct input_absinfo ai;

		if (outpad_wants(code) && (abs[code / (8 * sizeof(long))] >> (code % (8 * sizeof(long)))) & 1 &&
		    ioctl(fd, EVIOCGABS(code), &ai) == 0)
			outpad_axis(&outdev, i, code, ai.value, ai.minimum, ai.maximum, ai.flat);
	}
	outdev_fd[i] = fd;
	outdev_node[i] = node;
	if (outdev_held_alone) ioctl(fd, EVIOCGRAB, 1);
	fprintf(stderr, "input: a USB %s on event%d, %04x:%04x \"%s\"\n",
	        outdev.p[i].kind == OUTPAD_PAD ? "pad" : "keyboard", node, id.vendor, id.product, name);
}

/* The watch first, then what is there already: one plugged in between is
 * seen twice, never missed */
static void outdev_start(void)
{
	int node;

	if (outdev_started) return;
	outdev_started = true;
	outdev_watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (outdev_watch < 0 || inotify_add_watch(outdev_watch, OUTDEV_DIR, IN_CREATE | IN_ATTRIB) < 0)
		fprintf(stderr, "input: no watch on " OUTDEV_DIR ": %s\n", strerror(errno));
	for (node = 0; node < OUTDEV_NODES; node++) outdev_take(node);
}

static void outdev_plugs(void)
{
	char buf[1024] __attribute__((aligned(__alignof__(struct inotify_event))));
	ssize_t n;
	bool lost = false;
	int node;

	while (outdev_watch >= 0 && (n = read(outdev_watch, buf, sizeof buf)) > 0) {
		const char *at = buf;

		while (at < buf + n) {
			const struct inotify_event *e = (const struct inotify_event *)at;

			if (e->mask & IN_Q_OVERFLOW) lost = true;
			else if (e->len && sscanf(e->name, "event%d", &node) == 1) outdev_take(node);
			at += sizeof *e + e->len;
		}
	}
	for (node = 0; lost && node < OUTDEV_NODES; node++) outdev_take(node);
}

/* Each device to the end of its queue, `say` told of the edges; one that is
 * gone (ENODEV) lets go of all it held */
static void outdev_read(outpad_say say, void *ctx)
{
	int i;

	for (i = 0; i < OUTPAD_MAX; i++) {
		struct input_event ev;
		ssize_t n = 0;

		if (outdev.p[i].kind == OUTPAD_NONE) continue;
		while ((n = read(outdev_fd[i], &ev, sizeof ev)) == (ssize_t)sizeof ev)
			outpad_event(&outdev, i, ev.type, ev.code, ev.value, say, ctx);
		if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
		fprintf(stderr, "input: the USB device on event%d is gone\n", outdev_node[i]);
		close(outdev_fd[i]);
		outpad_gone(&outdev, i, say, ctx);
	}
}

static void outdev_poll(in_state *st)
{
	outdev_plugs();
	outdev_read(outdev_say, st);
}

/* A keyboard's text for the on-screen keyboard: platform.h */
void plat_text(bool on) { outpad_text(&outdev, on); }
int plat_text_take(char *out, int cap) { return outpad_text_take(&outdev, out, cap); }

/* What queued up thrown away, and nothing held any more: plat_input_flush */
static void outdev_flush(void)
{
	outdev_plugs();
	outdev_read(outdev_hush, NULL);
	outpad_forget(&outdev);
}

/* The menu over a stopped port, where the pads are held by this process alone
 * (plat_input_alone): these too, and one plugged in meanwhile */
__attribute__((unused)) static void outdev_alone(void)
{
	int i;

	outdev_held_alone = true;
	for (i = 0; i < OUTPAD_MAX; i++)
		if (outdev.p[i].kind != OUTPAD_NONE) ioctl(outdev_fd[i], EVIOCGRAB, 1);
}

/* The files the shelf's rest wakes for, into `p`: OUTDEV_FDS at most */
#define OUTDEV_FDS (OUTPAD_MAX + 1)
static nfds_t outdev_fds(struct pollfd *p)
{
	nfds_t n = 0;
	int i;

	if (outdev_watch >= 0) p[n++] = (struct pollfd){ .fd = outdev_watch, .events = POLLIN };
	for (i = 0; i < OUTPAD_MAX; i++)
		if (outdev.p[i].kind != OUTPAD_NONE) p[n++] = (struct pollfd){ .fd = outdev_fd[i], .events = POLLIN };
	return n;
}
