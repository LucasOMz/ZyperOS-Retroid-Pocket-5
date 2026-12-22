#!/usr/bin/env python3
"""check-share-screens: Share Games' screens in the real launcher, both ends,
with no handheld (src/share_screen.h).

The launcher (build-native/zyperos, make native) runs in desk mode's dummy
window as the Pixel 2, and the other handheld is check-share's stand-in on
this computer's loopback: build-native/share-serve the one that receives,
build-native/share-send the one that sends, each over a scratch card
(tools/share-check.py). ZYPEROS_DESK_SHARE names the loopback as the
network the launcher is on; this computer's own Wi-Fi is never touched.

  - the launcher sends: on the Game Boy Advance's shelf, X on Moss Knight,
    Send to a Handheld, Send To with the other one listed by its name, A;
    the other one sees the game as new and takes it; the page ends on "Sent
    to Brick 0C11" and the game, its cover and its video are on the other
    card byte for byte;
  - the launcher receives: on its home, the other one's offer opens over it
    ("Games from Pixel 2 7F2A"), the cursor on Not Now; Right, A (Take
    Them); the page ends on "1 game is in", the files are on its card byte
    for byte, and the game is on its shelf;
  - plain files and folders (the Files app's Send to a Handheld): the
    launcher sends a folder and a file of its card (--share-send), which
    land in the other card's Received byte for byte; and it receives the
    same from the other one ("Files from Pixel 2 7F2A", "2 items are in")
    into its own Received.

Every wait is for an event, never a time or a count of frames
(tools/deskwalk.py). The launcher's own server takes one of File Transfer's
ports (80, 8080, 8081), as check-xferopen's does.

    python3 tools/share-screens-check.py          (make check-share-screens)
    python3 tools/share-screens-check.py --binary PATH    another launcher's walk
    python3 tools/share-screens-check.py --shots DIR      a picture at each step
"""
import argparse
import importlib.machinery
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import deskwalk as dw  # noqa: E402

GBA = 'Game Boy Advance'
FILES = ('Moss Knight.gba', '.media/Moss Knight.png', '.media/Moss Knight.mp4')
fails = []


def check(ok, what):
    print(('  ok   ' if ok else '  FAIL ') + what)
    if not ok:
        fails.append(what)


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    m = importlib.util.module_from_spec(spec)
    loader.exec_module(m)
    return m


def launcher_card(card, rs, desk):
    """A card the launcher starts on: its systems, its folders, File
    Transfer's page (the share's server is File Transfer's) and the sounds"""
    rs.card_dirs(card)
    shutil.copytree(ROOT / 'res/web', card / 'web')
    for folder in ('Saves', 'Bios', 'shared/.zyperos'):
        (card / folder).mkdir(parents=True, exist_ok=True)
    desk.card_sounds(card)


def start(binary, env, tmp, name, extra=()):
    sock = Path(tempfile.gettempdir()) / f'zyshare-{os.getpid()}-{name}.sock'
    sock.unlink(missing_ok=True)
    log = tmp / f'{name}.log'
    # Desk mode in SDL's dummy window, as every desk mode check runs it: no
    # window or sound on the computer, desk mode on anyway (src/device/desk.c)
    e = dict(env, ZYPEROS_DESK_SOCK=str(sock), SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
             ZYPEROS_DESK_FORCE='1')
    e.pop('ZYPEROS_HEADLESS', None)
    subprocess.run([str(binary), '--set', 'tour.done=1'], env=e, check=True, stdout=subprocess.DEVNULL)
    proc = subprocess.Popen([str(binary), '--device', 'pixel2', *extra], env=e, stdout=open(log, 'w'),
                            stderr=subprocess.STDOUT)
    return dw.Walk(sock, proc, log), sock


def stop(w, sock):
    if w.proc.poll() is None:
        w.proc.kill()
    w.proc.wait()
    sock.unlink(missing_ok=True)


def shot(w, shots, name):
    if shots:
        dw.ask(w.sock, f'shot {shots / (name + ".png")}')


