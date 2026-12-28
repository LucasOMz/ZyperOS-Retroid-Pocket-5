/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Retroid Pocket 5's first card: does it start, is the picture upright,
 * and what does each button send?
 *
 * A card that boots plastron's RP5 kernel with this as its whole initramfs
 * (/rdinit), as the Brick's panel probe does (board/brick/probe). It writes
 * what the kernel says to the card first, for a screen that stays dark, then
 * draws, then asks for each button by the name printed on it and writes down
 * the code that came: ZyperOS takes a button's code from a unit, never from a
 * guess. POWER turns the handheld off at any time.
 *
 * It mounts one partition, the first of an SD card (mmcblk*p1) that carries
 * its own marker file, and opens no other: the handheld's internal storage
 * (UFS, /dev/sd*), with its Android, is never mounted or written.
 *
 * Built static by scripts/build-rp5-probe.sh, with the kernel's 8x16 font.
 */
#include <dirent.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "font_8x16.h"

#define PROBE_VERSION "1"
#define MARKER "/card/rp5-probe.txt"
#define STEP_MS 15000              /* a button nobody presses is passed over */
#define FIRST_MS 60000             /* the first: time to read the screen */
#define AUTO_OFF_MS (5 * 60 * 1000)
#define LONG_BITS (8 * sizeof(long))
#define HAS(a, bit) ((a)[(bit) / LONG_BITS] >> ((bit) % LONG_BITS) & 1)

static char report[16384];

static void note(const char *format, ...)
{
	size_t n = strlen(report);
	va_list ap;

	va_start(ap, format);
	vsnprintf(report + n, sizeof report - n, format, ap);
	va_end(ap);
}

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* A small file's text, its line end and a device tree string's NUL cut */
static int read_text(const char *path, char *out, size_t size)
{
	int fd = open(path, O_RDONLY);
	ssize_t n = fd < 0 ? -1 : read(fd, out, size - 1);

	if (fd >= 0)
		close(fd);
	out[n > 0 ? n : 0] = 0;
	out[strcspn(out, "\n")] = 0;
	return n > 0;
}

/* ---- the card ---- */

static int mount_card(void)
{
	DIR *dir = opendir("/sys/class/block");
	struct dirent *e;
	int found = 0;

	while (dir && !found && (e = readdir(dir))) {
		char device[300];
		int disk, part, end = 0;

		if (sscanf(e->d_name, "mmcblk%dp%d%n", &disk, &part, &end) != 2 || e->d_name[end] || part != 1)
			continue;
		snprintf(device, sizeof device, "/dev/%s", e->d_name);
		if (mount(device, "/card", "vfat", MS_NOATIME, NULL) != 0)
			continue;
		if (access(MARKER, F_OK) == 0)
			found = 1;
		else
			umount("/card");
	}
	if (dir)
		closedir(dir);
	return found;
}

static int write_file(const char *path, const char *text, size_t length)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644), ok;

	if (fd < 0)
		return 0;
	ok = write(fd, text, length) == (ssize_t)length;
	ok &= fsync(fd) == 0;
	return close(fd) == 0 && ok;
}

/* The report and the kernel's log onto the card, which is mounted only while
 * it is written */
static int save(void)
{
	static char log[1 << 20];
	int n, ok;

	if (!mount_card())
		return 0;
	n = klogctl(3, log, sizeof log);        /* SYSLOG_ACTION_READ_ALL */
	ok = write_file("/card/report.txt", report, strlen(report));
	ok &= n > 0 && write_file("/card/dmesg.txt", log, (size_t)n);
	return umount("/card") == 0 && ok;
}

static void list_folder(const char *title, const char *folder, const char *file)
{
	DIR *dir = opendir(folder);
	struct dirent *e;

	note("\n%s\n", title);
	while (dir && (e = readdir(dir))) {
		char path[600], text[256];

		if (e->d_name[0] == '.')
			continue;
		snprintf(path, sizeof path, "%s/%s/%s", folder, e->d_name, file);
		read_text(path, text, sizeof text);
		note("  %s: %s\n", e->d_name, text);
	}
	if (dir)
		closedir(dir);
}

/* ---- the screen ---- */

