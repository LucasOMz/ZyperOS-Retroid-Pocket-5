/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A computer or a charger on a host port, by the PHY's charging detection
 * (contact.h) */
#include "contact.h"

/* The PX30's GRF, as phy-rockchip-inno-usb2 has it (rk3328_phy_cfgs, which
 * its "rockchip,px30-usb2phy" uses): the OTG port's control, the detection's
 * switches and the status */
#define CONTROL     0x100u
#define  CTL_MASK   0x000fu    /* the port's lines by this register, awake, ... */
#define  CTL_FREE   0x0007u    /* ...and driven by nobody, its pull-downs off */
#define DETECT      0x108u
#define  DET_MASK   0x1f80u    /* all six of its switches */
#define  IDP_SRC    (1u << 9)  /* the current into D+ */
#define  RDM_PDWN   (1u << 10) /* the pull-down on D- */
#define  IDP_SINK   (1u << 7)  /* a load on D+ */
#define  VDM_SRC    (1u << 12) /* 0.6 V on D- */
#define STATUS      0x120u
#define  LINES      (3u << 4)
#define  DCP_DET    (1u << 23) /* D- came back on D+ */
#define  DP_DET     (1u << 25) /* D+ held low against the current */

const char *uc_word(int there)
{
	return there == UC_NOTHING ? "nothing" : there == UC_COMPUTER ? "computer"
	     : there == UC_CHARGER ? "charger" : "-";
}

int uc_may(unsigned gintsts, unsigned hprt0, unsigned status)
{
	return (gintsts & 1u) && !(hprt0 & 1u) && !(status & LINES);
}

void uc_rest(const uc_io *io)
{
	io->wr(io->ctx, DETECT, DET_MASK, 0);
	io->wr(io->ctx, CONTROL, CTL_MASK, UC_REST);
}

int uc_feed(int there, int gives)
{
	return there == UC_COMPUTER ? 0 : there == UC_NOTHING || there == UC_CHARGER ? 1 : gives;
}

/* D+ held low for the whole of UC_CONTACT_US */
static int contact(const uc_io *io)
{
	unsigned t;
	int held;

	io->wr(io->ctx, DETECT, IDP_SRC | RDM_PDWN, IDP_SRC | RDM_PDWN);
	io->wait_us(io->ctx, UC_RISE_US);
	held = !!(io->rd(io->ctx, STATUS) & DP_DET);
	for (t = 0; held && t < UC_CONTACT_US; t += UC_RISE_US) {
		io->wait_us(io->ctx, UC_RISE_US);
		held = !!(io->rd(io->ctx, STATUS) & DP_DET);
	}
	io->wr(io->ctx, DETECT, IDP_SRC | RDM_PDWN, 0);
	return held;
}

/* D+ tied to D-, a wall charger's */
static int tied(const uc_io *io)
{
	int up;

	io->wr(io->ctx, DETECT, VDM_SRC | IDP_SINK, VDM_SRC | IDP_SINK);
	io->wait_us(io->ctx, UC_CHARGER_US);
	up = !!(io->rd(io->ctx, STATUS) & DCP_DET);
	io->wr(io->ctx, DETECT, VDM_SRC | IDP_SINK, 0);
	return up;
}

int uc_look(const uc_io *io, int was)
{
	int there = UC_NOTHING;

	uc_rest(io);
	io->wr(io->ctx, CONTROL, CTL_MASK, CTL_FREE);
	if (contact(io))
		there = was == UC_COMPUTER || was == UC_CHARGER ? was
		      : was != UC_CONTACT ? UC_CONTACT : tied(io) ? UC_CHARGER : UC_COMPUTER;
	uc_rest(io);
	return there;
}