def same(a, b, sc):
    """The game's three files on card `b` as on card `a`, byte for byte"""
    return all((b / 'Roms' / GBA / f).is_file() and
               sc.sha(a / 'Roms' / GBA / f) == sc.sha(b / 'Roms' / GBA / f) for f in FILES)


def sends(binary, tmp, rs, desk, sc, shots):
    print('the launcher sends a game to another handheld:')
    a, b = tmp / 'send-here', tmp / 'send-there'
    launcher_card(a, rs, desk)
    sc.put(a / 'Roms' / GBA / FILES[0], 300_000)
    sc.put(a / 'Roms' / GBA / FILES[1], 4_000)
    sc.put(a / 'Roms' / GBA / FILES[2], 90_000)
    sc.card_b(b)
    net = {'ZYPEROS_SHARE_PORT': str(sc.free_port())}
    serve = sc.Proc([str(sc.SERVE), str(b), str(a / 'web'), 'Brick 0C11'], dict(os.environ, **net))
    check(bool(serve.until(lambda l, blk: l == 'ready')), 'the other one is on its home')
    w, sock = start(binary, dict(desk.card_env(a, None), ZYPEROS_DESK_SHARE='127.0.0.1', **net), tmp, 'sends')
    try:
        ok = w.up('systems') and w.to('right', 'GBA', 'systems', most=24) and w.step('a', 'games', 'Moss Knight')
        check(ok, "the Game Boy Advance's shelf, on Moss Knight")
        check(w.step('x', 'Moss Knight') and w.to('down', 'Send to a Handheld', 'Moss Knight', most=16),
              "X: its details have Send to a Handheld")
        rows = w.rows(most=20)
        at = rows.index('Send to a Handheld') if 'Send to a Handheld' in rows else -1
        check(at >= 0 and rows[(at + 1) % len(rows)] == 'Delete Game', f'before Delete Game ({", ".join(rows)})')
        check(w.to('down', 'Send to a Handheld', 'Moss Knight', most=16) and
              w.step('a', 'Send To', 'Brick 0C11'), 'A: Send To lists the other one by its name')
        shot(w, shots, 'send-to')
        w.press('a')
        block = serve.until(lambda l, blk: l is None and any(x.startswith('stage\tasking') for x in blk), 30)
        rows = sc.rows_of(block or [])
        check(rows.get('Moss Knight', ('',))[0] == 'new', f"A: the other one is asked, the game new to it: {rows}")
        shot(w, shots, 'asking')
        serve.say('take')
        check(dw.until(lambda: w.at('Sent to Brick 0C11') or w.proc.poll() is not None) and w.proc.poll() is None,
              f"its Take Them: the page ends on Sent to Brick 0C11 ({w.state().get('screen')})")
        shot(w, shots, 'sent')
        check(same(a, b, sc), 'the game, its cover and its video are on the other card byte for byte')
        landed = serve.until(lambda l, blk: bool(l) and l.startswith('landed\t'), 10)
        check(bool(landed) and landed[-1].split('\t')[1:] == [GBA, f'roms/{GBA}', FILES[0]],
              f'and on its shelf there: {landed and landed[-1]}')
        check(w.step('b', 'Moss Knight', 'Send to a Handheld'), 'B: back on the details, on the row')
    finally:
        stop(w, sock)
        serve.stop()


