/* SPDX-License-Identifier: GPL-3.0-only */
/* The Wi-Fi as Steam asks for it. Its interface shows no sign-in code and
 * says there is no network until NetworkManager lists a device that is
 * connected (the client's steamclient.so reads it through libnm; its pages'
 * hasNetworkConnection is "any device connected"). ZyperOS joins its networks
 * with wpa_supplicant and has no NetworkManager, and one in here would take
 * wlan0 from it. So this answers on the bus by NetworkManager's name with what
 * wlan0 is now: wpa_supplicant's own word for the network and its signal, the
 * kernel's for the address. It only tells: networks are chosen in ZyperOS, and
 * a call that would change one gets the bus's "no such method".
 *
 * The objects and their properties: NetworkManager's D-Bus reference,
 * https://networkmanager.dev/docs/api/latest/spec.html
 *
 *   steam-net WPA_SOCKET RESOLV_CONF
 *
 * wlan0's control socket of wpa_supplicant, and ZyperOS's resolv.conf, which
 * is kept the same in here.
 *
 * It says "ready" once it is on the bus. */
#include <arpa/inet.h>
#include <gio/gio.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define IFACE   "wlan0"
#define NM      "org.freedesktop.NetworkManager"
#define P       "/org/freedesktop/NetworkManager"
#define P_SET   P "/Settings"
#define P_DEV   P "/Devices/1"
#define P_AP    P "/AccessPoint/1"
#define P_AC    P "/ActiveConnection/1"
#define P_IP4   P "/IP4Config/1"
#define P_DHCP  P "/DHCP4Config/1"
#define P_CONN  P_SET "/1"
#define UUID    "7a797065-726f-4573-8000-776c616e3000"   /* ZyperOS's one network */
#define LOOK_S  3

/* ---- what wlan0 is ---- */

typedef struct {
	bool on, up;            /* the supplicant answers; joined, with an address */
	unsigned char ssid[32];
	size_t ssid_n;
	char bssid[32], mac[32], keys[64], ip[INET_ADDRSTRLEN], gw[INET_ADDRSTRLEN];
	guint freq, prefix, strength;
} net;
static net now;
static const char *wpa_path, *names_path;

/* One question to wpa_supplicant, its answer in `out`. Bound to an address the
 * kernel picks, with no file, as the two sides see different folders */
static bool wpa_ask(const char *cmd, char *out, size_t cap)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	struct timeval t = { .tv_sec = 1 };
	int s = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	ssize_t n = -1;

	if (s < 0) return false;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
	if (bind(s, (struct sockaddr *)&a, sizeof a.sun_family) == 0) {
		g_strlcpy(a.sun_path, wpa_path, sizeof a.sun_path);
		if (connect(s, (struct sockaddr *)&a, sizeof a) == 0 && send(s, cmd, strlen(cmd), 0) > 0)
			n = recv(s, out, cap - 1, 0);
	}
	close(s);
	out[n > 0 ? n : 0] = '\0';
	return n > 0;
}

