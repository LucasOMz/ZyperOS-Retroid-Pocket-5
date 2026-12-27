#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-cable-menu: a computer plugged in on the home, with MENU open and over
Game Details is asked about, Computer Connected (src/main.c,
src/usblink.h): the menu closes and the question stays up until a
button. The real launcher in desk mode's dummy window, with xferopen-check's
stand-in cable.

    python3 tools/cable-menu-check.py       (make check-cable-menu, after make native)
"""
import importlib.machinery
import importlib.util
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import deskwalk as dw  # noqa: E402
import scratch  # noqa: E402

BINARY = ROOT / 'build-native/zyperos'
ASKED = 'Computer Connected'
fails = []


def check(ok, what):
    print(('  ok   ' if ok else '  FAIL ') + what)
    if not ok:
        fails.append(what)
    return ok


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    m = importlib.util.module_from_spec(spec)
    loader.exec_module(m)
    return m


def walk(tmp, card, desk, cable, name, way):
    run = tmp / name
    (run / 'flags').mkdir(parents=True)
    root = run / 'cable'
    cable(root, True, 'not attached', False, False)
    (root / 'peer').write_text('none\n')
    env = desk.card_env(card, None)
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1', ZYPEROS_DESK_SOCK=str(run / 's'),
               ZYPEROS_FLAG_DIR=str(run / 'flags'), ZYPEROS_CTL_DIR=str(run / 'ctl'),
               ZYPEROS_DESK_CABLE=str(root), ZYPEROS_DESK_CABLE_DELAY_MS='0')
    env.pop('ZYPEROS_HEADLESS', None)
    subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
    with open(run / 'log', 'w') as out:
        p = subprocess.Popen([str(BINARY), '--device', 'pixel2'], env=env, stdout=out, stderr=subprocess.STDOUT)
    w = dw.Walk(run / 's', p, run / 'log')
    try:
        if not check(w.up('systems') and way(w), f'{name}: up, with no computer ("{w.state().get("screen")}")'):
            return
        cable(root, True, 'configured', True, True)
        if check(dw.until(lambda: w.at(ASKED)), f'{name}: a computer plugged in is asked about ("{w.state().get("screen")}")'):
            check(w.step('b', 'games' if name == "Game Details" else 'systems'), f'{name}: B, and the shelf')
    finally:
        if p.poll() is None:
            p.kill()
        p.wait()


def main():
    if not BINARY.is_file():
        print(f'check-cable-menu: {BINARY} missing (make native)')
        return 1
    desk, rs = module('desk', ROOT / 'tools/desk'), module('readme_shots', ROOT / 'tools/readme-shots.py')
    cable = module('xferopen_check', ROOT / 'tools/xferopen-check.py').cable
    tmp = Path(scratch.folder('zycm-'))
    rs.demo_card(tmp / 'card', None, {'artwork': {}})

    def details(w):
        w.step('a', 'games')
        w.press('x')
        return dw.until(lambda: w.state().get('screen') not in ('games', None))
    for name, way in (('the home', lambda w: True), ('MENU', lambda w: w.step('menu', 'Games')), ("Game Details", details)):
        walk(tmp, tmp / 'card', desk, cable, name, way)
    print(f'check-cable-menu: {"ok" if not fails else f"{len(fails)} FAIL"}')
    return bool(fails)


if __name__ == '__main__':
    sys.exit(main())
