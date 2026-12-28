CHECKS += check-charge-full
#| the RG35XX SP's battery status at the end of a charge (plastron's
#| `0166-power-supply-axp20x_battery-a-finished-charge-reads-full-on-the-axp717.patch`), as
#| plastron's `make charge-full-check` holds it: `axp717_standby_status` and its defines taken out
#| of the patch; the patch in the series and the driver's standby case calling the rule; a unit's
#| readings of PMU status 2 at the end of a charge to 4.1 V, 0x94 (standby, charge done) Full and
#| 0x95 (standby, not charging) Not charging; of the charger's eight states only 4 is Full,
#| whatever the register's other bits hold
check-charge-full:
	@$(MAKE) --no-print-directory -C plastron charge-full-check
