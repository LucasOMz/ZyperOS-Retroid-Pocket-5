CHECKS += check-ownkeys
#| POWER, MENU, the volume keys and the joypad are the handheld's own, whatever is plugged in
#| (`src/device/evown.h`): the launcher's, Diatom's, portkeys's, zyhome's and plastron's own searches
#| for them, cut out of their sources, over a keyboard and two pads that send POWER and are listed
#| first, then last; and `src/device/outdev.c` reading those: a plug, an unplug with a button held,
#| a flush, and the menu over a port

check-ownkeys:
	@python3 tools/ownkeys-check.py
