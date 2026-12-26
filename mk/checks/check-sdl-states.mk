CHECKS += check-sdl-states
#| SDL2's part of a port's save states (plastron's
#| `board/zyperos/patches/sdl2/0008-video-let-go-of-the-display-for-a-save-state.patch`) does nothing
#| in a program no helper started, which is the launcher, Diatom and every port with no save states:
#| from the patch alone, SDL's own files keep their lines, what they gain is behind two flags that
#| only a helper's open pipes set (`ZY_StateInit`, cut out and run), and an SDL without KMSDRM, the
#| Brick's and the Smart Pro's, has none of the code
check-sdl-states:
	@python3 tools/sdl-states-check.py