def receives(binary, tmp, rs, desk, sc, shots):
    print('the launcher receives a game from another handheld:')
    a, b = tmp / 'recv-there', tmp / 'recv-here'
    sc.card_a(a)
    launcher_card(b, rs, desk)
    # A game of its own, so the shelf the new one lands on is on its home
    sc.put(b / 'Roms' / GBA / 'Coral Bay.gba', 100_000)
    net = {'ZYPEROS_SHARE_PORT': str(sc.free_port())}
    w, sock = start(binary, dict(desk.card_env(b, None), ZYPEROS_DESK_SHARE='127.0.0.1', **net), tmp, 'receives')
    send = None
    try:
        check(w.up('systems'), 'its home')
        send = sc.Proc([str(sc.SEND), str(a), 'Pixel 2 7F2A', '127.0.0.1', sc.GAMES['moss']],
                       dict(os.environ, **net))
        near = send.until(lambda l, blk: bool(l) and l.startswith('near\t'))
        check(bool(near) and near[-1].split('\t')[1].startswith('Pixel 2 '),
              f'the other one finds it by its name: {near and near[-1]}')
        check(dw.until(lambda: w.at('Games from Pixel 2 7F2A') or w.proc.poll() is not None) and
              w.at('Games from Pixel 2 7F2A', 'Not Now'),
              f"the offer opens over the home, the cursor on Not Now ({w.state().get('screen')}, "
              f"{w.state().get('focus')})")
        shot(w, shots, 'offer')
        check(w.step('right', 'Games from Pixel 2 7F2A', 'Take Them'), 'Right: Take Them')
        w.press('a')
        check(dw.until(lambda: w.at('1 game is in') or w.proc.poll() is not None) and w.proc.poll() is None,
              f"A: the page ends on 1 game is in ({w.state().get('screen')})")
        shot(w, shots, 'received')
        check(same(a, b, sc), 'the game, its cover and its video are on its card byte for byte')
        end = send.until(lambda l, blk: bool(l) and l.startswith('end\t'), 20)
        check(bool(end) and end[-1] == 'end\tdone', f'the other one sent it all: {end and end[-1]}')
        check(w.step('b', 'systems'), 'B: the home again')

        def on_shelf():
            return w.to('right', 'GBA', 'systems', most=24) and w.step('a', 'games') and \
                (w.to('right', 'Moss Knight', 'games', most=3) or (w.step('b', 'systems') and False))
        check(dw.until(on_shelf), "the game is on the Game Boy Advance's shelf")
    finally:
        stop(w, sock)
        if send:
            send.stop()


ITEMS = ('Trip/a.png', 'Trip/Day 2/b.png', 'notes.txt')


def items_card(card, sc):
    """A folder of the player's own at the card's top, with a folder in it,
    and a file beside it: no place among File Transfer's roots, so they land
    in the other card's Received"""
    sc.put(card / ITEMS[0], 40_000)
    sc.put(card / ITEMS[1], 25_000)
    sc.put(card / ITEMS[2], 3_000)


def items_same(a, b, sc):
    return all((b / 'Received' / f).is_file() and sc.sha(a / f) == sc.sha(b / 'Received' / f) for f in ITEMS)


def sends_files(binary, tmp, rs, desk, sc, shots):
    print('the launcher sends a folder and a file to another handheld:')
    a, b = tmp / 'files-here', tmp / 'files-there'
    launcher_card(a, rs, desk)
    # A game, so the home is a home of shelves
    sc.put(a / 'Roms' / GBA / 'Coral Bay.gba', 100_000)
    items_card(a, sc)
    sc.card_b(b)
    paths = tmp / 'send.txt'
    paths.write_text(f"{a / 'Trip'}\n{a / 'notes.txt'}\n")
    net = {'ZYPEROS_SHARE_PORT': str(sc.free_port())}
    serve = sc.Proc([str(sc.SERVE), str(b), str(a / 'web'), 'Brick 0C11'], dict(os.environ, **net))
    check(bool(serve.until(lambda l, blk: l == 'ready')), 'the other one is on its home')
    w, sock = start(binary, dict(desk.card_env(a, None), ZYPEROS_DESK_SHARE='127.0.0.1', **net), tmp, 'sends-files',
                    ['--share-send', str(paths)])
    try:
        check(dw.until(lambda: w.at('Send To', 'Brick 0C11') or w.proc.poll() is not None) and w.proc.poll() is None,
              f"Send To opens over the home and lists the other one ({w.state().get('screen')})")
        w.press('a')
        block = serve.until(lambda l, blk: l is None and any(x.startswith('stage\tasking') for x in blk), 30)
        rows = sc.items_of(block or [])
        check(rows.get('Trip', ('',))[0] == 'new' and rows.get('Trip', ('', 0, ''))[2] == 'received' and
              rows.get('notes.txt', ('',))[0] == 'new', f'A: the other one is asked, two items for its Received: {rows}')
        shot(w, shots, 'asking-items')
        serve.say('take')
        check(dw.until(lambda: w.at('Sent to Brick 0C11') or w.proc.poll() is not None) and w.proc.poll() is None,
              f"its Take Them: the page ends on Sent to Brick 0C11 ({w.state().get('screen')})")
        shot(w, shots, 'sent-items')
        check(items_same(a, b, sc), "the folder, the folder in it and the file are in the other card's Received "
              'byte for byte')
        check(w.step('b', 'systems'), 'B: the home again')
    finally:
        stop(w, sock)
        serve.stop()