/* `key=`'s value in lines of text */
static bool value(const char *text, const char *key, char *out, size_t cap)
{
	const size_t k = strlen(key);

	out[0] = '\0';
	for (const char *p = text; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
		if (!strncmp(p, key, k) && p[k] == '=') {
			g_strlcpy(out, p + k + 1, MIN(cap, strcspn(p + k + 1, "\n") + 1));
			return true;
		}
	return false;
}

/* An SSID as wpa_supplicant writes it (printf_encode, src/utils/common.c) */
static size_t ssid_read(const char *s, unsigned char *out, size_t cap)
{
	size_t n = 0;

	while (*s && n < cap) {
		if (*s != '\\' || !s[1]) { out[n++] = (unsigned char)*s++; continue; }
		s++;
		if (*s == 'x' && g_ascii_isxdigit(s[1]) && g_ascii_isxdigit(s[2])) {
			out[n++] = (unsigned char)(g_ascii_xdigit_value(s[1]) << 4 | g_ascii_xdigit_value(s[2]));
			s += 3;
			continue;
		}
		out[n++] = *s == 'n' ? '\n' : *s == 'r' ? '\r' : *s == 't' ? '\t' : *s == 'e' ? 27 : (unsigned char)*s;
		s++;
	}
	return n;
}

static void address(net *w)
{
	struct ifaddrs *all, *i;
	char line[256], dev[IFNAMSIZ];
	unsigned dst, gw;
	FILE *f;

	if (getifaddrs(&all) == 0) {
		for (i = all; i; i = i->ifa_next)
			if (i->ifa_addr && i->ifa_netmask && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, IFACE)) {
				inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, w->ip, sizeof w->ip);
				w->prefix = (guint)__builtin_popcount(((struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr);
				break;
			}
		freeifaddrs(all);
	}
	if ((f = fopen("/proc/net/route", "r"))) {
		while (fgets(line, sizeof line, f))
			if (sscanf(line, "%15s %x %x", dev, &dst, &gw) == 3 && !strcmp(dev, IFACE) && !dst && gw) {
				inet_ntop(AF_INET, &gw, w->gw, sizeof w->gw);
				break;
			}
		fclose(f);
	}
}

/* The name servers, for every program in here: ZyperOS writes them anew at
 * each join (its udhcpc script), into a file of its own. The one here was
 * copied once as Steam started, so a join after that gave an address and no
 * names. Written in place: true with a server in it */
static bool names(void)
{
	g_autofree char *new = NULL, *old = NULL;
	FILE *f;

	if (!g_file_get_contents(names_path, &new, NULL, NULL)) return false;
	if ((!g_file_get_contents("/etc/resolv.conf", &old, NULL, NULL) || strcmp(old, new)) &&
	    (f = fopen("/etc/resolv.conf", "w"))) {
		fputs(new, f);
		fclose(f);
		fprintf(stderr, "steam-net: the name servers changed\n");
	}
	return g_str_has_prefix(new, "nameserver") || strstr(new, "\nnameserver");
}

static net look(void)
{
	char text[4096], v[256];
	net w = { 0 };

	if (!(w.on = wpa_ask("STATUS", text, sizeof text))) return w;
	value(text, "address", w.mac, sizeof w.mac);
	if (!value(text, "wpa_state", v, sizeof v) || strcmp(v, "COMPLETED")) return w;
	value(text, "bssid", w.bssid, sizeof w.bssid);
	value(text, "key_mgmt", w.keys, sizeof w.keys);
	if (value(text, "ssid", v, sizeof v)) w.ssid_n = ssid_read(v, w.ssid, sizeof w.ssid);
	if (value(text, "freq", v, sizeof v)) w.freq = (guint)g_ascii_strtoull(v, NULL, 10);
	/* NetworkManager's percent of a signal: -40 dBm is 100, -100 is 0
	 * (nm_wifi_utils_level_to_quality) */
	if (wpa_ask("SIGNAL_POLL", text, sizeof text) && value(text, "RSSI", v, sizeof v))
		w.strength = (guint)(100 - (CLAMP(-(int)g_ascii_strtoll(v, NULL, 10), 40, 100) - 40) * 100 / 60);
	address(&w);
	/* The client tries the internet as soon as it hears of a network, so not
	 * before a name can be looked up */
	w.up = names() && w.ip[0];
	return w;
}

/* ---- the objects ---- */

#define ADD(n, ...) g_variant_builder_add(&b, "{sv}", n, g_variant_new(__VA_ARGS__))
#define ADDV(n, v)  g_variant_builder_add(&b, "{sv}", n, v)

static GVariant *paths(const char *one)
{
	return g_variant_new_objv(&one, one ? 1 : 0);
}

static GVariant *ssid_of(const net *w)
{
	return g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, w->ssid, w->ssid_n, 1);
}

