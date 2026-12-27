/* SPDX-License-Identifier: GPL-3.0-only */
/* WiFi over the stock wpa_supplicant. See wifi.h for the position: none of
 * this is ZyperOS's own networking, it is a client of firmware that already
 * works.
 *
 * Everything runs through fork/execv rather than popen, and that is not
 * fastidiousness. An SSID is 32 arbitrary octets chosen by whoever owns the
 * access point, it arrives here from the air, and this process is root. A
 * network named `"; rm -rf / #` handed to a shell is a remote command
 * execution from anyone standing near the device. execv passes arguments as
 * a vector and never parses them, which removes the whole class rather than
 * escaping around it -- and it fixes the ordinary bugs too, since SSIDs with
 * spaces and quotes in them are common and legal.
 *
 * The passphrase still reaches wpa_cli as an argument, so it is briefly
 * visible in /proc/<pid>/cmdline. Closing that means speaking the control
 * protocol over its unix socket directly instead of shelling out at all.
 * Worth doing if this device ever runs anything untrusted; today the only
 * processes on it are the launcher, the emulator and plastron's own services,
 * and anything that could read that cmdline is already root.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "spawn.h"
#include "spawnread.h"
#include "wifi.h"
#include "wifinow.h"

/* ---- a scan's results, read (pure: every build, and the check) ------------ */

bool wifi_bssid_ok(const char *s)
{
	int i;

	if (!s || strlen(s) != 17) return false;
	for (i = 0; i < 17; i++) {
		char c = s[i];

		if (i % 3 == 2) {
			if (c != ':') return false;
		} else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
			return false;
		}
	}
	return true;
}

/* Split out so the blocking and non-blocking entry points share one parser
 * rather than drifting apart, and the Link Cable's take reads the same
 * lines. Destroys `buf`. */
int wifi_scan_parse(char *buf, char known[][WIFI_SSID_MAX], int nknown,
                    const char *prefix, wifi_net *out, int max)
{
	size_t plen = prefix ? strlen(prefix) : 0;
	char *line, *save;
	int n = 0, i;

	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *f[5], *p = line;
		int col = 0;
		wifi_net e;

		if (!strncmp(line, "bssid", 5)) continue; /* header */
		/* bssid \t freq \t signal \t flags \t ssid, and the ssid is last
		 * because it may itself contain anything except a tab. */
		while (col < 5) {
			f[col++] = p;
			p = strchr(p, '\t');
			if (!p) break;
			*p++ = '\0';
		}
		if (col < 5) continue;                    /* hidden: no ssid column */
		if (!f[4][0]) continue;
		if (prefix && strncmp(f[4], prefix, plen)) continue;

		memset(&e, 0, sizeof e);
		snprintf(e.ssid, sizeof e.ssid, "%s", f[4]);
		if (wifi_bssid_ok(f[0])) snprintf(e.bssid, sizeof e.bssid, "%s", f[0]);
		e.signal = atoi(f[2]);
		e.secured = strstr(f[3], "WPA") || strstr(f[3], "WEP");
		for (i = 0; i < nknown; i++)
			if (!strcmp(known[i], e.ssid)) { e.known = true; break; }

		if (prefix) {
			/* One row per radio. A Link Cable host is one handheld's
			 * hotspot, one radio; two radios under its name are two
			 * handhelds whose addresses end alike, and each is a host of
			 * its own. The same radio twice (a scan that heard it on
			 * two passes) is one row. */
			for (i = 0; i < n; i++)
				if (e.bssid[0] ? !strcmp(out[i].bssid, e.bssid)
				               : !out[i].bssid[0] && !strcmp(out[i].ssid, e.ssid)) break;
		} else {
			/* One row per SSID. An access point with two radios answers
			 * twice and a mesh answers once per node; showing the same
			 * name three times would be a list of hardware, not a list
			 * of networks. Strongest wins, because that is the one it
			 * will actually associate with. */
			for (i = 0; i < n; i++)
				if (!strcmp(out[i].ssid, e.ssid)) break;
		}
		if (i < n) {
			if (e.signal > out[i].signal) {
				out[i].signal = e.signal;
				memcpy(out[i].bssid, e.bssid, sizeof e.bssid);
			}
			continue;
		}
		if (n < max) out[n++] = e;
	}

	/* Strongest first. n is at most WIFI_MAX_NETS, so an insertion sort is
	 * the right amount of machinery. */
	for (i = 1; i < n; i++) {
		wifi_net t = out[i];
		int j = i - 1;
		while (j >= 0 && out[j].signal < t.signal) { out[j + 1] = out[j]; j--; }
		out[j + 1] = t;
	}
	return n;
}

