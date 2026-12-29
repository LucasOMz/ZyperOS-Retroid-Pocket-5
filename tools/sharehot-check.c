/* SPDX-License-Identifier: GPL-3.0-only */
/* The real hotspot users over a fake radio. No socket or device. */
#include <stdio.h>
#include "../src/hotspotuse.h"

static hotspot_state state;
static int starts, stops, changes, fails;
static bool dns, refuse;

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL at %d: %s\n", __LINE__, #x); fails++; } } while (0)

hotspot_state hotspot_poll(void) { return state; }
bool hotspot_start_dns(bool own)
{
	starts++;
	if (refuse) return false;
	state = HOTSPOT_STARTING;
	dns = own;
	return true;
}
void hotspot_dns(bool own) { changes++; dns = own; }
void hotspot_stop(void) { stops++; state = HOTSPOT_OFF; }

int main(void)
{
	/* A private Link Cable or Share Games network must never become a
	 * browser network. A failed start leaves no ownership behind. */
	state = HOTSPOT_UP;
	CHECK(!hotspot_acquire(HOT_WATCH) && !starts && !stops);
	state = HOTSPOT_OFF;
	refuse = true;
	CHECK(!hotspot_acquire(HOT_WATCH) && !hotspot_in_use());
	refuse = false;
	starts = 0;
	CHECK(hotspot_acquire(HOT_WATCH) && starts == 1 && dns);
	CHECK(hotspot_acquire(HOT_FILES) && starts == 1 && dns);
	state = HOTSPOT_UP;
	hotspot_release(HOT_FILES);
	CHECK(hotspot_in_use() && !stops && dns);
	CHECK(hotspot_acquire(HOT_PLAYER) && !dns && starts == 1);
	CHECK(!hotspot_acquire(HOT_FILES));  /* both need port 80 */
	hotspot_release(HOT_FILES);
	CHECK(!stops && !dns);
	hotspot_release(HOT_PLAYER);
	CHECK(hotspot_in_use() && !stops && dns && changes == 2);
	hotspot_release(HOT_WATCH);
	CHECK(stops == 1 && !hotspot_in_use());
	/* Reverse order, and a failed radio while two users remain. */
	CHECK(hotspot_acquire(HOT_PLAYER) && !dns);
	state = HOTSPOT_UP;
	CHECK(hotspot_acquire(HOT_WATCH) && !dns);
	hotspot_release(HOT_WATCH);
	CHECK(!dns && stops == 1 && hotspot_in_use());
	hotspot_release(HOT_PLAYER);
	CHECK(stops == 2);
	CHECK(hotspot_acquire(HOT_FILES) && hotspot_acquire(HOT_WATCH));
	state = HOTSPOT_FAILED;
	CHECK(!hotspot_acquire(HOT_PLAYER));
	hotspot_release(HOT_WATCH);
	CHECK(stops == 2);
	hotspot_release(HOT_FILES);
	CHECK(stops == 3 && !hotspot_in_use());
	CHECK(hotspot_acquire(HOT_WATCH));
	hotspot_release(HOT_WATCH); /* cancel during setup */
	CHECK(stops == 4 && !hotspot_in_use());
	if (fails) return 1;
	puts("sharehot-check: ok");
	return 0;
}
