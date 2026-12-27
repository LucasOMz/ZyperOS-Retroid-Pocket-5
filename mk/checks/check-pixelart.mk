CHECKS += check-pixelart
#| The launcher's pixel sprites, `src/pixelart.h` (Private Network's devices, Share Games' Send and
#| Receive), are what `design/tools/pixelart.py` writes from `design/pixel` now: never edited by hand, never stale

check-pixelart:
	@python3 design/tools/pixelart.py c $(PIXELART_SPRITES) | cmp -s - src/pixelart.h \
	 && echo "pixelart: src/pixelart.h is what design/pixel draws ($(PIXELART_SPRITES))" \
	 || { echo "pixelart: src/pixelart.h is stale: run make design and commit what it writes" >&2; exit 1; }
