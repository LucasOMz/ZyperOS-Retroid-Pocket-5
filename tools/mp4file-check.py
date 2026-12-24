#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-mp4file: the albums straight in Music/ filed under their artists
(src/shelfbuild.c, file_album) while MP4 plays one of them, on the real
launcher in desk mode's dummy window against check-mp4quit's stand-in daemon.

The card has three albums and no artist folder. The daemon says who each is by
only once a song of the first plays: that one's answer is kept, for its songs'
paths are in the queue, and
  - the other two are filed while it plays;
  - the shelf is read again with them where they are now (the albums still
    straight in Music/ are asked about afresh after a scan, so the one that
    plays is asked about again);
  - and it is asked about no more than that. Asked again at each answer, the
    daemon read its songs' headers without a pause for as long as it played,
    and no album after it was filed.

Every wait is for an event, with a ceiling (deskwalk.py's).
build-native/zyperos must be built (make native)."""
import importlib.machinery
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / 'build-native/zyperos'
ARTIST = 'The Stand-ins'
ALBUMS = ('First Light', 'Night Drive', 'Quiet Hours')
# The asks one album may take: the first, one lost to the wait for a song (the
# launcher asks again after five seconds), and one after each scan
ASKS = 3
fails = []


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)
    return ok


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(mod)
    return mod


walk = module('deskwalk', ROOT / 'tools/deskwalk.py')
mq = module('mp4quit_check', ROOT / 'tools/mp4quit-check.py')


class Daemon(mq.Daemon):
    """...which says who a folder is by, once `tells`"""

    def __init__(self, *a):
        self.tells, self.asked, self.all_filed = False, [], lambda: False
        super().__init__(*a)

    def answer(self, d):
        self.send(f'ARTIST\tdir={d}\tname={ARTIST}')

    def command(self, line):
        if line.split('\t')[0] != 'ARTIST':
            super().command(line)
            return
        with self.lock:
            d = line.split('dir=', 1)[1]
            self.asked.append((d, self.all_filed()))
            if self.tells:
                self.answer(d)

    def tell(self):
        with self.lock:
            last, self.asked, self.tells = self.asked[-1:], [], True
            for d, _ in last:
                self.answer(d)


def main():
    if not BINARY.is_file():
        print('check-mp4file: build-native/zyperos missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-mp4file-'))
    short = Path(tempfile.gettempdir())
    card, flags, logp = tmp / 'card', tmp / 'flags', tmp / 'log'
    msock, dsock = (short / f'zyf-{k}-{os.getpid()}.sock' for k in 'md')
    cdir = short / f'zyf-c-{os.getpid()}'
    cdir.mkdir(mode=0o700, exist_ok=True)
    flags.mkdir()
    rs.media_card(card)
    desk.card_sounds(card)
    music = card / 'Music'
    shutil.rmtree(music)
    for al in ALBUMS:
        (music / al).mkdir(parents=True)
        for t in ('01 First Light.mp3', '02 Open Road.mp3', '03 Home Again.mp3'):
            (music / al / t).touch()
    mq.no_song_popup(card)
    subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=desk.card_env(card, None), check=True,
                   stdout=subprocess.DEVNULL)
    daemon = Daemon(str(msock), str(music / 'none.mp3'))
    daemon.state = 'stopped'
    env = desk.card_env(card, None)
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
               ZYPEROS_DESK_SOCK=str(dsock), ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_CTL_DIR=str(cdir),
               ZYPEROS_MP4_SOCKET=str(msock), ZYPEROS_EQ_FILE=str(tmp / 'eq'))
    env.pop('ZYPEROS_HEADLESS', None)

    def count(text):
        return walk.drawn_lines(logp.read_text(errors='replace')).count(text)

    def key(k):
        walk.ask(dsock, f'press {k}')
        walk.ask(dsock, f'release {k}')

    def to(k, text):
        """`k`, and `text` drawn after it"""
        was = count(text)
        key(k)
        return check(walk.until(lambda: count(text) > was), f'{k.upper()}: "{text}" drawn')

    def filed(al):
        return (music / ARTIST / al).is_dir() and not (music / al).exists()

    p = None
    try:
        with open(logp, 'w') as out:
            p = subprocess.Popen([str(BINARY), '--device', 'pixel2'], env=env, stdout=out, stderr=subprocess.STDOUT)
        ok = check(walk.until(lambda: dsock.exists() and count('Open games') > 0), 'the home drawn')
        ok = ok and to('select', 'MP4 / Library')
        if ok:
            key('down')
            key('down')
        ok = ok and to('a', 'Grid') and to('a', 'Open Road') and to('a', 'Pause')
        ok = ok and check(walk.until(lambda: daemon.plays()), 'a song plays')
        if ok:
            kept = Path(daemon.plays()[-1]).parent.name
            others = [al for al in ALBUMS if al != kept]
            # The first the launcher asks about, so the others wait behind it
            ok = check(kept == ALBUMS[0], f'...of the first album straight in Music/ ({kept})')
        if ok:
            key('menu')
            ok = check(walk.until(lambda: walk.ask(dsock, 'state').get('screen') == 'MP4'), 'MENU: MP4\'s menu')
        ok = ok and to('x', 'Open games')
        if ok:
            here = str(music / kept)
            daemon.all_filed = lambda: all(filed(al) for al in others)
            daemon.tell()
            check(walk.until(daemon.all_filed), f'{" and ".join(others)} filed while it plays')
            check((music / kept).is_dir(), f'{kept} where its songs play from')
            check(walk.until(lambda: (here, True) in daemon.asked),
                  'the shelf read again with them moved')
            n = sum(d == here for d, _ in daemon.asked)
            check(n <= ASKS, f'{kept} asked about {n} times, {ASKS} at the most')
    except (OSError, ValueError) as e:
        check(False, f'the launcher answered its socket ({e})')
    finally:
        if p and p.poll() is None:
            p.kill()
            p.wait()
        daemon.close()
        if dsock.exists():
            dsock.unlink()
        shutil.rmtree(cdir, ignore_errors=True)
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-mp4file: {len(fails)} failed (log and card in {tmp})')
        return 1
    print('ok: an album MP4 plays from stays, the others are filed under their artists')
    return 0


if __name__ == '__main__':
    sys.exit(main())