static GVariant *manager(const net *w)
{
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADDV("Devices", paths(P_DEV));
	ADDV("AllDevices", paths(P_DEV));
	ADDV("Checkpoints", paths(NULL));
	ADD("NetworkingEnabled", "b", TRUE);
	ADD("WirelessEnabled", "b", w->on);
	ADD("WirelessHardwareEnabled", "b", TRUE);
	ADD("RadioFlags", "u", 1);                       /* there is a Wi-Fi radio */
	ADDV("ActiveConnections", paths(w->up ? P_AC : NULL));
	ADD("PrimaryConnection", "o", w->up ? P_AC : "/");
	ADD("PrimaryConnectionType", "s", w->up ? "802-11-wireless" : "");
	ADD("ActivatingConnection", "o", "/");
	ADD("Startup", "b", FALSE);
	ADD("Version", "s", "1.46.0");
	ADD("State", "u", w->up ? 70 : 20);              /* connected, global; not */
	ADD("Connectivity", "u", w->up ? 4 : 1);         /* full; none */
	ADD("ConnectivityCheckAvailable", "b", FALSE);
	ADD("ConnectivityCheckEnabled", "b", FALSE);
	return g_variant_builder_end(&b);
}

static GVariant *settings(const net *w)
{
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADDV("Connections", paths(w->up ? P_CONN : NULL));
	ADD("Hostname", "s", "zyperos");
	ADD("CanModify", "b", FALSE);
	return g_variant_builder_end(&b);
}

static GVariant *device(const net *w)
{
	const guint state = w->up ? 100 : w->on ? 30 : 20;   /* activated, disconnected, unavailable */
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADD("Udi", "s", "/sys/class/net/" IFACE);
	ADD("Interface", "s", IFACE);
	ADD("IpInterface", "s", w->up ? IFACE : "");
	ADD("Driver", "s", "");
	ADD("Capabilities", "u", 1);
	ADD("State", "u", state);
	ADD("StateReason", "(uu)", state, 0);
	ADD("ActiveConnection", "o", w->up ? P_AC : "/");
	ADD("Ip4Config", "o", w->up ? P_IP4 : "/");
	ADD("Dhcp4Config", "o", w->up ? P_DHCP : "/");
	ADD("Ip6Config", "o", "/");
	ADD("Dhcp6Config", "o", "/");
	ADD("Managed", "b", TRUE);
	ADD("Autoconnect", "b", TRUE);
	ADD("DeviceType", "u", 2);                       /* Wi-Fi */
	ADDV("AvailableConnections", paths(w->up ? P_CONN : NULL));
	ADD("Real", "b", TRUE);
	ADD("HwAddress", "s", w->mac);
	return g_variant_builder_end(&b);
}

static GVariant *wireless(const net *w)
{
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADD("HwAddress", "s", w->mac);
	ADD("PermHwAddress", "s", w->mac);
	ADD("Mode", "u", 2);                             /* a client */
	ADD("Bitrate", "u", 0);
	ADDV("AccessPoints", paths(w->up ? P_AP : NULL));
	ADD("ActiveAccessPoint", "o", w->up ? P_AP : "/");
	/* TKIP, CCMP, WPA, RSN, and both bands */
	ADD("WirelessCapabilities", "u", 0x4 | 0x8 | 0x10 | 0x20 | 0x100 | 0x200 | 0x400);
	return g_variant_builder_end(&b);
}

/* wpa_supplicant's key_mgmt as NM80211ApSecurityFlags: CCMP and the key's kind */
static guint security(const net *w)
{
	if (strstr(w->keys, "SAE")) return 0x8 | 0x80 | 0x400;
	if (strstr(w->keys, "PSK")) return 0x8 | 0x80 | 0x100;
	if (strstr(w->keys, "EAP") || strstr(w->keys, "802.1X")) return 0x8 | 0x80 | 0x200;
	return 0;
}

