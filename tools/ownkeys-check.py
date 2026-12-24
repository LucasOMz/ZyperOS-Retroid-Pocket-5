#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-ownkeys: the handheld's POWER, MENU, volume keys and joypad are its own, whatever is
plugged in (src/device/evown.h).

Each program's own search for its keys, cut out of its source as it stands and built over a
handheld with a keyboard, an Xbox pad and a Bluetooth pad on it (tools/ownkeys/world.h), all three
sending POWER and listed first, then listed last: the launcher's (pixel2.c, brick.c), Diatom's two
ports', portkeys's, zyhome's, and plastron's hwdog, powerkey, usbdrive and splash. Then
src/device/outdev.c whole: the plugged-in ones read, a plug, an unplug and a flush. No copy of any
of them lives here: a boundary that moved fails loudly."""
import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PKG = 'plastron/buildroot/package'

BITS = '''
#define BITS_PER_LONG   (8 * (int)sizeof(long))
#define NLONGS(max)     (((max) + BITS_PER_LONG) / BITS_PER_LONG)
#define BIT_IS_SET(a,b) (((a)[(b) / BITS_PER_LONG] >> ((b) % BITS_PER_LONG)) & 1UL)
#define HAS(b, c)       BIT_IS_SET(b, c)
#define SW_NLONGS       NLONGS(SW_MAX)
'''
OWN = '\tCHECK(!w_open[W_KBD] && !w_open[W_XBOX] && !w_open[W_BT], "a device from outside is kept open");\n'


def function(path, head):
    """A function of `path` whole, from its first line to the brace that closes it"""
    text = (ROOT / path).read_text()
    if text.count(head) != 1:
        sys.exit(f'check-ownkeys: {path} has {text.count(head)} of: {head}')
    at = text.index(head)
    end = text.index('\n}\n', at) + 3
    return f'#line {text[:at].count(chr(10)) + 1} "{path}"\n' + text[at:end]


def between(path, first, last):
    text = (ROOT / path).read_text()
    if text.count(first) != 1:
        sys.exit(f'check-ownkeys: {path} has {text.count(first)} of: {first}')
    at = text.index(first)
    return f'#line {text[:at].count(chr(10)) + 1} "{path}"\n' + text[at:text.index(last, at)]


CASES = {
    'the launcher, pixel2.c': (BITS + '''
#define RK_JACK 1
#define RK_FN_SW -1
static int fd_pad, pad_node, motor_node, fd_keys, fd_power, jack_fd, mute_fd;
static bool own_motor;
static void stick_probe(void) { }
static void plat_motor_found(bool on) { own_motor = on; }
''' + function('src/device/pixel2.c', 'static void input_scan(void)\n{'), '''
	fd_pad = pad_node = motor_node = fd_keys = fd_power = jack_fd = mute_fd = -1;
	input_scan();
	CHECK(fd_power == FD(W_POWER), "POWER");
	CHECK(fd_pad == FD(W_PAD) && pad_node == w_node(W_PAD), "the joypad");
	CHECK(fd_keys == FD(W_KEYS), "the volume keys");
	CHECK(jack_fd == FD(W_JACK), "the jack");
	CHECK(own_motor && motor_node == w_node(W_PAD), "the motor");
''' + OWN),
    'the launcher, brick.c': (BITS + '''
static int fd_pad, fd_keys, fd_power, jack_fd;
static bool plat_in_wants_axis(int code) { return code < 2; }
static void plat_in_axis(int c, int v, int a, int b, int f) { (void)c; (void)v; (void)a; (void)b; (void)f; }
''' + function('src/device/brick.c', 'static void input_scan(void)\n{'), '''
	fd_pad = fd_keys = fd_power = jack_fd = -1;
	input_scan();
	CHECK(fd_power == FD(W_POWER), "POWER");
	CHECK(fd_pad == FD(W_PAD), "the joypad");
	CHECK(fd_keys == FD(W_KEYS), "the volume keys");
	CHECK(jack_fd == FD(W_JACK), "the jack");
''' + OWN),
    "Diatom, port/pixel2.c": (BITS + '''
#define RK_JACK 1
static int g_pad_fd, g_keys_fd, g_jack_fd;
static char g_pad_path[32], g_motor_path[32];
''' + function('diatom/port/pixel2.c', 'static void input_scan(void)\n{'), '''
	char own[32];

	g_pad_fd = g_keys_fd = g_jack_fd = -1;
	g_pad_path[0] = g_motor_path[0] = 0;
	input_scan();
	snprintf(own, sizeof own, "/dev/input/event%d", w_node(W_PAD));
	CHECK(g_pad_fd == FD(W_PAD) && !strcmp(g_pad_path, own), "the joypad");
	CHECK(g_keys_fd == FD(W_KEYS), "the volume keys");
	CHECK(g_jack_fd == FD(W_JACK), "the jack");
	CHECK(!g_motor_path[0], "the motor is a plugged-in pad's");
''' + OWN),
    "Diatom, port/brick.c": (BITS + '''
static int g_pad_fd, g_keys_fd, g_jack_fd, g_axis_max;
''' + function('diatom/port/brick.c', 'static void input_scan(void)\n{'), '''
	g_pad_fd = g_keys_fd = g_jack_fd = -1;
	input_scan();
	CHECK(g_pad_fd == FD(W_PAD), "the joypad");
	CHECK(g_keys_fd == FD(W_KEYS), "the volume keys");
	CHECK(g_jack_fd == FD(W_JACK), "the jack");
''' + OWN),
    'portkeys': ('''
#define NLONGS(n)       (((n) + 8 * sizeof(long) - 1) / (8 * sizeof(long)))
#define HAS(b, c)       (((b)[(c) / (8 * sizeof(long))] >> ((c) % (8 * sizeof(long)))) & 1)
static struct pollfd fds[10];
static bool has_menu[8], has_vol[8], outside[8];
static int n, jack, powfd;
static char buzz_node[300];
static void scan(int menu_code, int bright_code)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	int clk_err = 0;

''' + between('tools/portkeys.c', '\tfor (int pass = 0; d && pass < 2;', '\tif (d) closedir(d);\n\tif (!n) return 1;') + '''
	(void)clk_err;
}
''', '''
	int i, menus = 0, vols = 0, own_vols = 0, others = 0;
	char own[32];

	n = 0;
	jack = powfd = -1;
	buzz_node[0] = 0;
	memset(has_menu, 0, sizeof has_menu);
	memset(has_vol, 0, sizeof has_vol);
	memset(outside, 0, sizeof outside);
	/* The Brick's MENU code, which every pad there is sends */
	scan(BTN_MODE, -1);
	snprintf(own, sizeof own, "/dev/input/event%d", w_node(W_PAD));
	CHECK(powfd == FD(W_POWER), "POWER");
	CHECK(jack == FD(W_JACK), "the jack");
	CHECK(!strcmp(buzz_node, own), "the motor");
	for (i = 0; i < n; i++) {
		if (has_menu[i]) { menus++; CHECK(fds[i].fd == FD(W_PAD), "MENU is a plugged-in pad's"); }
		if (has_vol[i]) { vols++; own_vols += fds[i].fd == FD(W_KEYS); }
		if (outside[i]) others++;
		CHECK(outside[i] == (fds[i].fd < FD(W_POWER)), "own and outside mixed up");
	}
	CHECK(menus == 1, "one MENU");
	/* A headset's and a keyboard's volume keys are the volume too */
	CHECK(own_vols == 1 && vols == 3, "the volume keys");
	CHECK(others == 3, "a key on a plugged-in pad is not somebody there");
'''),
    'zyhome': ('''
#include "device/pixel2_input.h"
#include "../../tools/zychord.h"
#define MAX_PADS  8
#define NLONGS(n) (((n) + 8 * sizeof(long) - 1) / (8 * sizeof(long)))
#define HAS(b, c) (((b)[(c) / (8 * sizeof(long))] >> ((c) % (8 * sizeof(long)))) & 1)
static const dev_input g_input = PIXEL2_INPUT;
static struct pollfd fds[MAX_PADS];
static int n;
static void scan(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	int i;

''' + between('tools/zyhome.c', '\twhile (d && (e = readdir(d)) && n < MAX_PADS) {', '\tif (d) closedir(d);\n\tif (!n) {') + '''
}
''', '''
	n = 0;
	scan();
	CHECK(n == 1 && fds[0].fd == FD(W_PAD), "MENU and START");
''' + OWN),
    'plastron, hwdog': ('static const char *g_input;\n' +
                        function(f'{PKG}/hwdog/src/hwdog.c', 'static int power_key_open(void)\n{'), '''
	CHECK(power_key_open() == FD(W_POWER), "POWER");
''' + OWN),
    'plastron, powerkey': ('#define BIT_IS_SET(array, bit) ((array)[(bit) / 8] & (1 << ((bit) % 8)))\n' +
                           function(f'{PKG}/powerkey/src/powerkey.c', 'static int open_power_key(void)\n{'), '''
	CHECK(open_power_key() == FD(W_POWER), "POWER");
''' + OWN),
    'plastron, usbdrive': (function(f'{PKG}/usbdrive/src/usbdrive.c', 'static int power_open(void)\n{') +
                           function(f'{PKG}/usbdrive/src/usbdrive.c', 'static int input_with(int code)\n{'), '''
	CHECK(power_open() == FD(W_POWER) && w_grab[W_POWER], "POWER");
	CHECK(!w_grab[W_KBD] && !w_grab[W_XBOX] && !w_grab[W_BT], "a device from outside held");
	CHECK(input_with(BTN_SOUTH) == FD(W_PAD), "the joypad");
	CHECK(input_with(KEY_VOLUMEUP) == FD(W_KEYS), "the volume keys");
''' + OWN),
    "plastron, splash's wait for POWER": ('''
static int polled, wrong;
static int w_poll(struct pollfd *p, nfds_t n, int ms)
{
	(void)ms;
	polled = (int)n;
	for (nfds_t i = 0; i < n; i++) {
		wrong += p[i].fd < FD(W_POWER);
		p[i].revents = POLLIN;
	}
	/* The keyboard's POWER first, the handheld's own at the second look */
	if (w_qn[W_KBD]) w_put(W_POWER, EV_KEY, KEY_POWER, 1);
	w_put(W_KBD, EV_KEY, KEY_POWER, 1);
	return 1;
}
#define poll w_poll
''' + function(f'{PKG}/splash/src/closedpic.h', 'static inline void closedpic_wait_power(void)\n{'), '''
	polled = wrong = 0;
	closedpic_wait_power();
	CHECK(polled == 1 && !wrong, "waits on a plugged-in one's POWER");
'''),
    'the plugged-in ones, outdev.c': ('''
#include "outpad.h"
#include "platform_stub.h"
static ssize_t w_plugs(void *to, size_t len)
{
	struct inotify_event *e = to;

	(void)len;
	if (!w_nmade) { errno = EAGAIN; return -1; }
	memset(e, 0, sizeof *e + 16);
	e->mask = IN_CREATE;
	e->len = 16;
	snprintf(e->name, 16, "event%d", w_made[--w_nmade]);
	return (ssize_t)(sizeof *e + 16);
}
#define PLUGS 1
#include "device/outdev.c"
''', '''
	in_state st;
	struct pollfd p[OUTDEV_FDS];
	int i;

	memset(&outdev, 0, sizeof outdev);
	outdev_started = outdev_held_alone = false;
	w_there[W_XBOX] = false;
	outdev_start();
	CHECK(w_opens == 1 && w_open[W_KBD], "a node that is not a USB device's was opened");
	CHECK(outdev_fds(p) == 2 && p[0].fd == W_WATCH && p[1].fd == FD(W_KBD), "what the shelf's rest wakes for");

	memset(&st, 0, sizeof st);
	w_put(W_KBD, EV_KEY, KEY_POWER, 1);
	w_put(W_KBD, EV_KEY, 25, 1);                   /* P, desk mode's POWER */
	w_put(W_KBD, EV_KEY, 45, 1);                   /* X */
	outdev_poll(&st);
	CHECK(st.held[IN_ACCEPT] && st.edges == 1, "a keyboard's X is A, its POWER and P nothing");

	/* An Xbox pad plugged in: seen by the watch, twice, taken once */
	w_there[W_XBOX] = true;
	w_made[w_nmade++] = w_node(W_XBOX);
	w_made[w_nmade++] = w_node(W_XBOX);
	outdev_poll(&st);
	CHECK(outdev_fds(p) == 3 && w_opens == 2, "a plug");
	w_put(W_XBOX, EV_KEY, KEY_POWER, 1);
	w_put(W_XBOX, EV_KEY, BTN_SOUTH, 1);
	w_put(W_XBOX, EV_ABS, 0x10, -1);
	w_put(W_XBOX, EV_SYN, SYN_REPORT, 0);
	outdev_poll(&st);
	CHECK(st.held[IN_ACCEPT] && st.held[IN_LEFT] && st.edges == 2, "the pad beside the keyboard");
	w_put(W_KBD, EV_KEY, 45, 0);
	outdev_poll(&st);
	CHECK(st.held[IN_ACCEPT], "A let go on the keyboard, still held on the pad");

	/* Pulled out with buttons held */
	w_there[W_XBOX] = false;
	outdev_poll(&st);
	for (i = 0; i < IN_COUNT; i++) CHECK(!st.held[i], "button %d held by a pad that is gone", i);
	CHECK(!w_open[W_XBOX] && outdev_fds(p) == 2, "an unplug");

	/* A flush: nothing said, nothing held, and the let-go after it nothing */
	w_put(W_KBD, EV_KEY, 45, 1);
	i = st.edges;
	outdev_flush();
	w_put(W_KBD, EV_KEY, 45, 0);
	outdev_poll(&st);
	CHECK(st.edges == i && !st.held[IN_ACCEPT], "a press a flush threw away");

	/* Over a stopped port: held alone, one plugged in meanwhile too */
	outdev_alone();
	w_there[W_XBOX] = true;
	w_made[w_nmade++] = w_node(W_XBOX);
	outdev_poll(&st);
	CHECK(w_grab[W_KBD] && w_grab[W_XBOX] && !w_grab[W_BT] && !w_grab[W_PAD], "held for the menu over a port");
'''),
}

STUB = '''
/* What outdev.c takes from the launcher: in_state's `held`, and sysfs's bus */
#include <sys/inotify.h>
typedef struct { bool held[IN_COUNT]; int edges; } in_state;
static void plat_in_out(in_state *st, in_button b, bool down) { st->held[b] = down; st->edges++; }
static int inotify_init1(int f) { (void)f; return W_WATCH; }
static int inotify_add_watch(int fd, const char *p, uint32_t m) { (void)fd; (void)p; (void)m; return 1; }
static FILE *w_fopen(const char *path, const char *mode)
{
	static char text[16];
	int n;

	(void)mode;
	if (sscanf(path, "/sys/class/input/event%d/device/id/bustype", &n) != 1 || n >= W_COUNT || !w_there[w_at[n]]) return NULL;
	snprintf(text, sizeof text, "%04x\\n", w_devs[w_at[n]].bus);
	return fmemopen(text, strlen(text), "r");
}
#define fopen(p, m) w_fopen(p, m)
'''

failed = 0
with tempfile.TemporaryDirectory(prefix='ownkeys-') as tmp:
    (Path(tmp) / 'platform_stub.h').write_text(STUB)
    for k, (name, (code, body)) in enumerate(CASES.items()):
        c = Path(tmp) / f'case{k}.c'
        exe = Path(tmp) / f'case{k}'
        # evown.h first, its sys/ioctl.h read before world.h's own ioctl
        c.write_text('#include "world.h"\n#undef ioctl\n#include <sys/ioctl.h>\n'
                     '#define ioctl(...) w_ioctl(__VA_ARGS__)\n#include "device/evown.h"\n' + code +
                     ('' if '#define PLUGS' in code else
                      'static ssize_t w_plugs(void *to, size_t len) { (void)to; (void)len; return -1; }\n') +
                     f'\nstatic void run(void)\n{{\n{body}}}\n'
                     'int main(void)\n{\n\tw_set(1);\n\trun();\n\tw_set(0);\n\trun();\n\treturn fails != 0;\n}\n')
        cmd = shlex.split(os.environ.get('CC', 'cc')) + [
            '-std=gnu11', '-D_GNU_SOURCE', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
            '-Wno-unused-variable', '-Wno-unused-but-set-variable', '-Wno-misleading-indentation',
            '-I' + str(ROOT / 'tools/ownkeys'), '-I' + tmp, '-I' + str(ROOT / 'src'), str(c)]
        if '#define PLUGS' in code:
            cmd += [str(ROOT / 'src/outpad.c'), str(ROOT / 'src/stickpad.c')]
        subprocess.run(cmd + ['-o', str(exe)], check=True)
        r = subprocess.run([str(exe)], capture_output=True, text=True, timeout=20)
        if r.returncode:
            failed += 1
            print(f'  FAIL {name}\n{r.stdout}{r.stderr}', end='')
        else:
            print(f'  ok   {name}')
if failed:
    sys.exit(f'check-ownkeys: {failed} of {len(CASES)} take a plugged-in device for the handheld\'s own')
print(f'check-ownkeys: PASS, {len(CASES)} searches with a keyboard and two pads listed first, and last')
