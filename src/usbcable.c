/* SPDX-License-Identifier: GPL-3.0-only */
#include "usbcable.h"

bool usbcable_here(const usbcable_facts *f)
{
	if (!f->computer || f->handheld) return false;
	if (f->host_default && !f->kept) return false;
	return !f->xfer_on || f->xfer_cable;
}

usbcable_choice usbcable_now(const usbcable_facts *f)
{
	if (f->xfer_on && f->xfer_cable) return USBCABLE_PORTAL;
	if (f->dev_image && (f->dev_mode || f->dev_answer)) return USBCABLE_DEV;
	return USBCABLE_CHARGE;
}

int usbcable_list(const usbcable_facts *f, usbcable_choice out[USBCABLE_CHOICES])
{
	int n = 0;

	if (!(f->dev_image && f->dev_mode)) out[n++] = USBCABLE_CHARGE;
	out[n++] = USBCABLE_PORTAL;
	if (f->drive) out[n++] = USBCABLE_DRIVE;
	if (f->dev_image) out[n++] = USBCABLE_DEV;
	return n;
}

int usbcable_start(const usbcable_choice *list, int n)
{
	int i;

	for (i = 0; i < n; i++)
		if (list[i] == USBCABLE_PORTAL) return i;
	return 0;
}