static GVariant *point(const net *w)
{
	const guint sec = security(w);
	const bool old = g_str_has_prefix(w->keys, "WPA-");
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADD("Flags", "u", sec ? 1 : 0);
	ADD("WpaFlags", "u", old ? sec : 0);
	ADD("RsnFlags", "u", old ? 0 : sec);
	ADDV("Ssid", ssid_of(w));
	ADD("Frequency", "u", w->freq);
	ADD("HwAddress", "s", w->bssid);
	ADD("Mode", "u", 2);
	ADD("MaxBitrate", "u", 0);
	ADD("Strength", "y", (guchar)w->strength);
	ADD("LastSeen", "i", 1);
	return g_variant_builder_end(&b);
}

static char *ssid_text(const net *w)
{
	return g_utf8_make_valid((const char *)w->ssid, (gssize)w->ssid_n);
}

static GVariant *active(const net *w)
{
	g_autofree char *name = ssid_text(w);
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADD("Connection", "o", P_CONN);
	ADD("SpecificObject", "o", P_AP);
	ADD("Id", "s", name);
	ADD("Uuid", "s", UUID);
	ADD("Type", "s", "802-11-wireless");
	ADDV("Devices", paths(P_DEV));
	ADD("State", "u", 2);                            /* activated */
	ADD("StateFlags", "u", 0);
	ADD("Default", "b", w->gw[0] != 0);
	ADD("Default6", "b", FALSE);
	ADD("Ip4Config", "o", P_IP4);
	ADD("Dhcp4Config", "o", P_DHCP);
	ADD("Ip6Config", "o", "/");
	ADD("Dhcp6Config", "o", "/");
	ADD("Vpn", "b", FALSE);
	return g_variant_builder_end(&b);
}

static GVariant *ip4(const net *w)
{
	GVariantBuilder b, a, n;
	char line[256], dns[INET_ADDRSTRLEN];
	FILE *f = fopen("/etc/resolv.conf", "r");

	g_variant_builder_init(&a, G_VARIANT_TYPE("aa{sv}"));
	g_variant_builder_add_parsed(&a, "{'address': <%s>, 'prefix': <%u>}", w->ip, w->prefix);
	g_variant_builder_init(&n, G_VARIANT_TYPE("aa{sv}"));
	while (f && fgets(line, sizeof line, f))
		if (sscanf(line, "nameserver %15[0-9.]", dns) == 1)
			g_variant_builder_add_parsed(&n, "{'address': <%s>}", dns);
	if (f) fclose(f);
	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADD("AddressData", "aa{sv}", &a);
	ADD("Gateway", "s", w->gw);
	ADDV("RouteData", g_variant_new_array(G_VARIANT_TYPE_VARDICT, NULL, 0));
	ADD("NameserverData", "aa{sv}", &n);
	return g_variant_builder_end(&b);
}

static GVariant *dhcp(const net *w)
{
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	g_variant_builder_add(&b, "{sv}", "Options",
	                      g_variant_new_parsed("{'ip_address': <%s>, 'routers': <%s>}", w->ip, w->gw));
	return g_variant_builder_end(&b);
}

static GVariant *connection(const net *w)
{
	GVariantBuilder b;

	(void)w;
	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	ADD("Unsaved", "b", FALSE);
	ADD("Flags", "u", 0);
	ADD("Filename", "s", "");
	return g_variant_builder_end(&b);
}

