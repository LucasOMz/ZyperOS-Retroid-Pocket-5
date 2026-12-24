/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DIATOM_USBPAD_H
#define DIATOM_USBPAD_H

/* What a handheld's port calls beside its own keys for the pads and
 * keyboards plugged in (port/usbpad.c); the host asks diatom_port_usb. */
#include <stdint.h>

#include "diatom_port.h"

/* With diatom_port_input_poll and diatom_port_input_reset */
void usbpad_poll(void);
void usbpad_reset(void);
/* Their volume and brightness keys (DIATOM_LEVEL_KEY_*), held or pressed
 * since last asked: OR'd into diatom_port_level_keys */
uint32_t usbpad_level_keys(void);

#endif
