/* SPDX-License-Identifier: GPL-3.0-only */
/* A handheld on Share Games' Send To (src/share_screen.c, DESIGN.md 11.89),
 * and the cursor's row in its list. The list is built again at every pass:
 * the handhelds that answer on this network in the order they answered, then
 * the networks handhelds made of their own, a scan's, by signal. So a row can
 * come or go over the cursor's. Pure, no SDL: tools/sharetarget-check.c
 * holds it. */
#ifndef ZYPEROS_SHARE_TARGET_H
#define ZYPEROS_SHARE_TARGET_H

#include <stdbool.h>
#include <string.h>

#include "share.h"
#include "wifi.h"

typedef struct {
	char name[SHARE_NAME_MAX];
	char addr[16];                 /* on this network; "" for one on its own */
	char ssid[WIFI_SSID_MAX], bssid[20];
	bool own;
	bool cable;                    /* the other end of the USB-C cable */
} share_target;

/* The cursor's row in the list just built: `sel`, or the last row where the
 * list is shorter. `held` is the handheld the cursor was on as the list was
 * last drawn, NULL for none. */
static inline int share_target_sel(const share_target *t, int n, int sel, const share_target *held)
{
	(void)t;
	(void)held;
	return sel >= n ? (n ? n - 1 : 0) : sel;
}

#endif