static const struct {
	const char *path, *iface;
	GVariant *(*props)(const net *);
	bool joined;            /* there only while wlan0 has a network */
	const char *methods;
} OBJ[] = {
	{ P, NM, manager, false,
	  "<method name='GetDevices'><arg type='ao' direction='out'/></method>"
	  "<method name='GetAllDevices'><arg type='ao' direction='out'/></method>"
	  "<method name='GetPermissions'><arg type='a{ss}' direction='out'/></method>"
	  "<method name='CheckConnectivity'><arg type='u' direction='out'/></method>"
	  "<method name='state'><arg type='u' direction='out'/></method>" },
	{ P_SET, NM ".Settings", settings, false,
	  "<method name='ListConnections'><arg type='ao' direction='out'/></method>" },
	{ P_DEV, NM ".Device", device, false,
	  "<signal name='StateChanged'><arg type='u'/><arg type='u'/><arg type='u'/></signal>" },
	{ P_DEV, NM ".Device.Wireless", wireless, false,
	  "<method name='RequestScan'><arg type='a{sv}' direction='in'/></method>"
	  "<method name='GetAccessPoints'><arg type='ao' direction='out'/></method>"
	  "<method name='GetAllAccessPoints'><arg type='ao' direction='out'/></method>" },
	{ P_AP, NM ".AccessPoint", point, true, "" },
	{ P_IP4, NM ".IP4Config", ip4, true, "" },
	{ P_DHCP, NM ".DHCP4Config", dhcp, true, "" },
	{ P_CONN, NM ".Settings.Connection", connection, true,
	  "<method name='GetSettings'><arg type='a{sa{sv}}' direction='out'/></method>"
	  "<method name='GetSecrets'><arg type='s' direction='in'/><arg type='a{sa{sv}}' direction='out'/></method>" },
	{ P_AC, NM ".Connection.Active", active, true, "" },
};

/* The network as a connection's settings; never its password */
static GVariant *settings_of(const net *w)
{
	g_autofree char *name = ssid_text(w);
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE("a{sa{sv}}"));
	g_variant_builder_add_parsed(&b, "{'connection', {'id': <%s>, 'uuid': <%s>, 'type': <'802-11-wireless'>}}", name, UUID);
	g_variant_builder_add_parsed(&b, "{'802-11-wireless', {'ssid': <%@ay>, 'mode': <'infrastructure'>}}", ssid_of(w));
	if (security(w))
		g_variant_builder_add_parsed(&b, "{'802-11-wireless-security', {'key-mgmt': <%s>}}",
		                             strstr(w->keys, "SAE") ? "sae" : strstr(w->keys, "PSK") ? "wpa-psk" : "wpa-eap");
	g_variant_builder_add_parsed(&b, "{'ipv4', {'method': <'auto'>}}");
	g_variant_builder_add_parsed(&b, "{'ipv6', {'method': <'ignore'>}}");
	return g_variant_builder_end(&b);
}

/* Every interface of `path` with its properties, a{sa{sv}} */
static GVariant *object(const char *path)
{
	GVariantBuilder b;

	g_variant_builder_init(&b, G_VARIANT_TYPE("a{sa{sv}}"));
	for (size_t i = 0; i < G_N_ELEMENTS(OBJ); i++)
		if (!strcmp(OBJ[i].path, path)) g_variant_builder_add(&b, "{s@a{sv}}", OBJ[i].iface, OBJ[i].props(&now));
	return g_variant_builder_end(&b);
}

static bool first_of(size_t i) { return !i || strcmp(OBJ[i].path, OBJ[i - 1].path); }

