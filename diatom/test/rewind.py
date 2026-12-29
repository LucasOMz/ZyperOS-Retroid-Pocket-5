"""Rewind end to end against the stub core: its key held and let go, on the
script's pad and the test clock (port/desktop.c), and what the core ran
written down by the stub (STUBCORE_INPUT_LOG, a frame's number and its pad).

  - held for two seconds and let go, the game plays on from earlier, one
    frame after another, and the core never sees SELECT, L2 or Y
  - R2 under it goes forward again: it lands later than it would have
  - Y goes back to the frame the rewind began at
  - with no RUN rewind= nothing is kept and SELECT+L2 is the game's

Needs build/desktop (diatom and stubcore.so) and SKIPS without it, as
check-hotkeys does. SDL's dummy drivers: no window, no sound.

    python3 test/rewind.py
"""
import os, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, f"{ROOT}/../tools")
import scratch  # noqa: E402
BIN = f"{ROOT}/build/desktop/diatom"
STUB = f"{ROOT}/build/desktop/stubcore.so"
if not (os.path.exists(BIN) and os.path.exists(STUB)):
    print("skipped: no build/desktop/diatom and stubcore.so (make; make stub)")
    sys.exit(0)

TMP = scratch.folder("diatom-rewind-")
SELECT, L2, R2, Y = 1 << 2, 1 << 12, 1 << 13, 1 << 1      # the RetroPad's
fails = []
def check(name, ok, got=None):
    print(("  ok   " if ok else "  FAIL ") + name + ("" if ok else f"\n         got  {got}"))
    if not ok: fails.append(name)

def run(tag, script, rewinds, frames, words="rewind=30\thotkeys=rewind:l2"):
    """A game under `script` until `rewinds` of them are over and the stub has
    run past `frames`. Its frames as (number, pad), and Diatom's log."""
    sock, out, log = f"{TMP}/{tag}.sock", f"{TMP}/{tag}.out", f"{TMP}/{tag}.log"
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software",
               SDL_AUDIODRIVER="dummy", DIATOM_TEST_CLOCK="0",
               DIATOM_INPUT_SCRIPT=script, STUBCORE_INPUT_LOG=log)
    with open(out, "w") as f:
        p = subprocess.Popen([BIN, "--socket", sock, "--save", TMP, "--system", TMP],
                             env=env, stdout=f, stderr=subprocess.STDOUT)
    end = time.time() + 60
    while not os.path.exists(sock) and time.time() < end: time.sleep(0.02)
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(sock)
    s.sendall(f"RUN\tcore={STUB}\t{words}\n".encode())
    text = lambda: open(out, errors="replace").read()
    def ran():
        try: return [tuple(map(int, l.split()[:2])) for l in open(log) if l.endswith("\n")]
        except OSError: return []
    while time.time() < end and p.poll() is None:
        if text().count("rewind held") >= rewinds and len(ran()) > frames: break
        time.sleep(0.02)
    s.sendall(b"STOP\n")
    while time.time() < end and p.poll() is None and "frames in" not in text(): time.sleep(0.02)
    s.sendall(b"QUIT\n")
    try: p.wait(20)
    except subprocess.TimeoutExpired: p.kill()
    return ran(), text()

def jumps(ran):
    """Where the frame number is not the last one's next: (from, to)"""
    return [(a[0], b[0]) for a, b in zip(ran, ran[1:]) if b[0] != a[0] + 1]

# Two seconds back at 60 polls a second, then the same with R2 for its last half
# second (longer, and it would be back where it began, with no jump to see)
ran, text = run("back", "300:select;303:select+l2;423:", 1, 500)
j = jumps(ran)
check("a rewind goes back once", len(j) == 1 and 100 < j[0][0] - j[0][1] < 290 if j else False, (j, text[-600:]))
check("and plays on from there", len(ran) > 500 and ran[-1][0] > (j[0][1] if j else 0) + 100, ran[-1:])
check("the core never saw its keys", not any(b & (SELECT | L2) for _, b in ran), [r for r in ran if r[1]][:5])
check("it landed", "landed in" in text and "FAILED" not in text, text[-600:])

ran, text = run("forward", "300:select;303:select+l2;393:select+l2+r2;423:", 1, 500)
f = jumps(ran)
check("R2 goes forward again", len(f) == 1 and j and j[0][1] + 60 < f[0][1] < f[0][0], (j, f))
check("and the core never saw it", not any(b & R2 for _, b in ran))

ran, text = run("undo", "300:select;303:select+l2;423:;500:select;503:select+l2;530:select+l2+y;532:", 2, 600)
u = jumps(ran)
check("Y goes back to where it began", len(u) == 2 and u[1][1] == u[0][0] + 1, u)
check("undone, it says", "undone in" in text, text[-600:])

ran, text = run("off", "300:select;303:select+l2;363:", 0, 500, "hotkeys=rewind:l2")
check("with none asked for, the game's own", not jumps(ran) and any(b & L2 for _, b in ran) and "rewind held" not in text, jumps(ran))

print(f"rewind: {len(fails)} failed" if fails else "rewind: ok")
sys.exit(bool(fails))
