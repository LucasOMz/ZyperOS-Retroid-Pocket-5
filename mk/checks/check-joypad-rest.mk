CHECKS += check-joypad-rest
#| A stick's middle, by the joypad driver's own lines (plastron's kernel patch 9-px2-joypad-stick-rest): a stick held as the pad is opened
#| reads as pushed and has its own middle once it has stood still near the converter's, one that moves through there does not, a rest
#| far out is taken after ten seconds without a move, and a pad opened again, with a stick held or resting that far out, keeps the middle it had
.PHONY: check-joypad-rest
check-joypad-rest:
	@sh tools/joypad-rest-check.sh