def receives_files(binary, tmp, rs, desk, sc, shots):
    print('the launcher receives a folder and a file from another handheld:')
    a, b = tmp / 'files-from', tmp / 'files-to'
    sc.card_a(a)
    items_card(a, sc)
    launcher_card(b, rs, desk)
    sc.put(b / 'Roms' / GBA / 'Coral Bay.gba', 100_000)
    net = {'ZYPEROS_SHARE_PORT': str(sc.free_port())}
    w, sock = start(binary, dict(desk.card_env(b, None), ZYPEROS_DESK_SHARE='127.0.0.1', **net), tmp, 'receives-files')
    send = None
    try:
        check(w.up('systems'), 'its home')
        send = sc.Proc([str(sc.SEND), str(a), 'Pixel 2 7F2A', '127.0.0.1', 'path=Trip', 'path=notes.txt'],
                       dict(os.environ, **net))
        check(dw.until(lambda: w.at('Files from Pixel 2 7F2A') or w.proc.poll() is not None) and
              w.at('Files from Pixel 2 7F2A', 'Not Now'),
              f"the offer says Files from, the cursor on Not Now ({w.state().get('screen')}, "
              f"{w.state().get('focus')})")
        shot(w, shots, 'offer-files')
        check(w.step('right', 'Files from Pixel 2 7F2A', 'Take Them'), 'Right: Take Them')
        w.press('a')
        check(dw.until(lambda: w.at('2 items are in') or w.proc.poll() is not None) and w.proc.poll() is None,
              f"A: the page ends on 2 items are in ({w.state().get('screen')})")
        shot(w, shots, 'received-items')
        check(items_same(a, b, sc), 'they are in its Received byte for byte')
        end = send.until(lambda l, blk: bool(l) and l.startswith('end\t'), 20)
        check(bool(end) and end[-1] == 'end\tdone', f'the other one sent it all: {end and end[-1]}')
        check(w.step('b', 'systems'), 'B: the home again')
    finally:
        stop(w, sock)
        if send:
            send.stop()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--binary', default=str(ROOT / 'build-native/zyperos'))
    ap.add_argument('--shots', type=Path, help='a folder for a picture of the panel at each step')
    args = ap.parse_args()
    binary = Path(args.binary)
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    sc = module('share_check', ROOT / 'tools/share-check.py')
    for tool in (binary, sc.SERVE, sc.SEND):
        if not tool.is_file():
            print(f'check-share-screens: {tool} missing (make native, make check-share)')
            return 1
    shots = args.shots.resolve() if args.shots else None
    if shots:
        shots.mkdir(parents=True, exist_ok=True)
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-share-screens-'))
    sends(binary, tmp, rs, desk, sc, shots)
    receives(binary, tmp, rs, desk, sc, shots)
    sends_files(binary, tmp, rs, desk, sc, shots)
    receives_files(binary, tmp, rs, desk, sc, shots)
    if fails:
        print(f'check-share-screens: {len(fails)} failed (logs in {tmp})')
        return 1
    shutil.rmtree(tmp, ignore_errors=True)
    print('ok: Share Games in the real launcher sends and receives a game, and a folder and a file, byte for byte')
    return 0


if __name__ == '__main__':
    sys.exit(main())