/* One `key=value` line's value out of wpa_cli's status, "" with none */
static void status_value(const char *text, const char *key, char *out, size_t cap)
{
	size_t klen = strlen(key);
	const char *p = text;

	out[0] = '\0';
	while (p && *p) {
		if (!strncmp(p, key, klen) && p[klen] == '=') {
			const char *v = p + klen + 1, *e = strchr(v, '\n');
			size_t n = e ? (size_t)(e - v) : strlen(v);

			if (n >= cap) n = cap - 1;
			memcpy(out, v, n);
			out[n] = '\0';
			return;
		}
		p = strchr(p, '\n');
		if (p) p++;
	}
}

bool wifi_rejoin_parse(const char *status, char *scan, char *nets)
{
	char state[64], addr[64], known[WIFI_MAX_NETS][WIFI_SSID_MAX], *line, *save;
	wifi_net heard[WIFI_MAX_NETS];
	int nknown = 0, n, i;

	if (!status) return false;
	status_value(status, "wpa_state", state, sizeof state);
	status_value(status, "ip_address", addr, sizeof addr);
	/* Joined with no address yet, and the joining steps themselves: the
	 * way back is under way (wifi_status calls these Connecting, but for
	 * SCANNING and DISCONNECTED, which it calls Idle) */
	if (!strcmp(state, "COMPLETED")) return !addr[0];
	if (!strcmp(state, "ASSOCIATING") || !strcmp(state, "ASSOCIATED") || !strcmp(state, "AUTHENTICATING") ||
	    !strcmp(state, "4WAY_HANDSHAKE") || !strcmp(state, "GROUP_HANDSHAKE"))
		return true;
	if (strcmp(state, "SCANNING") && strcmp(state, "DISCONNECTED")) return false;
	/* Scanning after a drop: back only to a network it holds, turned on,
	 * that its scan still hears */
	for (line = nets ? strtok_r(nets, "\n", &save) : NULL; line; line = strtok_r(NULL, "\n", &save)) {
		char *ssid = strchr(line, '\t'), *end;

		if (!ssid || !strncmp(line, "network id", 10)) continue;
		if (strstr(line, "[DISABLED]") || strstr(line, "[TEMP-DISABLED]")) continue;
		end = strchr(++ssid, '\t');
		if (end) *end = '\0';
		if (ssid[0] && nknown < WIFI_MAX_NETS) snprintf(known[nknown++], WIFI_SSID_MAX, "%s", ssid);
	}
	if (!nknown || !scan) return false;
	n = wifi_scan_parse(scan, known, nknown, NULL, heard, WIFI_MAX_NETS);
	for (i = 0; i < n; i++)
		if (heard[i].known) return true;
	return false;
}

wifi_state wifi_status_read(const char *text, char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	char state[64], addr[64];

	if (ssid && ssid_cap) status_value(text, "ssid", ssid, (size_t)ssid_cap);
	if (ip && ip_cap) status_value(text, "ip_address", ip, (size_t)ip_cap);
	status_value(text, "wpa_state", state, sizeof state);
	if (!state[0]) return WIFI_OFF;

	/* COMPLETED is associated, which is not the same as usable.
	 *
	 * wpa_supplicant rejoins a saved network on its own at startup, so the
	 * state reaches COMPLETED before the DHCP client has a lease - and
	 * reporting that as CONNECTED put the SSID in the menu and lit up every
	 * row that needs the network. Over The Hare then opened and said "Wi-Fi
	 * went away", which is the one thing that had not happened. An
	 * association with no address is still connecting. */
	if (!strcmp(state, "COMPLETED")) {
		status_value(text, "ip_address", addr, sizeof addr);
		return addr[0] ? WIFI_CONNECTED : WIFI_CONNECTING;
	}
	if (!strcmp(state, "SCANNING") || !strcmp(state, "DISCONNECTED") ||
	    !strcmp(state, "INACTIVE"))   return WIFI_IDLE;
	return WIFI_CONNECTING;
}

#ifdef __linux__

#include <unistd.h>

#define WPA_CLI  "/usr/sbin/wpa_cli"
#define WPA_SOCK "/var/run/wpa_supplicant"   /* wpa_supplicant's own default */
#define WLAN     "wlan0"

/* wpa_cli with the socket and interface always supplied, because forgetting
 * either makes it talk to a default path that does not exist here and fail in
 * a way that looks like "no wifi" rather than "wrong arguments". */
