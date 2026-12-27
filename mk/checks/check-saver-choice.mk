CHECKS += check-saver-choice
#@ quiet
#@ slots: 1
#| Screensaver Shows' list in MENU, on Game Videos, in the launcher in desk mode with a stand-in mp4d:
#| the cursor resting there plays a game's clip, the shelf drawn behind the menu each frame does not
#| stop it, and B back to the list does; Album on a new card, with the tutorial's screenshot
#| alone, shows the three pictures that come with ZyperOS

check-saver-choice: native
	@python3 -I tools/saver-choice-check.py
