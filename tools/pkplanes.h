/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PKPLANES_H
#define ZYPEROS_PKPLANES_H

/* A port's planes out of the in-game menu's way, and back (tools/portkeys.c,
 * menu_show_as).
 *
 * The launcher shows its menu as SDL does, with SETCRTC and page flips, which
 * go to the one plane the kernel calls the CRTC's primary. Most ports show the
 * same way, and the menu takes their place. A compositor need not: gamescope,
 * which Steam runs under, asks for planes by libliftoff, which tries the last
 * primary plane the card lists first, and msm lists one for every CRTC, each
 * good on any of them. The frame is then on a plane the menu does not touch,
 * and at the same zpos the plane with the higher number is on top
 * (drm_atomic_commit_zpos_cmp): the menu was up under the game, seen on the
 * RP5 as a game that froze at MENU and went on at the next one.
 *
 * So with the port stopped, and its master still borrowed:
 *   out   its planes on the CRTC are noted. Where the primary has no frame, it
 *         gets the port's own, if one plane fills the panel with it, so the
 *         panel shows it until the menu is up (and the caller can keep it as
 *         the menu's ground); then every other plane goes off;
 *   back  they are set again as they were, and the primary off if it was.
 * The planes' other properties (zpos, blending) are left as they are by both.
 *
 * Where each plane is comes from its properties, which the kernel shows only
 * to a file that said it knows atomic; asked for on a file of this process's
 * own, as the port's would then see its display otherwise too. A card without
 * them, or a port on the primary alone: nothing is touched. */

#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>

#define PKPLANES_MAX 32

typedef struct {
	struct drm_mode_set_plane p[PKPLANES_MAX];   /* on, as SETPLANE takes them; the primary not among them */
	unsigned n;
	uint32_t lent;               /* the primary, when it had no frame and was lent the port's; 0 else */
} pkplanes;

/* One plane as it is, from its properties. False: not all of them there */
static bool pkplanes_place(int fd, struct drm_mode_set_plane *p)
{
	static const char *const NAME[] = { "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "SRC_X", "SRC_Y", "SRC_W", "SRC_H" };
	uint32_t ids[96];
	uint64_t val[96];
	struct drm_mode_obj_get_properties o = {
		.props_ptr = (uintptr_t)ids, .prop_values_ptr = (uintptr_t)val, .count_props = 96,
		.obj_id = p->plane_id, .obj_type = DRM_MODE_OBJECT_PLANE,
	};
	uint64_t at[8];
	unsigned i, k, got = 0;

	if (ioctl(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &o) < 0 || o.count_props > 96) return false;
	for (i = 0; i < o.count_props; i++) {
		struct drm_mode_get_property g = { .prop_id = ids[i] };

		if (ioctl(fd, DRM_IOCTL_MODE_GETPROPERTY, &g) < 0) continue;
		for (k = 0; k < 8; k++)
			if (!strcmp(g.name, NAME[k])) {
				at[k] = val[i];
				got |= 1u << k;
			}
	}
	if (got != 0xff) return false;
	p->crtc_x = (int32_t)at[0];  p->crtc_y = (int32_t)at[1];
	p->crtc_w = (uint32_t)at[2]; p->crtc_h = (uint32_t)at[3];
	p->src_x = (uint32_t)at[4];  p->src_y = (uint32_t)at[5];
	p->src_w = (uint32_t)at[6];  p->src_h = (uint32_t)at[7];
	return true;
}

/* The planes showing a frame on `crtc`, by a file of one's own. -1: the card
 * does not say, or one cannot be read whole and so could not be put back */
static int pkplanes_on(int fd, uint32_t crtc, struct drm_mode_set_plane *out)
{
	struct drm_set_client_cap cap = { DRM_CLIENT_CAP_ATOMIC, 1 };
	struct drm_mode_get_plane_res res = { 0 };
	uint32_t ids[64];
	unsigned i;
	int n = 0;

	if (ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap) < 0) return -1;
	res.plane_id_ptr = (uintptr_t)ids;
	res.count_planes = 64;
	if (ioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &res) < 0 || res.count_planes > 64) return -1;
	for (i = 0; i < res.count_planes; i++) {
		struct drm_mode_get_plane g = { .plane_id = ids[i] };

		if (ioctl(fd, DRM_IOCTL_MODE_GETPLANE, &g) < 0 || g.crtc_id != crtc || !g.fb_id) continue;
		if (n == PKPLANES_MAX) return -1;
		out[n] = (struct drm_mode_set_plane){ .plane_id = ids[i], .crtc_id = crtc, .fb_id = g.fb_id };
		if (!pkplanes_place(fd, &out[n])) return -1;
		n++;
	}
	return n;
}

