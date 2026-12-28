/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Host checks for the RG35XX SP's battery status at the end of a charge:
 * axp717_standby_status and its two defines, taken out of the kernel patch
 * as they stand (patches/linux/0166-...-a-finished-charge-reads-full-on-
 * the-axp717.patch) into rule.c, and run here on the values PMU status 2
 * (register 0x01) held on a unit through the end of a charge. plastron's
 * `make charge-full-check` builds rule.c and runs this; no Docker, no
 * kernel, no device. Every check states the rule it holds, so a failure
 * says which one broke.
 */
#include <stdio.h>

/* linux/bits.h and linux/bitfield.h, for a 32-bit register value */
#define GENMASK(h, l)        ((~0u >> (31 - (h))) & (~0u << (l)))
#define FIELD_GET(mask, reg) (((reg) & (mask)) / ((mask) & -(mask)))

/* include/linux/power_supply.h's order */
enum {
	POWER_SUPPLY_STATUS_UNKNOWN = 0,
	POWER_SUPPLY_STATUS_CHARGING,
	POWER_SUPPLY_STATUS_DISCHARGING,
	POWER_SUPPLY_STATUS_NOT_CHARGING,
	POWER_SUPPLY_STATUS_FULL,
};

#include "rule.c"

static int checks, failed;

static void check(int ok, const char *rule)
{
	checks++;
	if (!ok) {
		failed++;
		fprintf(stderr, "FAIL: %s\n", rule);
	}
}

int main(void)
{
	unsigned int state;

	/* The unit's own readings, 24 December 2026, charging to 4.1 V */
	check(axp717_standby_status(0x94) == POWER_SUPPLY_STATUS_FULL,
	      "0x94, standby with the charge done, is Full");
	check(axp717_standby_status(0x95) == POWER_SUPPLY_STATUS_NOT_CHARGING,
	      "0x95, standby and not charging, is Not charging");

	/* Of the charger's eight states only 4 is a finished charge */
	for (state = 0; state < 8; state++)
		check((axp717_standby_status(0x90 | state) == POWER_SUPPLY_STATUS_FULL) == (state == 4),
		      "only the charger's state 4 is Full");

	/* The register's other bits change nothing */
	check(axp717_standby_status(0x04) == POWER_SUPPLY_STATUS_FULL,
	      "state 4 is Full whatever bits 7:3 hold");
	check(axp717_standby_status(0xfc) == POWER_SUPPLY_STATUS_FULL,
	      "state 4 is Full with every other bit set");
	check(axp717_standby_status(0xf8) == POWER_SUPPLY_STATUS_NOT_CHARGING,
	      "state 0 is Not charging with every other bit set");

	printf("rg35xxsp charge-full-check: %d checks, %d failed\n", checks, failed);
	return failed != 0;
}
