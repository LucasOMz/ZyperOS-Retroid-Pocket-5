/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * A computer on a port that is a host (src/contact.h), on a stand-in of the
 * RK3326's PHY and of what the cable's far end does to the lines: open lines,
 * a computer's pull-downs, a charger that ties D+ to D-, a charger that holds
 * both lines up, and a device's own pull-up. The answers for a computer are
 * what an R36S-V21 read with a Mac on its cable (2026-12-28). After every
 * look the registers are at rest, one killed at any of its writes too once
 * the next begins, no bit outside the detection's was
 * written, and the looks take no longer than they say.
 */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "../src/contact.h"
#include "../src/rule.h"

static int fails;

#define CHECK(cond, ...) do { \
	if (!(cond)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
	               fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
} while (0)

enum { OPEN, COMPUTER, TIED, HELD_UP, DEVICE };

typedef struct {
	int end;                 /* what is on the cable */
	int goes_after;          /* the computer is pulled out after so many us, 0 never */
	int bounces;             /* ...or its contacts are open once, at that time */
	unsigned control, detect, us, charger_asks, outside;
	int dies_at, writes;     /* killed after so many writes, 0 never */
} phy;

static jmp_buf g_killed;

#define CONTROL 0x0452u          /* as the R36S's reads, the port a host */

static int end_now(const phy *p)
{
	if (p->goes_after && p->us >= (unsigned)p->goes_after &&
	    (!p->bounces || p->us < (unsigned)p->goes_after + 1000u))
		return OPEN;
	return p->end;
}

static unsigned rd(void *ctx, unsigned off)
{
	phy *p = ctx;
	const int end = end_now(p), free_ = (p->control & 0xfu) == 7u;
	const int dcd = (p->detect & 0x600u) == 0x600u, sec = (p->detect & 0x1080u) == 0x1080u;
	unsigned st = 0x00080808u;

	if (off == 0x100u) return p->control;
	if (off == 0x108u) return p->detect;
	/* D+ stays low against a pull-down: a computer's, the PHY's own on D-
	 * through a charger's tie, or the port's own while they are not off */
	if (dcd && (!free_ || end == COMPUTER || end == TIED)) st |= 1u << 25;
	else if (dcd || end == HELD_UP || end == DEVICE) st |= 1u << 4;
	if (sec) st |= 1u << 5;
	if (sec && free_ && end == TIED) st |= 1u << 23;
	return st;
}

static void wr(void *ctx, unsigned off, unsigned mask, unsigned val)
{
	phy *p = ctx;
	unsigned *r = off == 0x100u ? &p->control : off == 0x108u ? &p->detect : NULL;

	if (!r || (val & ~mask) || (off == 0x100u && mask != 0xfu) || (off == 0x108u && (mask & ~0x1f80u))) {
		p->outside++;
		return;
	}
	*r = (*r & ~mask) | val;
	if (off == 0x108u && (val & 0x1000u)) p->charger_asks++;
	if (p->dies_at && ++p->writes == p->dies_at) longjmp(g_killed, 1);
}

static void wait_us(void *ctx, unsigned us) { ((phy *)ctx)->us += us; }

static int look(phy *p, int was)
{
	const uc_io io = { p, rd, wr, wait_us };
	int got;

	p->control = CONTROL;
	p->detect = 0x10u;            /* a bit that is not the detection's (the PHY's clock) */
	p->us = p->charger_asks = p->outside = 0;
	got = uc_look(&io, was);
	CHECK(p->control == CONTROL && p->detect == 0x10u, "the registers are not as before: 0x%x 0x%x", p->control, p->detect);
	CHECK(!p->outside, "%u writes outside the detection's bits", p->outside);
	return got;
}

