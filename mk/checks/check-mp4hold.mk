CHECKS += check-mp4hold
#| Music in Games > Off beside an older MP4: the real client (src/mp4c.c) against a stand-in daemon that says 7, 9
#| and 10 in READY, then 11 and 12, and an older one after a newer. Below 11 no GAME_HOLD is sent and songs play as
#| before; from 11 on it is told before the first song, and at each change

check-mp4hold: build-native/mp4hold-check
	@./build-native/mp4hold-check "$$(mktemp -d /tmp/zyhold.XXXXXX)"

build-native/mp4hold-check: tools/mp4hold-check.c src/mp4c.c src/mp4c.h src/mp4hand.c src/mp4hand.h src/mp4queue.c src/mp4queue.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g $$(pkg-config --cflags sdl2) -o $@ tools/mp4hold-check.c \
	      src/mp4c.c src/mp4hand.c src/mp4queue.c -lm