static uint32_t *pixels;
static unsigned panel_w, panel_h, pitch, screen_w, screen_h;
static int turn;                        /* 0, 90 or 270: the panel's mounting */
static int drm = -1;
static uint32_t fb_id;

static void dot(unsigned x, unsigned y, uint32_t color)
{
	unsigned px = x, py = y;

	if (x >= screen_w || y >= screen_h)
		return;
	if (turn == 270) {              /* its left side up */
		px = y;
		py = panel_h - 1 - x;
	} else if (turn == 90) {        /* its right side up */
		px = panel_w - 1 - y;
		py = x;
	}
	pixels[py * pitch + px] = color;
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, uint32_t color)
{
	for (unsigned r = y; r < y + h; r++)
		for (unsigned c = x; c < x + w; c++)
			dot(c, r, color);
}

static void text(unsigned x, unsigned y, unsigned scale, uint32_t color, const char *s)
{
	if (!pixels)
		return;
	for (; *s; s++, x += 8 * scale)
		for (unsigned gy = 0; gy < 16; gy++)
			for (unsigned gx = 0; gx < 8; gx++)
				if (fontdata_8x16[(unsigned char)*s * 16 + gy] & (0x80 >> gx))
					fill(x + gx * scale, y + gy * scale, scale, scale, color);
}

static void show(void)
{
	struct drm_mode_fb_dirty_cmd dirty = { .fb_id = fb_id };

	/* A panel in video mode refuses this, having nothing to do */
	if (pixels)
		ioctl(drm, DRM_IOCTL_MODE_DIRTYFB, &dirty);
}

/* How the connector says the panel is mounted ("panel orientation", from the
 * device tree's rotation), as degrees */
static int orientation(uint32_t connector)
{
	uint32_t ids[64];
	uint64_t values[64];
	struct drm_mode_obj_get_properties all = {
		.props_ptr = (uintptr_t)ids, .prop_values_ptr = (uintptr_t)values,
		.count_props = 64, .obj_id = connector, .obj_type = DRM_MODE_OBJECT_CONNECTOR,
	};

	if (ioctl(drm, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &all))
		return 0;
	for (uint32_t i = 0; i < all.count_props && i < 64; i++) {
		struct drm_mode_property_enum names[8];
		struct drm_mode_get_property p = {
			.prop_id = ids[i], .enum_blob_ptr = (uintptr_t)names, .count_enum_blobs = 8,
		};

		if (ioctl(drm, DRM_IOCTL_MODE_GETPROPERTY, &p) || strcmp(p.name, "panel orientation"))
			continue;
		for (uint32_t n = 0; n < p.count_enum_blobs && n < 8; n++) {
			if (names[n].value != values[i])
				continue;
			note("panel orientation: %s\n", names[n].name);
			if (!strcmp(names[n].name, "Left Side Up"))
				return 270;
			if (!strcmp(names[n].name, "Right Side Up"))
				return 90;
		}
	}
	return 0;
}

static int light(uint32_t connector, struct drm_mode_modeinfo *mode, const uint32_t *crtcs, int n_crtcs,
		 uint32_t possible)
{
	struct drm_mode_create_dumb make = { .width = mode->hdisplay, .height = mode->vdisplay, .bpp = 32 };
	struct drm_mode_map_dumb map = { 0 };
	struct drm_mode_fb_cmd fb = { .width = mode->hdisplay, .height = mode->vdisplay, .bpp = 32, .depth = 24 };

	if (ioctl(drm, DRM_IOCTL_MODE_CREATE_DUMB, &make)) {
		note("screen: no buffer (%s)\n", strerror(errno));
		return 0;
	}
	fb.pitch = make.pitch;
	fb.handle = map.handle = make.handle;
	if (ioctl(drm, DRM_IOCTL_MODE_ADDFB, &fb) || ioctl(drm, DRM_IOCTL_MODE_MAP_DUMB, &map)) {
		note("screen: buffer not usable (%s)\n", strerror(errno));
		return 0;
	}
	pixels = mmap(NULL, make.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm, (off_t)map.offset);
	if (pixels == MAP_FAILED) {
		pixels = NULL;
		note("screen: buffer not mapped (%s)\n", strerror(errno));
		return 0;
	}
	fb_id = fb.fb_id;
	panel_w = mode->hdisplay;
	panel_h = mode->vdisplay;
	pitch = make.pitch / 4;
	turn = orientation(connector);
	screen_w = turn ? panel_h : panel_w;
	screen_h = turn ? panel_w : panel_h;
	memset(pixels, 0, make.size);

	for (int i = 0; i < n_crtcs; i++) {
		struct drm_mode_crtc set = {
			.crtc_id = crtcs[i], .fb_id = fb_id, .mode_valid = 1, .mode = *mode,
			.set_connectors_ptr = (uintptr_t)&connector, .count_connectors = 1,
		};

		if (!(possible >> i & 1))
			continue;
		if (ioctl(drm, DRM_IOCTL_MODE_SETCRTC, &set) == 0) {
			note("screen: %ux%u at %u Hz, drawn turned %d\n", panel_w, panel_h, mode->vrefresh, turn);
			return 1;
		}
		note("screen: crtc %u refused (%s)\n", crtcs[i], strerror(errno));
	}
	munmap(pixels, make.size);
	pixels = NULL;
	return 0;
}