static int wpa(char *out, size_t cap, const char *a, const char *b,
               const char *c, const char *d)
{
	char *argv[10];
	int n = 0;

	argv[n++] = (char *)WPA_CLI;
	argv[n++] = (char *)"-p";
	argv[n++] = (char *)WPA_SOCK;
	argv[n++] = (char *)"-i";
	argv[n++] = (char *)WLAN;
	if (a) argv[n++] = (char *)a;
	if (b) argv[n++] = (char *)b;
	if (c) argv[n++] = (char *)c;
	if (d) argv[n++] = (char *)d;
	argv[n] = NULL;
	return spawn_capture(argv, out, cap, 0);
}

static bool wpa_ok(const char *a, const char *b, const char *c, const char *d)
{
	char out[128];
	return wpa(out, sizeof out, a, b, c, d) == 0 && strncmp(out, "OK", 2) == 0;
}

#define SAID_MAX (16 * 1024)   /* 80 kernel lines and the firmware's, with room */
bool wifi_up(void)
{
	char out[128], *said;
	int i;

	/* A hotspot's end or a press on the switch still at work: its start is
	 * this one, and its stop would undo it */
	wifi_turn_wait();
	if (wpa(out, sizeof out, "ping", NULL, NULL, NULL) == 0 &&
	    strstr(out, "PONG")) return true;

	/* What the script says goes to the log if Wi-Fi does not come up: why,
	 * as far as the system can tell (the Brick's names its chip driver's
	 * kernel lines and its firmware files' sums), all a player with no
	 * network has to send. A longer answer is cut at SAID_MAX */
	said = malloc(SAID_MAX);
	{
		char *argv[] = { (char *)"/etc/init.d/wpa_supplicant",
		                 (char *)"start", NULL };
		spawn_capture(argv, said, said ? SAID_MAX : 0, 0);
	}
	/* The stock start_service retries `ifconfig wlan0 up` five times with
	 * usleep 500000 between, so the socket is not there the instant this
	 * returns. Wait for the socket rather than for a guessed duration. */
	for (i = 0; i < 20; i++) {
		sleep(1);
		if (wpa(out, sizeof out, "ping", NULL, NULL, NULL) == 0 &&
		    strstr(out, "PONG")) { free(said); return true; }
	}
	/* Every caller says so on its own page */
	wifi_turn_told();
	fprintf(stderr, "wifi: Wi-Fi On did not come up\n");
	if (said && said[0]) fprintf(stderr, "%s%s", said, said[strlen(said) - 1] == '\n' ? "" : "\n");
	free(said);
	return false;
}

void wifi_down(void)
{
	char *argv[] = { (char *)"/etc/init.d/wpa_supplicant",
	                 (char *)"stop", NULL };

	wifi_turn_wait();
	spawn_capture(argv, NULL, 0, 0);
}

long wifi_down_begin(void)
{
	char *argv[] = { (char *)"/etc/init.d/wpa_supplicant",
	                 (char *)"stop", NULL };
	return spawn_child(argv);
}