int main(void)
{
	static const int was_all[] = { UC_UNTOLD, UC_NOTHING, UC_CONTACT, UC_COMPUTER, UC_CHARGER };
	phy p;
	int i;

	for (i = 0; i < 5; i++) {
		const int was = was_all[i];

		p = (phy){ .end = OPEN };
		CHECK(look(&p, was) == UC_NOTHING, "open lines after %s", uc_word(was));
		CHECK(p.us <= UC_RISE_US && !p.charger_asks, "open lines held for %u us", p.us);
		p = (phy){ .end = HELD_UP };
		CHECK(look(&p, was) == UC_NOTHING, "a charger that holds its lines up after %s", uc_word(was));
		p = (phy){ .end = DEVICE };
		CHECK(look(&p, was) == UC_NOTHING, "a device's pull-up after %s", uc_word(was));
	}
	/* A computer's plug: held for two looks, as an accessory's own detection
	 * is over by the second; asked once whether it is a charger, and then
	 * only whether it is there */
	p = (phy){ .end = COMPUTER };
	CHECK(look(&p, UC_NOTHING) == UC_CONTACT && !p.charger_asks, "one look at a contact said more than that");
	CHECK(look(&p, UC_UNTOLD) == UC_CONTACT, "the first look of all at a contact said more than that");
	CHECK(look(&p, UC_CONTACT) == UC_COMPUTER && p.charger_asks == 1, "a computer's plug");
	CHECK(look(&p, UC_COMPUTER) == UC_COMPUTER && !p.charger_asks, "a computer that stays");
	CHECK(p.us >= UC_CONTACT_US && p.us <= UC_CONTACT_US + UC_RISE_US, "its look took %u us", p.us);
	p = (phy){ .end = TIED };
	CHECK(look(&p, UC_CONTACT) == UC_CHARGER, "a wall charger is no computer");
	CHECK(look(&p, UC_CHARGER) == UC_CHARGER && !p.charger_asks, "a charger that stays");
	/* In the middle of a plug or a pull the contact does not hold */
	p = (phy){ .end = COMPUTER, .goes_after = 3000 };
	CHECK(look(&p, UC_CONTACT) == UC_NOTHING, "a cable pulled out during the look");
	p = (phy){ .end = COMPUTER, .goes_after = 5000, .bounces = 1 };
	CHECK(look(&p, UC_CONTACT) == UC_NOTHING, "a plug that still bounces: the next look says it");

	/* Killed at each write of a look, the longest one (a new contact asked
	 * whether it is a charger): the next usbrole finds what it left, puts the
	 * lines back at its start, and tells right */
	for (i = 1; i < 40; i++) {
		static phy k;
		const uc_io io = { &k, rd, wr, wait_us };
		static int whole;

		k = (phy){ .end = COMPUTER, .control = CONTROL, .detect = 0x10u, .dies_at = i };
		whole = 0;
		if (!setjmp(g_killed)) {
			uc_look(&io, UC_CONTACT);
			whole = 1;
		}
		if (whole) break;
		k.dies_at = 0;
		uc_rest(&io);
		CHECK(k.control == CONTROL && k.detect == 0x10u, "killed at write %d: the start leaves 0x%x 0x%x", i, k.control, k.detect);
		k = (phy){ .end = COMPUTER, .control = CONTROL, .detect = 0x10u, .dies_at = i };
		if (!setjmp(g_killed)) uc_look(&io, UC_CONTACT);
		k.dies_at = 0;
		CHECK(uc_look(&io, UC_UNTOLD) == UC_CONTACT && uc_look(&io, UC_CONTACT) == UC_COMPUTER &&
		      k.control == CONTROL && k.detect == 0x10u,
		      "killed at write %d: the next looks leave 0x%x 0x%x", i, k.control, k.detect);
	}
	CHECK(i > 6 && i < 40, "a look killed at %d writes", i - 1);

	/* A port that becomes a host has its 5 V a moment later: until then it
	 * says nothing, or File Transfer's computer is a new plug after it */
	CHECK(uc_ready(1, 0x1000) && uc_ready(1, 0x1405), "a host port with its power on not told of");
	CHECK(!uc_ready(1, 0x0000) && !uc_ready(0, 0x1000), "a port told of before it is a host with its power on");

	/* Which computer it is: one number for as long as it is there */
	{
		uc_plugs n = { 0 };

		uc_plug(&n, UC_NOTHING, 0);
		uc_plug(&n, UC_CONTACT, 0);
		CHECK(n.plug == 0, "a contact seen once has a number");
		uc_plug(&n, UC_COMPUTER, 0);
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 1, "a computer's plug is number %u", n.plug);
		uc_plug(&n, UC_UNTOLD, 0);       /* File Transfer */
		uc_plug_took(&n);
		uc_plug(&n, UC_CONTACT, 0);
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 1, "the computer File Transfer had is number %u after it", n.plug);
		uc_plug(&n, UC_NOTHING, 0);
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 2, "out and in again is number %u", n.plug);
		uc_plug(&n, UC_CHARGER, 0);
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 3, "after a charger it is number %u", n.plug);
		/* a soldered Wi-Fi chip, on and off */
		uc_plug(&n, UC_NOTHING, 1);
		uc_plug(&n, UC_CONTACT, 0);
		uc_plug(&n, UC_COMPUTER, 0);
		uc_plug(&n, UC_NOTHING, 1);
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 3, "a contact straight after a device is number %u", n.plug);
		/* an adapter, then a computer: open lines between */
		uc_plug(&n, UC_NOTHING, 1);
		uc_plug(&n, UC_NOTHING, 0);
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 4, "a computer in an adapter's place is number %u", n.plug);
		/* first met by File Transfer: known, and no plug to tell of */
		n = (uc_plugs){ 0 };
		uc_plug_took(&n);
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 0, "a computer that File Transfer met first is number %u", n.plug);
		/* usbrole's own restart */
		n = (uc_plugs){ 0 };
		uc_plug_from(&n, "plug=0 ask=0 role=host there=computer contact=4\n");
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 4, "the same computer after usbrole's restart is number %u", n.plug);
		n = (uc_plugs){ 0 };
		uc_plug_from(&n, "plug=0 ask=0 role=device there=- contact=4\n");
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 4, "...from while the port was a device: number %u", n.plug);
		n = (uc_plugs){ 0 };
		uc_plug_from(&n, "plug=0 ask=0 role=host there=nothing contact=4\n");
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 5, "a plug after usbrole's restart is number %u", n.plug);
		n = (uc_plugs){ 0 };
		uc_plug_from(&n, "plug=0 ask=0 role=host there=- contact=0\n");
		uc_plug(&n, UC_COMPUTER, 0);
		CHECK(n.plug == 1, "the first plug after a restart is number %u", n.plug);
	}
	/* The boards with a Wi-Fi chip on the port's lines: by the handheld's
	 * name on the kernel's line, or its rail in the tree */
	CHECK(uc_named("zyperos.handheld=r36splus vcc_wifi", "root=x zyperos.handheld=r36splus\n vcc_host") &&
	      uc_named("zyperos.handheld=r36splus vcc_wifi", "root=x\n vcc_host vcc_wifi") &&
	      !uc_named("zyperos.handheld=r36splus vcc_wifi", "root=x zyperos.handheld=r36sp vcc_wifi2 vcc_host") &&
	      !uc_named("", "root=x"), "a board's own chip by its names");

	/* The port's 5 V: off for a computer and for a charger, whose own come
	 * back into the battery through the port's switch; on again without one;
	 * as they are until it is known */
	for (i = 0; i < 2; i++) {
		CHECK(!uc_feed(UC_COMPUTER, i) && !uc_feed(UC_CHARGER, i), "5 V on against a computer's (they were %s)", i ? "on" : "off");
		CHECK(uc_feed(UC_NOTHING, i), "no 5 V for the next adapter (they were %s)", i ? "on" : "off");
		CHECK(uc_feed(UC_UNTOLD, i) == i && uc_feed(UC_CONTACT, i) == i, "the 5 V moved for nothing known");
	}

	/* Never a look with a device there, or one about to be */
	CHECK(uc_may(1, 0x1000, 0x00080888), "an empty host port, as the R36S's reads");
	CHECK(!uc_may(0, 0x1000, 0x00080808), "a look in the device role");
	CHECK(uc_may(1, 0x0000, 0x00080888), "no look with the 5 V off: the computer's going would not be seen");
	CHECK(!uc_may(1, 0x1001, 0x00080808) && !uc_may(1, 0x1405, 0x00080808), "a look with a device connected");
	CHECK(!uc_may(1, 0x1000, 0x00080898), "a look with D+ pulled up by a device");
	CHECK(!uc_may(1, 0x1000, 0x000808a8), "a look with D- pulled up by a device");

	/* The launcher's words, and the board that has it: the R36S's image and
	 * no other, whose ports tell a computer by their own means */
	CHECK(!strcmp(uc_word(UC_UNTOLD), "-") && !strcmp(uc_word(UC_CONTACT), "-") && !strcmp(uc_word(UC_NOTHING), "nothing") &&
	      !strcmp(uc_word(UC_COMPUTER), "computer") && !strcmp(uc_word(UC_CHARGER), "charger"), "the words");
	for (i = 0; i < 6; i++) {
		static const char *const boards[] = { "r36s", "px2", "g350", "brick", "rg35xxsp", "smartpros" };
		char path[200], text[8192], v[64];
		size_t n;
		FILE *f;

		snprintf(path, sizeof path, "plastron/buildroot/board/%s/rootfs-overlay/etc/default/usbrole", boards[i]);
		f = fopen(path, "r");
		CHECK(f != NULL, "%s is there (run from the repository's top)", path);
		if (!f) continue;
		n = fread(text, 1, sizeof text - 1, f);
		text[n] = '\0';
		fclose(f);
		CHECK(ur_default(text, "CONTACT_PX30_USB2PHY", v, sizeof v) == (i == 0), "%s's detection", boards[i]);
		if (i == 0) CHECK(!strcmp(v, "0xff2c0000") && ur_default(text, "FACTS_DWC2", v, sizeof v) &&
		                  ur_default(text, "CONTACT_LIGHT", v, sizeof v), "the R36S's registers and its screen's light");
		if (i == 0) {
			char own[200];

			CHECK(ur_default(text, "CONTACT_OWN_CHIP", own, sizeof own) &&
			      uc_named(own, "zyperos.handheld=r36splus") && uc_named(own, "zyperos.handheld=r36hpromax") &&
			      uc_named(own, "vcc_wifi") && !uc_named(own, "zyperos.handheld=r36ultrax zyperos.handheld=rgb20s vcc_host"),
			      "the boards with a chip of their own on the port's lines");
			CHECK(strlen(text) < 4095, "a file longer than usbrole reads");
		}
	}
	if (fails) return 1;
	printf("usbrole's look at a host port: a computer, a charger and nothing told apart, a device never disturbed\n");
	return 0;
}
