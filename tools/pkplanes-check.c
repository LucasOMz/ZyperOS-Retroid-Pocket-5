/* SPDX-License-Identifier: GPL-3.0-only */
/* check-pkplanes: a port's planes out of the in-game menu's way and back
 * (tools/pkplanes.h), on a card made of a table. What the kernel itself makes
 * of the same calls was tried once on Linux 7.2's vkms in QEMU (2026-12-29). */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/ioctl.h>

static int card_ioctl(int fd, unsigned long req, ...);
#define ioctl card_ioctl
#include "pkplanes.h"
#undef ioctl

enum { OWN = 3, PORT = 4, CRTC = 90, CONN = 95, W = 1080, H = 1920 };
static struct drm_mode_set_plane plane[4];   /* plane[0] the CRTC's primary */
static bool no_atomic, no_place;
static int sets, fails;
static const char *const PROP[] = { "type", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "SRC_X", "SRC_Y", "SRC_W", "SRC_H" };

static int no(int e) { errno = e; return -1; }

static int card_ioctl(int fd, unsigned long req, ...)
{
	va_list ap;
	void *d;
	int i;

	va_start(ap, req);
	d = va_arg(ap, void *);
	va_end(ap);
	switch (req) {
	case DRM_IOCTL_SET_CLIENT_CAP:
		return fd != OWN || no_atomic ? no(EOPNOTSUPP) : 0;   /* never on the port's file */
	case DRM_IOCTL_MODE_GETPLANERESOURCES: {
		struct drm_mode_get_plane_res *r = d;

		for (i = 0; i < 4; i++) ((uint32_t *)(uintptr_t)r->plane_id_ptr)[i] = plane[i].plane_id;
		r->count_planes = 4;
		return 0;
	}
	case DRM_IOCTL_MODE_GETPLANE: {
		struct drm_mode_get_plane *g = d;

		for (i = 0; plane[i].plane_id != g->plane_id; i++) {}
		g->fb_id = plane[i].fb_id;
		g->crtc_id = plane[i].fb_id ? plane[i].crtc_id : 0;
		return 0;
	}
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES: {
		struct drm_mode_obj_get_properties *o = d;
		uint32_t *id = (uint32_t *)(uintptr_t)o->props_ptr;
		uint64_t *v = (uint64_t *)(uintptr_t)o->prop_values_ptr;
		const struct drm_mode_set_plane *p = plane;

		while (p->plane_id != o->obj_id) p++;
		o->count_props = no_place ? 1 : 9;
		for (i = 0; i < (int)o->count_props; i++) id[i] = (uint32_t)i + 1;
		v[0] = 1;
		if (no_place) return 0;
		v[1] = (uint64_t)(int64_t)p->crtc_x; v[2] = (uint64_t)(int64_t)p->crtc_y; v[3] = p->crtc_w; v[4] = p->crtc_h;
		v[5] = p->src_x; v[6] = p->src_y; v[7] = p->src_w; v[8] = p->src_h;
		return 0;
	}
	case DRM_IOCTL_MODE_GETPROPERTY: {
		struct drm_mode_get_property *g = d;

		snprintf(g->name, sizeof g->name, "%s", PROP[g->prop_id - 1]);
		return 0;
	}
	case DRM_IOCTL_MODE_SETPLANE: {
		const struct drm_mode_set_plane *p = d;

		if (fd != PORT) return no(EACCES);
		for (i = 0; plane[i].plane_id != p->plane_id; i++) {}
		if (p->fb_id) plane[i] = *p;
		else plane[i].fb_id = 0;
		sets++;
		return 0;
	}
	case DRM_IOCTL_MODE_SETCRTC: {
		const struct drm_mode_crtc *c = d;

		if (fd != PORT) return no(EACCES);
		if (c->count_connectors != 1 || *(const uint32_t *)(uintptr_t)c->set_connectors_ptr != CONN) return no(EINVAL);
		plane[0] = (struct drm_mode_set_plane){ .plane_id = plane[0].plane_id, .crtc_id = c->crtc_id, .fb_id = c->fb_id,
			.crtc_w = W, .crtc_h = H, .src_w = W << 16, .src_h = (uint32_t)H << 16 };
		sets++;
		return 0;
	}
	}
	return no(EINVAL);
}

