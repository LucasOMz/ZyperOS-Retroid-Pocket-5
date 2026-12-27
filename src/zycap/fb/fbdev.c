/* SPDX-License-Identifier: GPL-3.0-only */
/* source.h's picture on a handheld whose panel is a framebuffer of its own,
 * not a DRM display: the TrimUI Brick, Brick Pro and Smart Pro (Allwinner's
 * disp2 on Linux 4.9). The sound is tap.c's, as on every handheld.
 *
 * Every program there flips by panning fb0, channel 1's layer 0, the one
 * layer every picture is on (src/sunxi_layer.h), so the page fb0's yoffset
 * names is what the panel shows. Read only: fb0 is opened to read, mapped to
 * read, and asked with the two GET ioctls alone. No register, layer, page or
 * panel setting is written, and the display engine is never told to write a
 * picture back. The overlay layer (portkeys' volume bar over a port) is not
 * in it.
 *
 * The rules zycap.c holds every source to (the Album's src/zycap/
 * handheld.c, cpuread.c):
 * - source_look gives a copy of its own, never the mapping: zycap.c hears
 *   the door after the look, then compares and copies, and a mapping could
 *   show a private screen by then;
 * - source_is reads no pixel: it is what runs while a private screen is up;
 * - even sizes, upright, the shape in 16.16, and nothing for a dark panel;
 * - a page that flipped while it was copied is no picture: yoffset is asked
 *   again after the copy, and a page that moved gives NULL for this look (the
 *   next look takes the new one; nothing waits and nothing tries again).
 *
 * The picture is NV12 (fbread.h's fbread_nv12, BT.601 limited, Share
 * Screen's to_i420 numbers), as the GPU gives a DRM panel's: a third of
 * XRGB's bytes in every copy after this one, and what x264 takes as it is.
 *
 * Share Screen's sign (src/zycap/sign.h, from its branch): on a DRM panel the
 * capture sees the sign's plane. fb0 has no planes, so when source.h has
 * source_sign and source_signed, source_signed answers false here until a
 * proof exists, and no share goes out; a recording needs no sign. What is
 * known for that proof, read in src/sunxi_layer.h, not tried: disp2 has a
 * layer read-back beside the SET_CONFIG2 that portkeys uses (0x49; the read
 * back is likely GET_CONFIG2, 0x4A, on the engine's own device node), and a
 * layer's config names its buffer by an fd of the program that set it,
 * which another process cannot map; whether the config's `id` comes back as
 * it was set is not known. The pinned kernel's dev_disp.c and
 * disp_manager.c say it; they are in plastron's work volume. */
#include "../source.h"
#include "fbread.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define FB_PATH        "/dev/fb0"
#define BACKLIGHTS     "/sys/class/backlight"

static int            g_fd = -1;
static const uint8_t *g_map;
static size_t         g_len;
static uint32_t      *g_panel, *g_up;
static uint8_t       *g_nv12;
static size_t         g_n;
static uint32_t       g_a[FBREAD_SIDE], g_b[FBREAD_SIDE];

/* fb0 as it says it is now, mapped to read (again, where its memory's size
 * changed) */
static bool geom(fbread_geom *g)
{
	struct fb_fix_screeninfo fx;
	struct fb_var_screeninfo v;

	if (g_fd < 0 && (g_fd = open(FB_PATH, O_RDONLY | O_CLOEXEC)) < 0) return false;
	if (ioctl(g_fd, FBIOGET_FSCREENINFO, &fx) || ioctl(g_fd, FBIOGET_VSCREENINFO, &v)) return false;
	if (g_map && g_len != fx.smem_len) {
		munmap((void *)g_map, g_len);
		g_map = NULL;
	}
	if (!g_map) {
		void *m = mmap(NULL, fx.smem_len, PROT_READ, MAP_SHARED, g_fd, 0);

		if (m == MAP_FAILED) return false;
		g_map = m;
		g_len = fx.smem_len;
	}
	*g = (fbread_geom){
		.xres = v.xres, .yres = v.yres, .xoffset = v.xoffset, .yoffset = v.yoffset,
		.bpp = v.bits_per_pixel, .red = v.red.offset, .green = v.green.offset, .blue = v.blue.offset,
		.line = fx.line_length, .len = g_len,
	};
	return fbread_ok(g);
}

