/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * What is at the far end of a port that is a host, when no device answers on
 * it: nothing, a computer, or a charger.
 *
 * The R36S's OTG port has no ID pin, no VBUS sense and no Type-C controller,
 * and to the USB controller a computer's port looks as an empty one does:
 * both ends are hosts, both pull D+ and D- down, so the lines stay low
 * (docs/devices/r36s.md, "What the port can tell"). The RK3326's USB2 PHY can
 * tell them apart with its battery charging detection (BC1.2), which the
 * kernel's phy-rockchip-inno-usb2 runs on a port that waits as a device, and
 * which this runs on the host port: with the port's own pull-downs off and
 * the PHY's 10 uA into D+ (data contact detection), D+ rises on open lines
 * and stays low against a computer's pull-down. A wall charger ties D+ to
 * D-, which the PHY's own pull-down on D- keeps low too, so a contact is
 * asked once more (secondary detection): 0.6 V on D- comes back on D+ through
 * a charger and never through a computer's port.
 *
 * On an R36S-V21 (2026-12-28), a Mac on the cable: contact in 100 of 100
 * looks, in 0.7 ms at most, in the device role and in the host role with the
 * port's 5 V on; no charger seen on D+; and no contact with D+ pulled up.
 *
 * The role and the port's 5 V are not touched. A device on the port is never
 * disturbed: with one connected, or a line pulled up by one that is about
 * to, there is no look (uc_may).
 */
#ifndef USBROLE_CONTACT_H
#define USBROLE_CONTACT_H

/* there= in the state line, for the launcher (src/usbpower.h) */
enum {
	UC_UNTOLD,      /* "-": not a host, no such detection on this board, or not looked at yet */
	UC_NOTHING,     /* "nothing": open lines, or a device of its own on the port */
	UC_CONTACT,     /* "nothing" still: D+ held low at one look, by a computer or by an
	                 * accessory that asks its own charging detection before it connects */
	UC_COMPUTER,    /* "computer" */
	UC_CHARGER      /* "charger" */
};
const char *uc_word(int there);

/* The PHY's registers, at their offsets in the GRF (0x100, 0x108, 0x120), and
 * the clock: the board's in usbrole, a stand-in's in the check. A write goes
 * to the bits of `mask` alone (the GRF's own write mask, in one store), so
 * the kernel's bits beside them are never touched. */
typedef struct {
	void *ctx;
	unsigned (*rd)(void *ctx, unsigned off);
	void (*wr)(void *ctx, unsigned off, unsigned mask, unsigned val);
	void (*wait_us)(void *ctx, unsigned us);
} uc_io;

/* Whether the port may be looked at: the controller in host mode with its
 * port powered and nothing connected (HPRT0), and both lines low (the PHY's
 * status), as neither is once a device has pulled one up. `gintsts` and
 * `hprt0` as the controller reads them. */
int uc_may(unsigned gintsts, unsigned hprt0, unsigned status);

/* One look, from what the last one said (`was`): open lines are left as soon
 * as D+ is up, about a millisecond; a contact must hold for UC_CONTACT_US;
 * it is UC_CONTACT at the first look, and at the next, UC_AGAIN_MS later or
 * more, is asked once whether it is a charger, for UC_CHARGER_US: an accessory
 * that ran its own detection has connected by then, as the specification
 * gives it 1 s from the port's power to that (TSVLD_CON_PWD). The registers are as they were after it. */
int uc_look(const uc_io *io, int was);

/* The specification's own times: TDCD_DBNC and TVDMSRC_ON, their minimum.
 * UC_RISE_US is what D+ gets to rise before it is read. */
#define UC_RISE_US       1000u
#define UC_CONTACT_US   10000u
#define UC_CHARGER_US   40000u
/* Never two looks closer than this: the look each second, less a rounding */
#define UC_AGAIN_MS       990u

#endif
