/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_USBCABLE_H
#define ZYPEROS_USBCABLE_H

/* What the USB cable does with a computer on it (DESIGN.md 11.99): the rules
 * alone, for tools/usbcable-check.c. One thing at a time: it only charges,
 * the File Transfer page is in the computer's browser (Web Portal), the card
 * is the computer's drive (Flash Drive), or a developer's SSH has it. The
 * list that asks and the tile that says it are src/usbcable_screen.c and
 * src/quick_radio.c. */

#include <stdbool.h>

/* The list's order */
typedef enum {
	USBCABLE_CHARGE, USBCABLE_PORTAL, USBCABLE_DRIVE, USBCABLE_DEV,
	USBCABLE_CHOICES
} usbcable_choice;

typedef struct {
	bool computer;       /* plat_usb_peer says a computer */
	bool handheld;       /* ...and usbrole that it is another ZyperOS handheld, which feeds this one */
	bool host_default;   /* a port that is a host until it is held (usbport.h, the R36S's) */
	bool kept;           /* ...held all the time for SSH over USB (usbport_kept) */
	bool xfer_on;        /* File Transfer runs, on its page or behind the shelf */
	bool xfer_cable;     /* ...over the cable */
	bool drive;          /* the image can give the card to a computer */
	bool dev_image;      /* a development image */
	bool dev_mode;       /* ...with its Developer Mode on, which keeps the link whatever is chosen */
	bool dev_answer;     /* Developer (SSH) was chosen for this plug */
} usbcable_facts;

/* Whether the cable is there to choose about. Not while File Transfer runs
 * over the air: its own tile and row say so then. Not on a port that is a
 * host by default, where a computer is seen only while File Transfer holds
 * the port and asks by itself (usbport_xfer_ask), unless SSH over USB keeps
 * the port for a computer. */
bool usbcable_here(const usbcable_facts *f);
/* What it does now. Never USBCABLE_DRIVE: the launcher is not there then. */
usbcable_choice usbcable_now(const usbcable_facts *f);
/* The list, as many as it returns: no Flash Drive on an image without it,
 * Developer (SSH) on a development image alone, and there no Charge Only
 * while Developer Mode is on, as the link would come back at once. */
int usbcable_list(const usbcable_facts *f, usbcable_choice out[USBCABLE_CHOICES]);
/* The row the cursor starts on: Web Portal, what a cable is mostly put in
 * for, whatever is on now */
int usbcable_start(const usbcable_choice *list, int n);

#endif
