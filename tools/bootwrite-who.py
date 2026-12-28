#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Who writes the boot screen's words (src/bootwrite.h): the launcher alone.
The menu over a port and an app's list of folders are processes of their own,
which end without the wait for them, so they hand none over; a POWER there
has no launcher after it, and writes them before its end."""
import re
import sys

main = open('src/main.c', encoding='utf-8').read()
shelf = open('src/shelf_draw.c', encoding='utf-8').read()
bad = []


def body(text, name):
    m = re.search(r'^(?:static )?(?:int|void) ' + name + r'\(.*?^}', text, re.M | re.S)
    if not m:
        sys.exit('  FAIL no ' + name + ' any more: tools/bootwrite-who.py')
    return m.group(0)


for name in ('port_menu_main', 'pick_folder_main'):
    b = body(main, name)
    if 'boot_theme_begin' in b:
        bad.append(name + ' hands words over, and ends without the wait')
    if not re.search(r'POWER\) boot_theme_last\(\);.*db_shutdown\(\);', b, re.S):
        bad.append(name + ": a POWER there does not write the boot screen's words")
if 'boot_theme_begin();' not in body(main, 'main'):
    bad.append('the launcher never begins to write them')
if 'if (!g_boot_theme_here) return;' not in body(shelf, 'tick_boot_theme'):
    bad.append('tick_boot_theme writes in any process')
for b in bad:
    print('  FAIL ' + b)
if not bad:
    print('  ok   only the launcher hands words over, and a POWER over a port writes them')
sys.exit(1 if bad else 0)