/* Saved networks, so the list can say which ones are already known. */
static int nets_read(char *text, char list[][WIFI_SSID_MAX], int max)
{
	char *line, *save;
	int n = 0;

	for (line = strtok_r(text, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t');
		char *end;
		if (!tab) continue;                       /* the header has no tabs */
		if (!strncmp(line, "network id", 10)) continue;
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (n < max) snprintf(list[n++], WIFI_SSID_MAX, "%s", tab);
	}
	return n;
}

static int known_ssids(char list[][WIFI_SSID_MAX], int max)
{
	char out[4096];

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return 0;
	return nets_read(out, list, max);
}

/* The networks the supplicant already holds, with no scan and no radio time.
 * Instant, so a screen has something to show while a scan runs. Signal is 0 and
 * meaningless until the scan lands - a saved network is not necessarily in
 * range, and this deliberately does not pretend to know. */
int wifi_known(wifi_net *out, int max)
{
	char list[WIFI_MAX_NETS][WIFI_SSID_MAX];
	int n, i, k = 0;

	n = known_ssids(list, WIFI_MAX_NETS);
	for (i = 0; i < n && k < max; i++) {
		memset(&out[k], 0, sizeof out[k]);
		/* Bounded read, not just a bounded write. known_ssids terminates
		 * every row, but the compiler cannot see that and assumes the copy
		 * could run the whole 24 x 33 array. */
		snprintf(out[k].ssid, sizeof out[k].ssid, "%.*s",
		         (int)(WIFI_SSID_MAX - 1), list[i]);
		out[k].known = true;
		out[k].secured = true;    /* a saved network needed a key, or did not */
		k++;
	}
	return k;
}

/* The supplicant's control socket for wlan0. It is there while wpa_supplicant
 * runs and goes with it: wifi_down stops the service, and the socket is
 * removed. Asking for it is one stat, where asking wpa_cli is a fork out of
 * a 119 MB process that then fails - which, with the radio off on the Brick
 * (plat_has_wifi is always true there), the shelf's status corner did every
 * two seconds. */
static bool wpa_running(void)
{
	return access(WPA_SOCK "/" WLAN, F_OK) == 0;
}

/* A scan that does not block the caller.
 *
 * The settling rule is the same one wifi_scan has always used and it is not
 * negotiable: results fill in over several seconds and the WEAK entries arrive
 * last. Measured 2026-08-29, a flat 3-second wait returned one network where
 * the radio could see two, and the one it dropped was the weaker of the pair -
 * exactly the network somebody is squinting at the list for. Two identical
 * counts in a row means it has finished; a cap stops a radio that never settles
 * from scanning forever.
 *
 * What changed is only WHO waits: nobody. This holds the same state across
 * calls and asks for the results once a second, each question a program
 * started and read when it has ended (spawnread.h), so a screen can poll it
 * from the frame it is already drawing. */
static char g_scan[8192], g_nets[4096];   /* scan_results; list_networks at its end */
static int  g_scan_last, g_scan_stable, g_scan_ticks;
static time_t g_scan_next;

/* The question on its way, none waited for: the scan asked for, its results
 * a second at a time, then the saved networks for the rows' words */
static enum { SCAN_NONE, SCAN_ASKED, SCAN_REST, SCAN_RESULTS, SCAN_NETS, SCAN_LEFT } g_scanning;
static spawn_read g_scan_ask;
static bool g_scan_over;       /* it has ended, with g_scan_rc */
static int  g_scan_rc;

static bool scan_ask(int step, const char *what)
{
	char *argv[] = { (char *)WPA_CLI, (char *)"-p", (char *)WPA_SOCK, (char *)"-i", (char *)WLAN,
	                 (char *)what, NULL };

	g_scan_over = false;
	if (!spawn_read_begin(&g_scan_ask, argv, 10)) return false;
	g_scanning = step;
	return true;
}

static void back_tend(void);

/* Each loop's too: one left by a page that closed is ended and reaped */
void wifi_scan_tend(void)
{
	back_tend();
	if (g_scanning != SCAN_NONE && g_scanning != SCAN_REST && !g_scan_over)
		g_scan_over = spawn_read_ended(&g_scan_ask, &g_scan_rc);
}

/* One look at the results: whether they have settled */
static bool scan_settled(void)
{
	const char *q;
	int c = 0;

	/* Networks, not lines: scan_results always starts with its header line
	 * ("bssid / frequency / signal level / flags / ssid"), so an empty list
	 * is one line, and two looks at it were taken for a settled scan. That
	 * ended the first scan after Wi-Fi came on, when the supplicant has
	 * heard nothing yet, with no networks: the Smart Pro S's AIC8800 takes
	 * 2.5 s over both bands, and the third look comes 2 to 3 s in. An empty
	 * list now waits for the cap. */
	for (q = g_scan; *q; q++) if (*q == '\n') c++;
	if (c > 1 && c == g_scan_last) return ++g_scan_stable >= 2;
	g_scan_stable = 0;
	g_scan_last = c;
	return false;
}

bool wifi_scan_start(void)
{
	if (!wpa_running()) return false;
	g_scan[0] = g_nets[0] = '\0';
	g_scan_last = -1;
	g_scan_stable = 0;
	g_scan_ticks = 0;
	g_scan_next = time(NULL) + 1;
	/* One still on its way from a list that was closed ends first */
	if (g_scanning != SCAN_NONE && g_scanning != SCAN_REST) {
		spawn_read_stop(&g_scan_ask);
		g_scanning = SCAN_LEFT;
		return true;
	}
	return scan_ask(SCAN_ASKED, "scan");
}

/* 0 while running, 1 when results are ready to take, -1 if no scan is running.
 * Safe to call every frame: it waits for nothing. */
int wifi_scan_poll(void)
{
	bool over = false;

	if (g_scanning == SCAN_NONE) return -1;
	wifi_scan_tend();
	if (g_scanning != SCAN_REST && !g_scan_over) return 0;
	switch (g_scanning) {
	case SCAN_LEFT:
		if (!scan_ask(SCAN_ASKED, "scan")) g_scanning = SCAN_REST;
		return 0;
	case SCAN_RESULTS:
		if (g_scan_rc == 0) {
			snprintf(g_scan, sizeof g_scan, "%s", g_scan_ask.out);
			over = scan_settled();
		}
		break;
	case SCAN_NETS:
		if (g_scan_rc == 0) snprintf(g_nets, sizeof g_nets, "%.*s", (int)sizeof g_nets - 1, g_scan_ask.out);
		g_scanning = SCAN_NONE;
		return 1;
	case SCAN_NONE:
	case SCAN_ASKED:
	case SCAN_REST:
		break;
	}
	g_scanning = SCAN_REST;
	if (!over) {
		if (time(NULL) < g_scan_next) return 0;
		g_scan_next = time(NULL) + 1;
		if (++g_scan_ticks < 9) {                 /* cap */
			scan_ask(SCAN_RESULTS, "scan_results");
			return 0;
		}
	}
	if (scan_ask(SCAN_NETS, "list_networks")) return 0;
	g_scanning = SCAN_NONE;
	return 1;
}

int wifi_scan_take(wifi_net *out, int max)
{
	char known[WIFI_MAX_NETS][WIFI_SSID_MAX], nets[sizeof g_nets];
	int nknown;

	if (g_scan_last <= 0) return 0;           /* radio up, nothing heard */
	memcpy(nets, g_nets, sizeof nets);
	nknown = nets_read(nets, known, WIFI_MAX_NETS);
	return wifi_scan_parse(g_scan, known, nknown, NULL, out, max);
}

int wifi_scan_take_named(const char *prefix, wifi_net *out, int max)
{
	if (g_scan_last <= 0) return 0;
	return wifi_scan_parse(g_scan, NULL, 0, prefix ? prefix : "", out, max);
}

/* The blocking form, kept for the --wifi diagnostic where standing still is
 * exactly what is wanted. Built on the same three calls so there is one scan
 * implementation rather than two that can disagree. */
int wifi_scan(wifi_net *out, int max)
{
	if (!wifi_scan_start()) return -1;
	while (wifi_scan_poll() == 0) usleep(50 * 1000);
	return wifi_scan_take(out, max);
}

/* The address. ZyperOS starts no DHCP client of its own: the system's
 * wpa_cli in action mode owns wlan0's (plastron's /usr/lib/zyperos/wifi-dhcp,
 * which /etc/init.d/wpa_supplicant starts with the supplicant). It asks for a
 * lease on each join, the supplicant's own CONNECTED, and lets it go on each
 * drop, so a join here, a rejoin by the supplicant itself or the Link
 * Cable's join all get an address with nothing asked from this file. It used
 * to be asked from here and from launch.sh as each saw a join, and at a
 * Smart Pro's start (2026-11-30) both saw the same one in the same
 * millisecond: two clients on wlan0, each with a lease. */

wifi_state wifi_status(char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	char out[2048], name[WIFI_SSID_MAX] = "", addr[64] = "";
	wifi_state st = WIFI_OFF;
	const unsigned asked = wifi_now_ms();

	if (wpa_running() && wpa(out, sizeof out, "status", NULL, NULL, NULL) == 0)
		st = wifi_status_read(out, name, sizeof name, addr, sizeof addr);
	if (ssid && ssid_cap) snprintf(ssid, (size_t)ssid_cap, "%s", name);
	if (ip && ip_cap) snprintf(ip, (size_t)ip_cap, "%s", addr);
	wifi_heard(asked, st, name, addr);
	return st;
}

/* Three questions, each asked once the one before it was answered */
static struct {
	spawn_read ask;
	int        step;         /* 0 none, 1 status, 2 scan_results, 3 list_networks */
	bool       over, left;   /* the one that ran has ended, with rc; nobody waits for it */
	int        rc;
	unsigned   asked;
	char       status[2048], scan[8192];
} g_back;

static bool back_ask(int step, const char *what)
{
	char *argv[] = { (char *)wifi_cli(), (char *)"-p", (char *)wifi_sock(), (char *)"-i", (char *)WLAN,
	                 (char *)what, NULL };

	g_back.over = false;
	g_back.step = spawn_read_begin(&g_back.ask, argv, 10) ? step : 0;
	return g_back.step != 0;
}

static void back_tend(void)
{
	if (g_back.step && !g_back.over) g_back.over = spawn_read_ended(&g_back.ask, &g_back.rc);
	if (g_back.left && (!g_back.step || g_back.over)) {
		g_back.step = 0;
		g_back.left = false;
	}
}

void wifi_rejoining_anew(void)
{
	if (!g_back.step) return;
	if (!g_back.over) spawn_read_stop(&g_back.ask);
	g_back.left = true;
	back_tend();
}

int wifi_rejoining(void)
{
	char name[WIFI_SSID_MAX], addr[64];
	const char *said;
	wifi_state st;

	back_tend();
	if (g_back.left) return -1;
	if (!g_back.step) {
		if (!wifi_running()) return 0;
		g_back.asked = wifi_now_ms();
		return back_ask(1, "status") ? -1 : 0;
	}
	if (!g_back.over) return -1;
	said = g_back.rc == 0 ? g_back.ask.out : "";
	if (g_back.step == 1) {
		if (g_back.rc != 0) { g_back.step = 0; return 0; }
		snprintf(g_back.status, sizeof g_back.status, "%.*s", (int)sizeof g_back.status - 1, said);
		st = wifi_status_read(g_back.status, name, sizeof name, addr, sizeof addr);
		wifi_heard(g_back.asked, st, name, addr);
		return back_ask(2, "scan_results") ? -1 : 0;
	}
	if (g_back.step == 2) {
		snprintf(g_back.scan, sizeof g_back.scan, "%.*s", (int)sizeof g_back.scan - 1, said);
		return back_ask(3, "list_networks") ? -1 : 0;
	}
	g_back.step = 0;
	if (g_back.rc != 0) g_back.ask.out[0] = '\0';
	return wifi_rejoin_parse(g_back.status, g_back.scan, g_back.ask.out);
}

/* The id wpa_supplicant already has for this SSID, or -1. */
static int saved_id(const char *ssid, char *out_id, size_t cap)
{
	char out[4096];
	char *line, *save;

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return -1;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t'), *end;
		if (!tab || !strncmp(line, "network id", 10)) continue;
		*tab = '\0';
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (strcmp(tab, ssid)) continue;
		snprintf(out_id, cap, "%.15s", line);
		return 0;
	}
	return -1;
}

