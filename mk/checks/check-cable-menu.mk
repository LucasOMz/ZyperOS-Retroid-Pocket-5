CHECKS += check-cable-menu
#@ slots: 1
#| a computer plugged in on the home, with MENU open and over Game Details is asked about, Computer
#| Connected (src/main.c): the menu closes for the question, which stays up until a button. The real
#| launcher in desk mode's dummy window with check-xferopen's stand-in cable. Under a menu the
#| question closed itself, answered Charge Only

check-cable-menu: native
	@python3 tools/cable-menu-check.py