/* A number from a sysfs file, -1 for none */
static long number_of(const char *dir, const char *name)
{
	char path[512], buf[32];
	FILE *f;
	long n = -1;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	if (!(f = fopen(path, "r"))) return -1;
	if (fgets(buf, sizeof buf, f)) n = strtol(buf, NULL, 10);
	fclose(f);
	return n;
}

/* The panel is dark: every backlight there is off (its power off, or at 0).
 * fbdev cannot say whether fb0 is blanked (its sysfs blank reads nothing),
 * so the light behind the panel says it, by what each backlight reports of
 * itself, whatever its name. No backlight found: not dark. */
static bool dark(void)
{
	DIR *d = opendir(BACKLIGHTS);
	struct dirent *e;
	int lights = 0, off = 0;

	if (!d) return false;
	while ((e = readdir(d))) {
		char dir[512];
		long power, level;

		if (e->d_name[0] == '.') continue;
		snprintf(dir, sizeof dir, "%s/%s", BACKLIGHTS, e->d_name);
		power = number_of(dir, "bl_power");
		level = number_of(dir, "brightness");
		if (power < 0 && level < 0) continue;
		lights++;
		if (power > 0 || level == 0) off++;
	}
	closedir(d);
	return lights && off == lights;
}

static bool slot_of(const fbread_geom *g, bool half, cap_slot *is)
{
	uint32_t w, h;
	bool turn;

	if (!fbread_size(g, half, &w, &h, &turn)) return false;
	is->w = w;
	is->h = h;
	is->fmt = CAP_NV12;
	is->aspect = fbread_aspect(w, h);
	return cap_bytes(is) != 0;
}

bool source_is(bool half, cap_slot *is)
{
	fbread_geom g;

	return geom(&g) && !dark() && slot_of(&g, half, is);
}

const uint8_t *source_look(bool half, cap_slot *is, double *waited)
{
	fbread_geom g, after;
	const uint32_t *px;
	size_t n;

	*waited = 0;
	if (!geom(&g) || dark() || !slot_of(&g, half, is)) return NULL;
	n = (size_t)is->w * is->h;
	if (n > g_n) {
		free(g_panel);
		free(g_up);
		free(g_nv12);
		g_panel = malloc(n * 4);
		g_up = malloc(n * 4);
		g_nv12 = malloc(n * 3 / 2);
		g_n = g_panel && g_up && g_nv12 ? n : 0;
		if (!g_n) return NULL;
	}
	if (!(px = fbread_copy(g_map, &g, half, g_panel, g_up, g_a, g_b))) return NULL;
	/* The page flipped while it was copied: what was copied may be half the
	 * next picture */
	if (!geom(&after) || after.yoffset != g.yoffset || after.xoffset != g.xoffset) return NULL;
	fbread_nv12(px, is->w, is->h, g_nv12);
	return g_nv12;
}

void source_done(void)
{
}

void source_close(void)
{
	if (g_map) munmap((void *)g_map, g_len);
	if (g_fd >= 0) close(g_fd);
	g_map = NULL;
	g_len = 0;
	g_fd = -1;
	free(g_panel);
	free(g_up);
	free(g_nv12);
	g_panel = g_up = NULL;
	g_nv12 = NULL;
	g_n = 0;
}

/* --cpu, handheld.c's, says what this always is */
bool source_arg(const char *arg)
{
	return !strcmp(arg, "--cpu");
}

const char *source_name(void)
{
	return "fb0, by the CPU";
}
