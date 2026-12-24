CHECKS += check-vidkeys
#@ slots: 1
#| what the handheld keeps of a video by its path (src/vidkeys.h: its place, its watched mark, its subtitles' delay)
#| follows a file that is renamed and a folder that is moved, and nothing else does

check-vidkeys: build-native/vidkeys-check
	@./build-native/vidkeys-check

build-native/vidkeys-check: tools/vidkeys-check.c src/vidkeys.c src/vidkeys.h src/db.c src/db.h src/atomic.c \
                            src/strength.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc \
	      -o $@ tools/vidkeys-check.c src/vidkeys.c src/db.c src/atomic.c src/strength.c -lsqlite3 -lpthread
