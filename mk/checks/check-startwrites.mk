CHECKS += check-startwrites
#| the start's own writes (`src/startwrites.h`): none before the home's first frame, then all of them in
#| their order on a thread of their own; a write that the card answers after seconds does not hold the
#| caller; the power-off and the launcher's end get the whole list on the card, also before any first
#| frame; and a write over the list's size or after it began runs at once

build-native/startwrites-check: tools/startwrites-check.c src/startwrites.c src/startwrites.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -O1 -g -o $@ tools/startwrites-check.c src/startwrites.c -lpthread

check-startwrites: build-native/startwrites-check
	@./build-native/startwrites-check