/* The connected panel (DSI) of any card, else any connected screen */
static int open_screen(void)
{
	for (int pass = 0; pass < 2; pass++)
		for (int card = 0; card < 4; card++) {
			uint32_t crtcs[16], connectors[16];
			struct drm_mode_card_res res = {
				.crtc_id_ptr = (uintptr_t)crtcs, .count_crtcs = 16,
				.connector_id_ptr = (uintptr_t)connectors, .count_connectors = 16,
			};
			char path[32];

			snprintf(path, sizeof path, "/dev/dri/card%d", card);
			drm = open(path, O_RDWR | O_CLOEXEC);
			if (drm < 0)
				continue;
			if (ioctl(drm, DRM_IOCTL_MODE_GETRESOURCES, &res) || res.count_crtcs > 16 ||
			    res.count_connectors > 16)
				res.count_connectors = 0;
			for (uint32_t i = 0; i < res.count_connectors; i++) {
				struct drm_mode_modeinfo modes[64];
				uint32_t encoders[8];
				struct drm_mode_get_connector c = { .connector_id = connectors[i] };
				struct drm_mode_get_encoder enc = { 0 };

				/* No modes asked for: the kernel looks at the connector anew */
				if (ioctl(drm, DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 ||
				    !c.count_modes || c.count_modes > 64 || !c.count_encoders || c.count_encoders > 8 ||
				    (pass == 0 && c.connector_type != DRM_MODE_CONNECTOR_DSI))
					continue;
				c.modes_ptr = (uintptr_t)modes;
				c.encoders_ptr = (uintptr_t)encoders;
				c.count_props = 0;
				if (ioctl(drm, DRM_IOCTL_MODE_GETCONNECTOR, &c))
					continue;
				enc.encoder_id = encoders[0];
				if (ioctl(drm, DRM_IOCTL_MODE_GETENCODER, &enc))
					continue;
				if (light(c.connector_id, &modes[0], crtcs, (int)res.count_crtcs, enc.possible_crtcs))
					return 1;
			}
			close(drm);
			drm = -1;
		}
	return 0;
}

/* Half of the backlight's range, where there is one: an AMOLED's level too */
static void half_bright(void)
{
	DIR *dir = opendir("/sys/class/backlight");
	struct dirent *e;

	while (dir && (e = readdir(dir))) {
		char path[600], max[32];
		int fd;

		if (e->d_name[0] == '.')
			continue;
		snprintf(path, sizeof path, "/sys/class/backlight/%s/max_brightness", e->d_name);
		if (!read_text(path, max, sizeof max))
			continue;
		note("backlight: %s, 0 to %s\n", e->d_name, max);
		snprintf(path, sizeof path, "/sys/class/backlight/%s/brightness", e->d_name);
		fd = open(path, O_WRONLY);
		if (fd >= 0) {
			dprintf(fd, "%d", atoi(max) / 2);
			close(fd);
		}
	}
	if (dir)
		closedir(dir);
}

/* ---- the controls ---- */

#define MAX_INPUTS 24
static struct input {
	int fd, pad;
	char name[80];
	struct input_absinfo abs[ABS_CNT];      /* value: where it rested */
	char out[ABS_CNT];                      /* pushed, not back yet */
} inputs[MAX_INPUTS];
static int n_inputs;

static void open_inputs(void)
{
	note("\nInput devices\n");
	for (int i = 0; i < 32 && n_inputs < MAX_INPUTS; i++) {
		struct input *in = &inputs[n_inputs];
		unsigned long keys[KEY_CNT / LONG_BITS + 1] = { 0 }, axes[ABS_CNT / LONG_BITS + 1] = { 0 };
		char path[32];

		snprintf(path, sizeof path, "/dev/input/event%d", i);
		in->fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (in->fd < 0)
			continue;
		ioctl(in->fd, EVIOCGNAME(sizeof in->name), in->name);
		ioctl(in->fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
		ioctl(in->fd, EVIOCGBIT(EV_ABS, sizeof axes), axes);
		in->pad = HAS(keys, BTN_SOUTH);
		note("  event%d: %s%s\n", i, in->name, in->pad ? " (the pad)" : "");
		for (int a = 0; in->pad && a < ABS_CNT; a++)
			if (HAS(axes, a) && ioctl(in->fd, EVIOCGABS(a), &in->abs[a]) == 0)
				note("    axis 0x%02x: %d to %d, at rest %d\n", a, in->abs[a].minimum,
				     in->abs[a].maximum, in->abs[a].value);
		n_inputs++;
	}
}

static void power_off(void)
{
	sync();
	reboot(RB_POWER_OFF);
	for (;;)
		pause();
}

/* The next press or push, written into said; 0 when none came in time */
static int next_press(char *said, size_t size, long wait_ms)
{
	long end = now_ms() + wait_ms;
	struct pollfd p[MAX_INPUTS];

	for (long left; (left = end - now_ms()) > 0;) {
		for (int i = 0; i < n_inputs; i++)
			p[i] = (struct pollfd){ .fd = inputs[i].fd, .events = POLLIN };
		if (poll(p, (nfds_t)n_inputs, (int)left) <= 0)
			continue;
		for (int i = 0; i < n_inputs; i++) {
			struct input *in = &inputs[i];
			struct input_event e;

			while (read(in->fd, &e, sizeof e) == sizeof e) {
				if (e.type == EV_KEY && e.code == KEY_POWER && e.value == 1) {
					note("\nPOWER pressed: off\n");
					save();
					power_off();
				}
				/* The touch screen's own "key" is no button */
				if (e.type == EV_KEY && e.value == 1 && e.code != BTN_TOUCH) {
					snprintf(said, size, "key 0x%03x (%s)", e.code, in->name);
					return 1;
				}
				if (e.type == EV_ABS && in->pad && e.code < ABS_CNT) {
					struct input_absinfo *a = &in->abs[e.code];
					int moved = e.value - a->value;
					int room = moved > 0 ? a->maximum - a->value : a->value - a->minimum;

					if (room <= 0)
						continue;
					if (abs(moved) * 10L < room * 3L)
						in->out[e.code] = 0;
					else if (abs(moved) * 10L > room * 7L && !in->out[e.code]) {
						in->out[e.code] = 1;
						snprintf(said, size, "axis 0x%02x %s (%s)", e.code,
							 moved > 0 ? "up to its maximum" : "down to its minimum",
							 in->name);
						return 1;
					}
				}
			}
		}
	}
	return 0;
}

static const char *const steps[] = {
	"A", "B", "X", "Y", "D-pad UP", "D-pad DOWN", "D-pad LEFT", "D-pad RIGHT",
	"L1", "R1", "L2", "R2", "SELECT", "START", "HOME", "BACK",
	"Left stick to the RIGHT", "Left stick DOWN", "Left stick CLICK (L3)",
	"Right stick to the RIGHT", "Right stick DOWN", "Right stick CLICK (R3)",
	"VOLUME UP", "VOLUME DOWN",
};
#define N_STEPS (int)(sizeof steps / sizeof steps[0])

enum { WHITE = 0xffffff, GREY = 0xa0a8b0, GREEN = 0x60e080, AMBER = 0xffc040, BACK = 0x101820 };

static void frame(const char *title)
{
	if (!pixels)
		return;
	fill(0, 0, screen_w, screen_h, BACK);
	/* The corners, to see that no edge is cut: red, green, blue, white */
	fill(0, 0, 40, 40, 0xff0000);
	fill(screen_w - 40, 0, 40, 40, 0x00ff00);
	fill(0, screen_h - 40, 40, 40, 0x0000ff);
	fill(screen_w - 40, screen_h - 40, 40, 40, 0xffffff);
	text(80, 50, 4, WHITE, title);
	text(80, 125, 2, GREY, "Corners: red top left, green top right, blue bottom left, white bottom right.");
	text(80, 165, 2, GREY, "POWER turns the handheld off at any time.");
}

static void ask_buttons(void)
{
	char said[160], line[256], last[256] = "";

	note("\nButtons (by the name printed on each)\n");
	for (int i = 0; i < N_STEPS; i++) {
		frame("ZyperOS on the Retroid Pocket 5: first card");
		snprintf(line, sizeof line, "Press %d of %d:", i + 1, N_STEPS);
		text(80, 330, 4, GREY, line);
		text(80, 420, 7, GREEN, steps[i]);
		text(80, 580, 2, GREY, "No such button? Wait 15 seconds.");
		text(80, 700, 3, WHITE, last);
		show();
		if (next_press(said, sizeof said, i ? STEP_MS : FIRST_MS))
			note("  %s: %s\n", steps[i], said);
		else {
			note("  %s: nothing came\n", steps[i]);
			snprintf(said, sizeof said, "nothing came");
		}
		snprintf(last, sizeof last, "%s: %s", steps[i], said);
	}
}

static int inputs_ready(void)
{
	char name[80];

	for (int i = 0; i < 32; i++) {
		char path[64];

		snprintf(path, sizeof path, "/sys/class/input/event%d/device/name", i);
		if (read_text(path, name, sizeof name) && strstr(name, "Gamepad"))
			return 1;
	}
	return 0;
}

int main(void)
{
	char value[256], ignored[160];
	int fd, saved, lit = 0;
	long start;

	mkdir("/dev", 0755);
	mkdir("/sys", 0755);
	mkdir("/proc", 0755);
	mkdir("/card", 0755);
	mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	mount("proc", "/proc", "proc", 0, NULL);
	fd = open("/dev/console", O_RDWR);
	if (fd >= 0) {
		dup2(fd, 0);
		dup2(fd, 1);
		dup2(fd, 2);
		if (fd > 2)
			close(fd);
	}

	note("ZyperOS, Retroid Pocket 5 first card %s\n\n", PROBE_VERSION);
	read_text("/proc/version", value, sizeof value);
	note("kernel: %s\n", value);
	read_text("/proc/device-tree/model", value, sizeof value);
	note("model: %s\n", value);
	read_text("/proc/cmdline", value, sizeof value);
	note("line: %s\n", value);

	/* The card, the screen and the pad come up beside this program. Each is
	 * waited for by looking, and what is not there after 10 s is reported
	 * as missing; the log is saved before the screen is touched. */
	for (start = now_ms(); !(saved = save()) && now_ms() - start < 10000;)
		usleep(100000);
	for (start = now_ms(); !(lit = open_screen()) && now_ms() - start < 10000;)
		usleep(100000);
	if (!lit)
		note("screen: none came up\n");
	half_bright();
	for (start = now_ms(); !inputs_ready() && now_ms() - start < 10000;)
		usleep(100000);
	if (!inputs_ready())
		note("pad: no gamepad came up\n");
	open_inputs();
	list_folder("Power supplies", "/sys/class/power_supply", "type");
	list_folder("Sound cards", "/sys/class/sound", "id");
	list_folder("Graphics", "/sys/class/drm", "status");
	list_folder("Thermal zones", "/sys/class/thermal", "type");
	save();

	ask_buttons();
	saved = save();

	frame("Done. Thank you!");
	text(80, 330, 4, saved ? GREEN : AMBER,
	     saved ? "Saved on the card: report.txt and dmesg.txt" : "Could NOT save on the card. Take a photo.");
	text(80, 430, 3, WHITE, "Press POWER to turn off, then send both files.");
	show();
	for (start = now_ms(); now_ms() - start < AUTO_OFF_MS;)
		next_press(ignored, sizeof ignored, 1000);
	power_off();
	return 0;
}