static void call(GDBusConnection *c, const char *who, const char *path, const char *iface, const char *m,
                 GVariant *args, GDBusMethodInvocation *inv, gpointer u)
{
	GVariant *r = NULL;

	(void)c; (void)who; (void)path; (void)iface; (void)args; (void)u;
	if (!strcmp(m, "GetManagedObjects")) {
		GVariantBuilder b;

		g_variant_builder_init(&b, G_VARIANT_TYPE("a{oa{sa{sv}}}"));
		for (size_t i = 0; i < G_N_ELEMENTS(OBJ); i++)
			if (first_of(i) && (now.up || !OBJ[i].joined))
				g_variant_builder_add(&b, "{o@a{sa{sv}}}", OBJ[i].path, object(OBJ[i].path));
		r = g_variant_new("(a{oa{sa{sv}}})", &b);
	} else if (g_str_has_suffix(m, "Devices")) r = g_variant_new("(@ao)", paths(P_DEV));
	else if (g_str_has_suffix(m, "AccessPoints")) r = g_variant_new("(@ao)", paths(now.up ? P_AP : NULL));
	else if (!strcmp(m, "ListConnections")) r = g_variant_new("(@ao)", paths(now.up ? P_CONN : NULL));
	else if (!strcmp(m, "GetPermissions")) r = g_variant_new_parsed("(@a{ss} {},)");
	else if (!strcmp(m, "CheckConnectivity")) r = g_variant_new("(u)", now.up ? 4 : 1);
	else if (!strcmp(m, "state")) r = g_variant_new("(u)", now.up ? 70 : 20);
	else if (!strcmp(m, "GetSettings")) r = g_variant_new("(@a{sa{sv}})", settings_of(&now));
	else if (!strcmp(m, "GetSecrets")) r = g_variant_new_parsed("(@a{sa{sv}} {},)");
	g_dbus_method_invocation_return_value(inv, r);
}

static GVariant *get(GDBusConnection *c, const char *who, const char *path, const char *iface, const char *prop,
                     GError **e, gpointer u)
{
	g_autoptr(GVariant) all = g_variant_ref_sink(OBJ[GPOINTER_TO_SIZE(u)].props(&now));
	GVariant *v = g_variant_lookup_value(all, prop, NULL);

	(void)c; (void)who; (void)path; (void)iface;
	if (!v) g_set_error(e, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY, "%s", prop);
	return v;
}

/* ---- a change, told ---- */

static void emit(GDBusConnection *c, const char *path, const char *iface, const char *name, GVariant *args)
{
	g_autoptr(GError) e = NULL;

	if (!g_dbus_connection_emit_signal(c, NULL, path, iface, name, args, &e)) fprintf(stderr, "steam-net: %s\n", e->message);
}

static void changed(GDBusConnection *c, size_t i, const net *was)
{
	g_autoptr(GVariant) a = g_variant_ref_sink(OBJ[i].props(was)), b = g_variant_ref_sink(OBJ[i].props(&now));
	GVariantBuilder d;
	GVariantIter it;
	const char *k;
	GVariant *v;
	bool any = false;

	g_variant_builder_init(&d, G_VARIANT_TYPE_VARDICT);
	g_variant_iter_init(&it, b);
	while (g_variant_iter_loop(&it, "{&sv}", &k, &v)) {
		g_autoptr(GVariant) o = g_variant_lookup_value(a, k, NULL);

		if (o && g_variant_equal(o, v)) continue;
		g_variant_builder_add(&d, "{sv}", k, v);
		any = true;
	}
	if (any)
		emit(c, OBJ[i].path, "org.freedesktop.DBus.Properties", "PropertiesChanged",
		     g_variant_new("(sa{sv}@as)", OBJ[i].iface, &d, g_variant_new_strv(NULL, 0)));
	else
		g_variant_builder_clear(&d);
}

static void say(void)
{
	/* No name of the network: the log is sent to people */
	g_autoptr(GDateTime) t = g_date_time_new_now_local();
	g_autofree char *at = g_date_time_format(t, "%T");

	fprintf(stderr, "steam-net: %s Wi-Fi %s\n", at, now.up ? "connected" : now.on ? now.ip[0] ? "joined, no name servers" : "on, no network" : "off");
}

