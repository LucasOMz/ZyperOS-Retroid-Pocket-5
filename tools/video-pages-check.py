#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-video-pages: MP4's video pages walked on the real launcher (DESIGN.md
11.93): desk mode in SDL's dummy window, as check-music-pages runs it, on a
card of videos against check-pico8-mp4's stand-in daemon.

A show of two seasons and Specials is one card, and A on it opens its page on
Season 1. R1 turns to Season 2 and to Specials, L1 back. A on Season 1's last
episode plays it and opens the player, which says which episode it is by the
library's name, not the file's title tag; R1 there plays Season 2's first. B
is the show's page again, on Season 2, where the player got to.

Every wait is for an event, never a time: a string drawn (src/ui.c's "fit:
drawn: "), a screen's foot the same in two shots or the same as its earlier
shot, what the stand-in daemon was sent. build-native/zyperos must be built
(make native)."""
import importlib.machinery
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / 'build-native/zyperos'
fails = []


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


quit_check = module('mp4quit_check', ROOT / 'tools/mp4quit-check.py')
walk = quit_check.walk
CEILING = walk.CEILING
FOOT = quit_check.FOOT


class Daemon(quit_check.Daemon):
    """The stand-in, which says what it plays is a video"""

    def send(self, line):
        super().send(line.replace('\tvideo=0x0', '\tvideo=640x360') if line.startswith('META') else line)


def run(desk, tmp, card):
    short = Path(tempfile.gettempdir())
    msock = short / f'zyvp-m-{os.getpid()}.sock'
    dsock = short / f'zyvp-d-{os.getpid()}.sock'
    cdir = short / f'zyvp-c-{os.getpid()}'
    cdir.mkdir(mode=0o700, exist_ok=True)
    flags = tmp / 'flags'
    flags.mkdir(exist_ok=True)
    daemon = Daemon(str(msock), str(card / 'Videos/none.mp4'))
    daemon.state = 'stopped'
    env = desk.card_env(card, None)
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
               ZYPEROS_DESK_SOCK=str(dsock), ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_CTL_DIR=str(cdir),
               ZYPEROS_MP4_SOCKET=str(msock), ZYPEROS_EQ_FILE=str(tmp / 'eq'))
    env.pop('ZYPEROS_HEADLESS', None)
    logp = tmp / 'launcher.log'
    shots = {}

    def log():
        return logp.read_text(errors='replace')

    def drawn(text):
        return text in walk.drawn_lines(log())

    def shot(tag):
        path = tmp / f'{tag}.png'
        walk.ask(dsock, f'shot {path}')
        shots[tag] = path
        return path

    def on_screen(tag):
        seen = []

        def ok():
            seen.append(quit_check.rows(shot(tag), *FOOT))
            return any(seen[-1]) and len(seen) > 1 and seen[-2] == seen[-1]
        return ok

    def waited(ok, what):
        if walk.until(ok):
            return True
        check(False, f'{what}, within {CEILING} s')
        keep = [l for l in log().splitlines() if 'fit: drawn: ' in l or l.startswith('mp4')]
        print('    ' + '\n    '.join(keep[-30:]))
        return False

    def key(k):
        walk.ask(dsock, f'press {k}')
        walk.ask(dsock, f'release {k}')

    def plays():
        """The videos the daemon was told to play, in order, by their files' names"""
        out = []
        for line in list(daemon.got):
            f = line.split('\t')
            if f[0] == 'PLAY':
                path = next((x[5:] for x in f[1:] if x.startswith('path=')), '')
                out.append(path.rsplit('/', 1)[-1])
        return out

    def keep(tag):
        """The screen as it is, kept as a picture where VIDEO_PAGES_SHOTS says (a look at the pages)"""
        if os.environ.get('VIDEO_PAGES_SHOTS'):
            walk.ask(dsock, f'shot {Path(os.environ["VIDEO_PAGES_SHOTS"]) / (tag + ".png")}')

    def played(n, name):
        return lambda: len(plays()) >= n and plays()[n - 1] == name

    with open(logp, 'w') as out:
        p = subprocess.Popen([str(BINARY), '--device', 'pixel2'], env=env, stdout=out, stderr=subprocess.STDOUT)
        try:
            ok = (waited(lambda: dsock.exists() or p.poll() is not None, 'the launcher up') and
                  dsock.exists() and waited(lambda: drawn('Open games'), 'the home drawn') and
                  waited(on_screen('home'), 'the home on the screen'))
            if ok:
                key('select')
                ok = waited(lambda: drawn('Night Ferry'), 'SELECT: MP4 opens on the videos')
            check(ok, 'SELECT from the home opens MP4 on the show\'s one card')
            if ok:
                key('a')
                ok = waited(lambda: drawn('Season 1') and drawn('Season 2') and drawn('Specials') and
                            drawn('Harbor Watch'), 'A on the show: its page, a tab for each season')
            check(ok and not plays(), 'A on a show opens its page with its seasons, and plays nothing yet')
            check(drawn('Episode 2'), 'an episode with no title is Episode 2')
            keep('show')
            if ok:
                key('r1')
                ok = waited(lambda: drawn('Back Ashore'), 'R1: Season 2')
            if ok:
                key('r1')
                ok = waited(lambda: drawn('The Making of the Boat'), 'R1: Specials')
            check(ok, 'R1 turns to the next season, and to Specials last')
            if ok:
                key('l1')
                key('l1')
                key('up')              # round to the season's last
                key('a')
                ok = (waited(played(1, 'Night Ferry - S01E03 - Harbor Watch.mp4'), 'A on it: PLAY sent') and
                      waited(lambda: drawn('S1 E3 \u00b7 Harbor Watch'), 'the player says which episode it is'))
            check(ok, 'L1 turns back, and A plays the episode, named by the library')
            keep('playing')
            if ok:
                key('r1')
                ok = (waited(played(2, 'Night Ferry - S02E01 - Back Ashore.mp4'), 'R1: the next season\'s first') and
                      waited(lambda: drawn('S2 E1 \u00b7 Back Ashore'), 'the player says so'))
            check(ok, 'the next season follows a season\'s last episode')
            if ok:
                key('b')
                ok = waited(on_screen('back'), 'B: the show\'s page')
            if ok:
                # The cursor is where the player got to: A on it only opens the player
                key('a')
                ok = waited(on_screen('again'), 'A: the player again')
            check(ok and len(plays()) == 2, 'B is the show\'s page on the episode the player reached')
            keep('back')
            walk.ask(dsock, 'quit')
            p.wait(timeout=CEILING)
        except (OSError, subprocess.TimeoutExpired, ValueError) as e:
            check(False, f'the launcher answered its socket ({e})')
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
            daemon.close()
            if dsock.exists():
                dsock.unlink()
            shutil.rmtree(cdir, ignore_errors=True)


def main():
    if not BINARY.is_file():
        print('check-video-pages: build-native/zyperos missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-videopages-'))
    try:
        card = tmp / 'card'
        rs.media_card(card)
        desk.card_sounds(card)
        quit_check.no_song_popup(card)
        # Videos alone: no music, no books, and the one show
        for d in ('Music', 'Audiobooks', 'Videos'):
            shutil.rmtree(card / d, ignore_errors=True)
        for f in ('Season 1/Night Ferry - S01E01 - Low Tide', 'Season 1/Night Ferry - S01E02',
                  'Season 1/Night Ferry - S01E03 - Harbor Watch', 'Season 2/Night Ferry - S02E01 - Back Ashore',
                  'Season 2/Night Ferry - S02E02 - A New Bell', 'Specials/The Making of the Boat'):
            path = card / 'Videos/Night Ferry' / (f + '.mp4')
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'stand-in')
        subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=desk.card_env(card, None), check=True,
                       stdout=subprocess.DEVNULL)
        run(desk, tmp, card)
    finally:
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-video-pages: {len(fails)} failed (logs and shots in {tmp})')
        return 1
    print('check-video-pages: a show\'s one card, its seasons on L1 and R1, an episode played, the next season after '
          'a season\'s last, and the page where the player got to')
    return 0


if __name__ == '__main__':
    sys.exit(main())