bool wifi_connect(const char *ssid, const char *psk)
{
	char out[256], id[16], quoted[WIFI_SSID_MAX + 4], qpsk[80];
	bool reused = false;
	int i;

	if (!ssid || !*ssid) return false;
	if (!wifi_up()) return false;

	/* An already-saved network is joined by its id. Creating a second entry
	 * for it and handing that entry no passphrase produced a key_mgmt=NONE
	 * config - an OPEN network - pointed at a WPA2 access point, which cannot
	 * associate. That is what "connect to a saved network" did until
	 * 2026-08-29, and it failed every time. */
	if (psk && *psk) {
		/* A new passphrase for a known SSID replaces the old entry rather
		 * than sitting beside it, or the stale one competes to associate. */
		if (saved_id(ssid, id, sizeof id) == 0)
			wpa(out, sizeof out, "remove_network", id, NULL, NULL);
	} else if (saved_id(ssid, id, sizeof id) == 0) {
		reused = true;
	}

	if (!reused && wpa(out, sizeof out, "add_network", NULL, NULL, NULL) != 0)
		return false;
	if (!reused)
	{	/* the id is the last line, and there may be a status line above it */
		char *nl = strrchr(out, '\n');
		char *v = out;
		while (nl && (nl == out || nl[1] == '\0')) { *nl = '\0'; nl = strrchr(out, '\n'); }
		if (nl) v = nl + 1;
		snprintf(id, sizeof id, "%.15s", v);
	}
	if (!id[0] || id[0] < '0' || id[0] > '9') return false;

	/* wpa_supplicant wants the value quoted INSIDE the argument: the quotes
	 * are part of the config syntax, not shell quoting, and execv would never
	 * have stripped them anyway. */
	if (!reused) {
		snprintf(quoted, sizeof quoted, "\"%s\"", ssid);
		if (!wpa_ok("set_network", id, "ssid", quoted)) goto fail;

		if (psk && *psk) {
			snprintf(qpsk, sizeof qpsk, "\"%s\"", psk);
			if (!wpa_ok("set_network", id, "psk", qpsk)) goto fail;
		} else {
			/* Genuinely open, and only because the scan said so. */
			if (!wpa_ok("set_network", id, "key_mgmt", "NONE")) goto fail;
		}
	}

	if (!wpa_ok("enable_network", id, NULL, NULL)) goto fail;
	if (!wpa_ok("select_network", id, NULL, NULL)) goto fail;

	/* Association is not instant and a wrong passphrase looks exactly like a
	 * slow one until the supplicant gives up, so this waits rather than
	 * reporting a success the moment the command was accepted. CONNECTED is
	 * with the address the join's DHCP client got (see wifi_status). */
	for (i = 0; i < (int)(WIFI_JOIN_WAIT_MS / 1000); i++) {
		sleep(1);
		if (wifi_status(NULL, 0, NULL, 0) == WIFI_CONNECTED) break;
	}
	if (wifi_status(NULL, 0, NULL, 0) != WIFI_CONNECTED) goto fail;

	/* Only now is the credential worth keeping. Saving before association
	 * would fill the config with passwords that never worked. */
	wpa(out, sizeof out, "save_config", NULL, NULL, NULL);
	return true;

fail:
	/* select_network disables every OTHER network, so a failed attempt used
	 * to leave the whole saved list switched off - one bad try and the device
	 * never rejoined anything again, silently, with wpa_state sitting at
	 * INACTIVE and the saved entry marked [DISABLED]. Put them back. */
	if (!reused) wpa(out, sizeof out, "remove_network", id, NULL, NULL);
	wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
	return false;
}