static void ck(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

static struct drm_mode_crtc fresh(void)
{
	struct drm_mode_crtc c = { .crtc_id = CRTC, .mode_valid = 1 };
	int i;

	memset(plane, 0, sizeof plane);
	for (i = 0; i < 4; i++) plane[i].plane_id = 40 + (uint32_t)i;
	c.mode.hdisplay = W;
	c.mode.vdisplay = H;
	no_atomic = no_place = false;
	sets = 0;
	return c;
}

static void show(int i, uint32_t fb, int x, int y, uint32_t w, uint32_t h)
{
	plane[i] = (struct drm_mode_set_plane){ .plane_id = plane[i].plane_id, .crtc_id = CRTC, .fb_id = fb, .crtc_x = x, .crtc_y = y,
		.crtc_w = w, .crtc_h = h, .src_w = w << 16, .src_h = h << 16 };
}

int main(void)
{
	struct drm_mode_set_plane was[4];
	struct drm_mode_crtc c;
	pkplanes s;

	c = fresh();
	show(0, 7, 0, 0, W, H);
	c.fb_id = 7;
	ck(!pkplanes_out(&s, OWN, PORT, &c, CONN) && !sets && pkplanes_back(&s, PORT, CRTC) && !sets,
	   "a port on the primary alone: nothing touched");

	c = fresh();
	show(2, 8, 0, 0, W, H);
	show(3, 9, -10, 20, 100, 50);
	memcpy(was, plane, sizeof was);
	ck(pkplanes_out(&s, OWN, PORT, &c, CONN) == 2 && c.fb_id == 8 && s.lent == 40 && plane[0].fb_id == 8 &&
	   !plane[2].fb_id && !plane[3].fb_id, "a compositor beside the primary: its frame on the primary, its planes off");
	plane[0].fb_id = 0;           /* the menu's, gone with its file */
	ck(pkplanes_back(&s, PORT, CRTC) && !plane[0].fb_id && !memcmp(&was[2], &plane[2], 2 * sizeof *was),
	   "and back: each as it was, one past the edge too, the primary off");

	c = fresh();
	show(1, 8, 100, 0, 640, 480);
	ck(pkplanes_out(&s, OWN, PORT, &c, CONN) == 1 && !c.fb_id && !s.lent && !plane[0].fb_id && !plane[1].fb_id,
	   "no plane that fills the panel: off, and nothing lent");
	ck(pkplanes_back(&s, PORT, CRTC) && plane[1].fb_id == 8 && plane[1].crtc_x == 100, "and back");

	c = fresh();
	show(0, 7, 0, 0, W, H);
	show(3, 9, 5, 5, 64, 64);
	c.fb_id = 7;
	ck(pkplanes_out(&s, OWN, PORT, &c, CONN) == 1 && plane[0].fb_id == 7 && !plane[3].fb_id && !s.lent,
	   "the primary and one over it: that one alone goes");
	ck(pkplanes_back(&s, PORT, CRTC) && plane[3].fb_id == 9 && plane[0].fb_id == 7, "and back");

	c = fresh();
	show(2, 8, 0, 0, W, H);
	no_atomic = true;
	ck(!pkplanes_out(&s, OWN, PORT, &c, CONN) && !sets, "a card that knows no atomic: nothing touched");
	no_atomic = false;
	no_place = true;
	ck(!pkplanes_out(&s, OWN, PORT, &c, CONN) && !sets, "a plane whose place cannot be read: nothing touched");
	printf(fails ? "pkplanes: %d failed\n" : "pkplanes: ok\n", fails);
	return fails != 0;
}