static bool pkplanes_off(int master, uint32_t plane, uint32_t crtc)
{
	struct drm_mode_set_plane p = { .plane_id = plane, .crtc_id = crtc };

	return ioctl(master, DRM_IOCTL_MODE_SETPLANE, &p) == 0;
}

/* `own` a file of this process's, `master` the port's, borrowed; `c` the CRTC
 * as GETCRTC gave it, whose fb_id becomes the frame lent to the primary;
 * `conn` its connector. The number of planes now off */
static unsigned pkplanes_out(pkplanes *s, int own, int master, struct drm_mode_crtc *c, uint32_t conn)
{
	struct drm_mode_set_plane was[PKPLANES_MAX], now[PKPLANES_MAX];
	int n, m, i, k;

	memset(s, 0, sizeof *s);
	if (!c->mode_valid || (n = pkplanes_on(own, c->crtc_id, was)) <= 0) return 0;
	if (!c->fb_id && conn) {
		const uint32_t w = c->mode.hdisplay, h = c->mode.vdisplay;

		for (i = 0; i < n; i++)
			if (!was[i].crtc_x && !was[i].crtc_y && was[i].crtc_w == w && was[i].crtc_h == h &&
			    !was[i].src_x && !was[i].src_y && was[i].src_w == w << 16 && was[i].src_h == h << 16) break;
		if (i < n) {
			struct drm_mode_crtc set = *c;

			set.fb_id = was[i].fb_id;
			set.x = set.y = 0;
			set.set_connectors_ptr = (uintptr_t)&conn;
			set.count_connectors = 1;
			if (ioctl(master, DRM_IOCTL_MODE_SETCRTC, &set) == 0) {
				/* Which plane that was: the one on now that was not */
				m = pkplanes_on(own, c->crtc_id, now);
				for (i = 0; i < m && !s->lent; i++) {
					for (k = 0; k < n && was[k].plane_id != now[i].plane_id; k++) {}
					if (k == n) s->lent = now[i].plane_id;
				}
				c->fb_id = set.fb_id;
				c->x = c->y = 0;
			}
		}
	}
	/* The primary, where it had a frame of the port's: the first with that
	 * frame. The menu takes its place, and SETCRTC puts it back */
	for (i = 0, k = !s->lent && c->fb_id; i < n; i++) {
		if (k && was[i].fb_id == c->fb_id) k = 0;
		else if (pkplanes_off(master, was[i].plane_id, c->crtc_id)) s->p[s->n++] = was[i];
	}
	return s->n;
}

/* The master borrowed again and the primary's frame back. False: a plane the
 * card did not take; the port sets its own at its next frame */
static bool pkplanes_back(const pkplanes *s, int master, uint32_t crtc)
{
	bool ok = true;
	unsigned i;

	for (i = 0; i < s->n; i++) {
		struct drm_mode_set_plane p = s->p[i];

		if (ioctl(master, DRM_IOCTL_MODE_SETPLANE, &p) < 0) ok = false;
	}
	/* Last, and only under the port's own frame: no dark blink */
	if (ok && s->lent && !pkplanes_off(master, s->lent, crtc)) ok = false;
	return ok;
}

#endif