bool wifi_forget(const char *ssid)
{
	char out[4096];
	char *line, *save;
	bool hit = false;

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return false;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t');
		char *end, id[16];
		if (!tab || !strncmp(line, "network id", 10)) continue;
		*tab = '\0';
		snprintf(id, sizeof id, "%.15s", line);
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (strcmp(tab, ssid)) continue;
		if (wpa_ok("remove_network", id, NULL, NULL)) hit = true;
	}
	if (hit) {
		char tmp[128];
		wpa(tmp, sizeof tmp, "save_config", NULL, NULL, NULL);
	}
	return hit;
}

bool wifi_remember(const char *ssid, const char *key_mgmt, const char *psk)
{
	char out[256], id[16], quoted[WIFI_SSID_MAX + 4];
	char *nl, *v;

	if (!ssid || !*ssid || saved_id(ssid, id, sizeof id) == 0) return false;
	if (wpa(out, sizeof out, "add_network", NULL, NULL, NULL) != 0) return false;
	/* the id is the last line, as wifi_connect reads it */
	v = out;
	nl = strrchr(out, '\n');
	while (nl && (nl == out || nl[1] == '\0')) { *nl = '\0'; nl = strrchr(out, '\n'); }
	if (nl) v = nl + 1;
	snprintf(id, sizeof id, "%.15s", v);
	if (!id[0] || id[0] < '0' || id[0] > '9') return false;
	snprintf(quoted, sizeof quoted, "\"%s\"", ssid);
	/* As the other handheld's file has it: a passphrase in its quotes or
	 * 64 hex digits, and its key management; enabled, never selected, so
	 * the network joined now stays joined */
	if (!wpa_ok("set_network", id, "ssid", quoted) ||
	    (psk && *psk && !wpa_ok("set_network", id, "psk", psk)) ||
	    (key_mgmt && *key_mgmt && !wpa_ok("set_network", id, "key_mgmt", key_mgmt)) ||
	    !wpa_ok("enable_network", id, NULL, NULL)) {
		wpa_ok("remove_network", id, NULL, NULL);
		return false;
	}
	wpa(out, sizeof out, "save_config", NULL, NULL, NULL);
	return true;
}

