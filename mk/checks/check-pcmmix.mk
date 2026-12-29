CHECKS += check-pcmmix
#| the launcher's own mix, what a Bluetooth headset hears of the interface sounds and the menu
#| music together while the launcher holds it: a ring per player that wraps and never gives more
#| than it holds, the sum held to 16 bits, and the ramp to silence and back that a mute and a
#| hand-over make, with no step larger than its own

ifeq ($(shell uname -s),Linux)
check-pcmmix: build-native/mixbus-check

build-native/mixbus-check: tools/mixbus-check.c src/mixbus.c src/mixbus.h src/mixlevels.h src/pcmmix.c src/pcmmix.h src/pcm_out.h src/spawn.c src/spawn.h src/eqdsp.h src/xrunburst.h src/boost.h src/audioout.h diatom/port/mixgame.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O2 -g -Isrc -o $@ tools/mixbus-check.c src/pcmmix.c src/spawn.c -lm -lpthread
endif
