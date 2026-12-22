/* SPDX-License-Identifier: GPL-3.0-only */
/* Another handheld's own network, looked for and joined (src/ownnet.h) */
#include "ownnet.h"

#include "platform.h"
#include "wifi.h"

/* The radio as it was before the first scan: a scan brings the supplicant
 * up, and the end puts it back down if it was */
static bool g_radio_known, g_radio_was_off;

bool ownnet_scan_start(void)
{
	if (!g_radio_known) {
		g_radio_was_off = wifi_status(NULL, 0, NULL, 0) == WIFI_OFF;
		g_radio_known = true;
	}
	return wifi_up() && wifi_scan_start();
}

int ownnet_join_poll(char *addr, unsigned n)
{
	static unsigned at;
	unsigned now = plat_now_ms();

	if (at && now - at < 500u) return 0;
	at = now ? now : 1;
	return wifi_join_temp_poll(addr, (int)n);
}

void ownnet_join_end(void)
{
	wifi_join_temp_end();
	if (g_radio_known && g_radio_was_off) wifi_down();
	g_radio_known = g_radio_was_off = false;
}