static gboolean tick(gpointer u)
{
	GDBusConnection *c = u;
	const net was = now;

	now = look();
	/* What a join brings is there before anything points to it, and goes after */
	for (size_t i = 0; now.up && !was.up && i < G_N_ELEMENTS(OBJ); i++)
		if (OBJ[i].joined && first_of(i))
			emit(c, "/org/freedesktop", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded",
			     g_variant_new("(o@a{sa{sv}})", OBJ[i].path, object(OBJ[i].path)));
	for (size_t i = 0; i < G_N_ELEMENTS(OBJ); i++)
		if (!OBJ[i].joined || (now.up && was.up)) changed(c, i, &was);
	if (now.up != was.up)
		emit(c, P_DEV, NM ".Device", "StateChanged",
		     g_variant_new("(uuu)", now.up ? 100 : now.on ? 30 : 20, was.up ? 100 : was.on ? 30 : 20, 0));
	for (size_t i = 0; !now.up && was.up && i < G_N_ELEMENTS(OBJ); i++)
		if (OBJ[i].joined && first_of(i)) {
			const char *iface = OBJ[i].iface;

			emit(c, "/org/freedesktop", "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved",
			     g_variant_new("(o@as)", OBJ[i].path, g_variant_new_strv(&iface, 1)));
		}
	if (now.up != was.up || now.on != was.on) say();
	return G_SOURCE_CONTINUE;
}

/* ---- on the bus ---- */

static void put(GDBusConnection *c, const char *path, const char *xml, gpointer u)
{
	static const GDBusInterfaceVTable T = { .method_call = call, .get_property = get };
	g_autoptr(GError) e = NULL;
	g_autoptr(GDBusNodeInfo) n = g_dbus_node_info_new_for_xml(xml, &e);

	if (!n || !g_dbus_connection_register_object(c, path, n->interfaces[0], &T, u, NULL, &e))
		g_error("steam-net: %s: %s", path, e->message);
}

/* The client asks once as it starts: steam-session waits for this line */
static void had(GDBusConnection *c, const char *name, gpointer u)
{
	(void)c; (void)name; (void)u;
	puts("ready");
	fclose(stdout);
}

static void lost(GDBusConnection *c, const char *name, gpointer u)
{
	(void)c; (void)u;
	fprintf(stderr, "steam-net: %s is not to be had on the bus\n", name);
	exit(1);
}

int main(int argc, char **argv)
{
	g_autoptr(GError) e = NULL;
	GDBusConnection *c;

	if (argc != 3) return 2;
	wpa_path = argv[1];
	names_path = argv[2];
	now = look();
	say();
	if (!(c = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &e))) {
		fprintf(stderr, "steam-net: %s\n", e->message);
		return 1;
	}
	put(c, "/org/freedesktop",
	    "<node><interface name='org.freedesktop.DBus.ObjectManager'>"
	    "<method name='GetManagedObjects'><arg type='a{oa{sa{sv}}}' direction='out'/></method>"
	    "<signal name='InterfacesAdded'><arg type='o'/><arg type='a{sa{sv}}'/></signal>"
	    "<signal name='InterfacesRemoved'><arg type='o'/><arg type='as'/></signal>"
	    "</interface></node>", NULL);
	for (size_t i = 0; i < G_N_ELEMENTS(OBJ); i++) {
		g_autoptr(GString) x = g_string_new(NULL);
		g_autoptr(GVariant) p = g_variant_ref_sink(OBJ[i].props(&now));
		GVariantIter it;
		const char *k;
		GVariant *v;

		g_string_printf(x, "<node><interface name='%s'>%s", OBJ[i].iface, OBJ[i].methods);
		g_variant_iter_init(&it, p);
		while (g_variant_iter_loop(&it, "{&sv}", &k, &v))
			g_string_append_printf(x, "<property name='%s' type='%s' access='read'/>", k, g_variant_get_type_string(v));
		g_string_append(x, "</interface></node>");
		put(c, OBJ[i].path, x->str, GSIZE_TO_POINTER(i));
	}
	g_bus_own_name_on_connection(c, NM, G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE, had, lost, NULL, NULL);
	g_timeout_add_seconds(LOOK_S, tick, c);
	g_main_loop_run(g_main_loop_new(NULL, FALSE));
	return 0;
}