/* ---- a network for a while (the Link Cable) -------------------------------- */

static char g_temp_id[16];
static bool g_temp_was_off;
static unsigned g_temp_asked;    /* the join's last question */
static bool     g_temp_heard;    /* ...and it was answered */

bool wifi_join_temp(const char *ssid, const char *bssid, const char *psk)
{
	char out[256], quoted[WIFI_SSID_MAX + 4], qpsk[80];
	char *nl, *v;

	if (!ssid || !*ssid || g_temp_id[0]) return false;
	if (bssid && *bssid && !wifi_bssid_ok(bssid)) return false;
	wifi_turn_wait();          /* off is not what a hotspot's end leaves half way */
	g_temp_was_off = !wpa_running();
	if (!wifi_up()) return false;
	if (wpa(out, sizeof out, "add_network", NULL, NULL, NULL) != 0) return false;
	/* the id is the last line, and there may be a status line above it */
	nl = strrchr(out, '\n');
	while (nl && (nl == out || nl[1] == '\0')) { *nl = '\0'; nl = strrchr(out, '\n'); }
	v = nl ? nl + 1 : out;
	if (*v < '0' || *v > '9') return false;
	snprintf(g_temp_id, sizeof g_temp_id, "%.15s", v);
	snprintf(quoted, sizeof quoted, "\"%s\"", ssid);
	if (!wpa_ok("set_network", g_temp_id, "ssid", quoted)) goto fail;
	if (psk && *psk) {
		snprintf(qpsk, sizeof qpsk, "\"%s\"", psk);
		if (!wpa_ok("set_network", g_temp_id, "psk", qpsk)) goto fail;
	} else if (!wpa_ok("set_network", g_temp_id, "key_mgmt", "NONE")) {
		goto fail;
	}
	/* That radio alone: a network block with a `bssid` associates only
	 * with it (wpa_supplicant.conf's own field), so two hosts under one
	 * name are each reachable */
	if (bssid && *bssid && !wpa_ok("set_network", g_temp_id, "bssid", bssid)) goto fail;
	/* select_network disables every other network in the running
	 * supplicant (not in its file, which is never saved here):
	 * wifi_join_temp_end enables them again */
	if (!wpa_ok("select_network", g_temp_id, NULL, NULL)) goto fail;
	g_temp_asked = wifi_now_ms();
	g_temp_heard = false;
	return true;

fail:
	wpa(out, sizeof out, "remove_network", g_temp_id, NULL, NULL);
	wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
	g_temp_id[0] = '\0';
	return false;
}

