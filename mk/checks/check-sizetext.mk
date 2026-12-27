CHECKS += check-sizetext
#| a size in bytes as ZyperOS writes one (`src/sizetext.h`, the rule `sys_menu_bytes` puts the
#| language's words round): whole kilobytes rounded up, whole megabytes, gigabytes and, from 1000
#| GB on, terabytes with one decimal, the unit stepping up at 1000 of the one under it; and a
#| card's size as it is sold, which Storage heads its page with (`sys_menu_sold`): whole gigabytes
#| under a terabyte, then terabytes, a card of 2 TB as "2 TB" and one of 1.5 TB with its decimal
