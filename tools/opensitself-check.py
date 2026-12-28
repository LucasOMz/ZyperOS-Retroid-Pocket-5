#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-opensitself: a console that is one program (config/systems.cfg's opens
line, Steam's), on the host launcher in desk mode: A on it on the home hands
its script to launch.sh with no shelf between, the launcher that comes back is
on the home and on it, and a card with nothing else has it on its home.
build-native/zyperos must be built (make native)."""
import importlib.util
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('homekeys', ROOT / 'tools/homekeys-check.py')
hk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hk)
CFG = (ROOT / 'config/systems.cfg').read_text().splitlines()


def card(base, folders):
    env = hk.card(base, 0)
    keep = [l for l in CFG if l.startswith('sys|') and l.split('|')[2] in folders]
    for l in keep:
        f = l.split('|')
        (base / 'Roms' / f[2]).mkdir(parents=True, exist_ok=True)
        name = 'Steam' if f[4] == 'STEAM' else 'Example'
        (base / 'Roms' / f[2] / (name + '.' + f[7].split(',')[0])).touch()
    keep += [l for l in CFG if l.startswith('opens|')]
    (base / 'ZyperOS/systems.cfg').write_text('\n'.join(keep) + '\n')
    (base / 'flags').mkdir()
    env['ZYPEROS_FLAG_DIR'] = str(base / 'flags')
    return env


def start(base, env):
    sock = Path(tempfile.gettempdir()) / f'zy-opens-{os.getpid()}.sock'
    sock.unlink(missing_ok=True)
    env = dict(env, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
               ZYPEROS_DESK_SOCK=str(sock), ZYPEROS_CTL_DIR=str(base / 'ctl'))
    env.pop('ZYPEROS_HEADLESS', None)
    p = subprocess.Popen([str(hk.BINARY), '--device', 'pixel2'], stderr=open(base / 'log', 'a'), env=env,
                         stdout=subprocess.DEVNULL)
    end = time.time() + 25
    while time.time() < end and p.poll() is None:
        try:
            if hk.ask(sock, 'state', timeout=2).get('screen'):
                hk.settle(sock)
                return p, sock
        except (OSError, ValueError):
            pass
        time.sleep(0.1)
    p.kill()
    raise SystemExit('the launcher did not start: ' + (base / 'log').read_text()[-900:])


def one(folders, others):
    with tempfile.TemporaryDirectory(prefix='zy-opens-') as d:
        base = Path(d)
        env = card(base, folders)
        p, sock = start(base, env)
        st = hk.ask(sock, 'state')
        for _ in range(others + 3):
            st = hk.until(lambda: hk.ask(sock, 'state'), lambda s: s.get('focus'))
            if st.get('focus') == 'STEAM':
                break
            hk.tap(sock, 'right')
            time.sleep(0.6)
        hk.check(st.get('focus') == 'STEAM', f'the home reaches Steam ({st.get("screen")}, {st.get("focus")})')
        hk.tap(sock, 'a')
        try:
            p.wait(20)
        except subprocess.TimeoutExpired:
            hk.check(False, f'A ends the launcher for the program ({hk.ask(sock, "state").get("screen")})')
            p.kill()
            return
        req = base / 'flags/zyperos_port'
        found = [f for f in base.rglob('*zyperos_port') if f.is_file()]
        text = found[0].read_text() if found else ''
        hk.check('ZyperOS/steam/Steam.sh\t' in text and 'Roms/Steam/Steam.steam' in text and '\tSTEAM' in text,
                 f'A hands launch.sh its script ({text.strip()!r})')
        for f in found:
            f.unlink()
        p, sock = start(base, env)
        st = hk.ask(sock, 'state')
        hk.check(st.get('screen') in ('systems', 'home') and st.get('focus') == 'STEAM',
                 f'and the launcher comes back on the home, on it ({st.get("screen")}, {st.get("focus")})')
        p.terminate()
        p.wait(10)


one({'Steam', 'NES', 'SNES'}, 3)
one({'Steam'}, 0)
print('opensitself:', 'FAILED' if hk.fails else 'ok')
sys.exit(bool(hk.fails))