int wifi_join_temp_poll(char *ip, int n)
{
	const unsigned now = wifi_now_ms();
	const wifi_held *w;

	if (!g_temp_id[0]) return -1;
	if (g_temp_heard) {
		if (now - g_temp_asked < 500u) return 0;
		g_temp_asked = now;
		g_temp_heard = false;
	}
	/* To a question asked after the network was chosen: one from before it
	 * is of the network the handheld was on */
	if (!(w = wifi_look_since(g_temp_asked))) return 0;
	g_temp_heard = true;
	/* Joined, with the address its DHCP server gave: the system's client
	 * let the last network's go at the drop select_network made, and asked
	 * this one's at the join (wifi_status) */
	if (w->state != WIFI_CONNECTED || !w->ip[0] || !strncmp(w->ip, "169.254.", 8)) return 0;
	if (ip && n > 0) snprintf(ip, (size_t)n, "%s", w->ip);
	return 1;
}

void wifi_join_temp_end(void)
{
	char out[256];

	if (!g_temp_id[0]) return;
	wpa(out, sizeof out, "remove_network", g_temp_id, NULL, NULL);
	wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
	g_temp_id[0] = '\0';
	/* Not on the other handheld's network any more */
	wifi_heard(wifi_now_ms(), WIFI_CONNECTING, "", "");
	if (g_temp_was_off) {
		wifi_down();
		return;
	}
	/* Back to a saved network, as the supplicant picks one; the system's
	 * DHCP client asks it for a lease as it joins */
	wpa(out, sizeof out, "reassociate", NULL, NULL, NULL);
}

#else  /* host build: no radio, and the shelf still has to run */

bool wifi_up(void) { return false; }
void wifi_down(void) { }
long wifi_down_begin(void) { return -1; }
int wifi_scan(wifi_net *out, int max) { (void)out; (void)max; return -1; }
int wifi_known(wifi_net *out, int max) { (void)out; (void)max; return 0; }
bool wifi_scan_start(void) { return false; }
int wifi_scan_poll(void) { return -1; }
void wifi_scan_tend(void) { }
int wifi_scan_take(wifi_net *out, int max) { (void)out; (void)max; return 0; }
int wifi_scan_take_named(const char *prefix, wifi_net *out, int max)
{
	(void)prefix; (void)out; (void)max; return 0;
}
bool wifi_connect(const char *ssid, const char *psk)
{
	(void)ssid; (void)psk; return false;
}
wifi_state wifi_status(char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	if (ssid && ssid_cap) ssid[0] = '\0';
	if (ip && ip_cap) ip[0] = '\0';
	return WIFI_OFF;
}
int wifi_rejoining(void) { return 0; }
void wifi_rejoining_anew(void) { }
bool wifi_forget(const char *ssid) { (void)ssid; return false; }
bool wifi_remember(const char *ssid, const char *key_mgmt, const char *psk)
{
	(void)ssid; (void)key_mgmt; (void)psk; return false;
}
bool wifi_join_temp(const char *ssid, const char *bssid, const char *psk)
{
	(void)ssid; (void)bssid; (void)psk; return false;
}
int  wifi_join_temp_poll(char *ip, int n) { (void)ip; (void)n; return -1; }
void wifi_join_temp_end(void) { }

#endif
