/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * check-jackswitch: plastron's jackswitch whole (package/jackswitch/src), its
 * main run over a handheld's input devices (tools/ownkeys/world.h) and a
 * sound card (tools/jackswitch/alsa/asoundlib.h), as init runs it: started
 * again when it ends. What is held is where the sound goes: the speaker off
 * with headphones in the codec's own jack and on without, whatever another
 * jack says, and so again after events that were lost, a switch that could
 * not be read and a card that refused a change. No device and no ALSA.
 */
#include "ownkeys/world.h"

/* evown.h and jackswitch.c get this world's calls, after the real header */
#undef ioctl
#include <sys/ioctl.h>
#define ioctl(...) w_ioctl(__VA_ARGS__)

/* A plug moves as its event is read: the switch reads as it was until then */
static ssize_t w_plugs(void *to, size_t len) { (void)to; (void)len; return -1; }
static ssize_t c_read(int fd, void *to, size_t len)
{
	const int dev = fd - W_FD;

	if (dev >= 0 && dev < W_COUNT && w_qn[dev] &&
	    (w_q[dev][0].type == EV_SW || w_q[dev][0].code == SYN_DROPPED))
		w_plug[dev] = w_q[dev][0].value;
	return w_read(fd, to, len);
}
#undef read
#define read(f, t, n) c_read(f, t, n)

static bool proven;
static int  slept;
static int c_access(const char *path, int mode)
{
	(void)mode;
	return proven && !strcmp(path, "/proc/device-tree/zyperos,jack-proven") ? 0 : -1;
}
static unsigned c_sleep(unsigned s) { slept += (int)s; return 0; }
#define access(p, m) c_access(p, m)
#define sleep(s)     c_sleep(s)
#define main         jackswitch
#include "../plastron/buildroot/package/jackswitch/src/jackswitch.c"
#undef main

/* The RG35XX SP's card, the Pixel 2's, and one whose speaker hangs on the
 * headphone output (an R36S clone's) */
enum { SP, PX2, CLONE };
static int value(const char *name) { return c_find(name)->value; }
static bool on_speaker(int card)
{
	if (card == SP) return value("Speaker Switch") == 1;
	if (card == PX2) return !strcmp(c_find("Playback Mux")->items[value("Playback Mux")], "SPK");
	return value("Internal Speakers Switch") == 1;
}

/* A start of the handheld: the listing's order, and the card as the kernel
 * makes it, the speaker on */
static void boot(int card, int first)
{
	const c_ctl mux = { "Playback Mux", 1, { "HP", "SPK", NULL } };

	w_set(first);
	memset(c_ctls, 0, sizeof c_ctls);
	if (card == SP) c_ctls[0] = (c_ctl){ "Speaker Switch", 1, { NULL } };
	else            c_ctls[0] = mux;
	if (card == CLONE) c_ctls[1] = (c_ctl){ "Internal Speakers Switch", 1, { NULL } };
	c_writes_left = -1;
	c_opens = c_writes = slept = 0;
	proven = true;
}

/* A plug goes in the codec's jack, or out */
static void plug(bool in)
{
	w_put(W_JACK, EV_SW, SW_HEADPHONE_INSERT, in);
	w_put(W_JACK, EV_SYN, SYN_REPORT, 0);
}

/* The other two jacks, a headset in each */
static void others(void)
{
	w_there[W_PSJACK] = w_there[W_CARDJACK] = w_plug[W_PSJACK] = w_plug[W_CARDJACK] = true;
}

static void cases(int card, int first)
{
	const char *const name[] = { "the SP's card", "the Pixel 2's card", "a clone's card" };

#define SAYS(cond, what) CHECK(cond, "%s, others listed %s: %s", name[card], first ? "first" : "last", what)
	boot(card, first);
	jackswitch();
	SAYS(on_speaker(card) && !slept, "the speaker plays with no plug at the start");
	boot(card, first);
	plug(true);
	jackswitch();
	SAYS(!on_speaker(card), "the speaker is off when a plug goes in");
	boot(card, first);
	plug(true);
	plug(false);
	jackswitch();
	SAYS(on_speaker(card), "the speaker plays when it comes out");
	boot(card, first);
	w_plug[W_JACK] = true;
	jackswitch();
	SAYS(!on_speaker(card) && !slept, "the speaker is off with a plug in at the start");
	if (card != PX2) {
		boot(card, first);
		proven = false;
		plug(true);
		jackswitch();
		SAYS(on_speaker(card), "the speaker stays on where the jack is not proven");
	}

	/* Another's jack */
	boot(card, first);
	others();
	w_put(W_PSJACK, EV_SW, SW_HEADPHONE_INSERT, 1);
	jackswitch();
	SAYS(on_speaker(card), "a headset in a pad's jack leaves the speaker on");
	SAYS(!w_open[W_PSJACK] && !w_open[W_CARDJACK], "another's jack is not kept open");
	boot(card, first);
	others();
	w_plug[W_PSJACK] = w_plug[W_CARDJACK] = false;
	plug(true);
	jackswitch();
	SAYS(!on_speaker(card), "the codec's jack counts with the others empty");
	boot(card, first);
	others();
	w_there[W_JACK] = false;
	jackswitch();
	SAYS(!c_writes && slept, "with no jack of the codec's, another is not taken for it");

	/* Events lost: all the kernel tells is that they were */
	boot(card, first);
	w_put(W_JACK, EV_SYN, SYN_DROPPED, 1);
	jackswitch();
	SAYS(!on_speaker(card), "a plug that went in among lost events turns the speaker off");

	/* A switch that cannot be read is not an empty jack: nothing is set by
	 * it, and init's next start puts the sound right */
	boot(card, first);
	w_plug[W_JACK] = w_sw_fails = true;
	jackswitch();
	SAYS(!c_writes && slept, "a reading that fails sets nothing");
	w_sw_fails = false;
	jackswitch();
	SAYS(!on_speaker(card), "the start after a reading that failed turns the speaker off");

	/* A card that refuses the change as headphones go in: it ends there,
	 * the events after it unread and no time slept, and init's next start
	 * opens the card again and turns the speaker off */
	boot(card, first);
	plug(true);
	w_put(W_JACK, EV_SYN, SYN_REPORT, 0);
	c_writes_left = card == CLONE ? 2 : 1;          /* those of the start */
	jackswitch();
	SAYS(w_qn[W_JACK] == 2 && !slept, "a refused change ends it at once");
	c_writes_left = -1;
	jackswitch();
	SAYS(c_opens == 2 && !on_speaker(card), "the start after a refused change turns the speaker off");
#undef SAYS
}

int main(void)
{
	for (int card = SP; card <= CLONE; card++)
		for (int first = 0; first < 2; first++)
			cases(card, first);
	if (fails) return 1;
	printf("check-jackswitch: PASS\n");
	return 0;
}
