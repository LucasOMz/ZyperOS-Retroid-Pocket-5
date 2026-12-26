#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""SDL2's part of a port's save states does nothing in a program nobody saves.

    python3 tools/sdl-states-check.py

plastron's board/zyperos/patches/sdl2/0008 has SDL let go of the display, GL
and the pads when the helper outside a port (tools/portstate.c) asks, and take
them back. SDL is in every port, in the launcher and in Diatom, and only a
port with save states is started by that helper. From the patch alone, no SDL
source and no build of it:
  - each hunk holds as many lines as its header says;
  - SDL's own files keep every line but one, a context's cast, written with
    and without a helper; what is added to them is includes, one call at the
    video's start and blocks behind `zy_state_on` or `zy_state_r >= 0`; what
    KMSDRM's two files get is new functions that only the new files call;
  - the new files are compiled only with KMSDRM and EGL, and without them
    every name SDL's files use is an empty macro;
  - ZY_StateInit, cut out and run: with no ZY_STATE_FDS, an empty one, one
    that is no pair, or one whose pipes are closed, both flags stay off and no
    part is registered; with two open pipes they are on, once. With the helper
    gone (`zy_state_r` -1 again) `zy_state_on` stays, as the port may hold a
    context that was made anew;
  - the check of the blocks is tried on a patch with one call outside one,
    and has to find it.
"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATCH = os.path.join(ROOT, "plastron", "buildroot", "board", "zyperos", "patches", "sdl2",
                     "0008-video-let-go-of-the-display-for-a-save-state.patch")
OWN = ("src/events/SDL_events.c", "src/video/SDL_egl.c", "src/video/SDL_video.c")
KMS = ("src/video/kmsdrm/SDL_kmsdrmrotate.c", "src/video/kmsdrm/SDL_kmsdrmvideo.c")
NEW = ("src/video/SDL_zyglstate.c", "src/video/SDL_zystate.c")
HEAD = "src/video/SDL_zystate.h"
WITH = "#if SDL_VIDEO_DRIVER_KMSDRM && SDL_VIDEO_OPENGL_EGL"
CAST = "    EGLContext egl_context = (EGLContext)context;"
CAST_NEW = "    EGLContext egl_context = (EGLContext)(zy_state_on ? ZY_StateReal(context) : context);"

HARNESS = r"""
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
typedef struct { const char *name; int order; void *ctx; void *can, *let_go, *take_back; } ZY_StatePart;
int zy_state_on = 0, zy_state_r = -1;
static int wfd = -1, inited, nparts;
static int ZY_StateAdd(const ZY_StatePart *p) { (void)p; nparts++; return 0; }
#define gl_can NULL
#define gl_letgo NULL
#define gl_back NULL
#define kms_can NULL
#define kms_letgo NULL
#define kms_back NULL
#define in_can NULL
#define in_letgo NULL
#define in_back NULL
%s
int main(int argc, char **argv)
{
    int a[2], b[2]; char l[32];
    if (argc > 1) setenv("ZY_STATE_FDS", argv[1], 1); else unsetenv("ZY_STATE_FDS");
    if (argc > 2) {
        if (pipe(a) || pipe(b)) return 9;
        snprintf(l, sizeof l, "%%d,%%d", a[0], b[1]);
        setenv("ZY_STATE_FDS", l, 1);
    }
    ZY_StateInit();
    ZY_StateInit();
    printf("%%d %%d %%d %%d\n", zy_state_on, zy_state_r >= 0, wfd >= 0, nparts);
    return 0;
}
"""

failures = []


def fail(msg):
    failures.append(msg)
    print("  FAIL: " + msg)


def files(patch):
    """{path: [(sign, line), ...]}, each hunk's counts held to its header"""
    out, path, lines, i = {}, None, patch.split("\n"), 0
    while i < len(lines):
        if lines[i].startswith("+++ b/"):
            path = lines[i][6:].split("\t")[0]
            out[path] = []
        m = re.match(r"@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@", lines[i])
        i += 1
        if not m:
            continue
        old, new = (int(n) if n else 1 for n in m.groups())
        while old > 0 or new > 0:
            line = lines[i] if i < len(lines) else "?"
            if line[:1] not in (" ", "+", "-"):
                fail("%s: a hunk shorter than its header says; the patch would not apply" % path)
                break
            old -= line[0] != "+"
            new -= line[0] != "-"
            out[path].append((line[0], line[1:]))
            i += 1
        out[path].append((" ", ""))
    return out


def loose(lines):
    """What SDL's own file does in a program with no helper: added lines that are not behind a flag"""
    out, depth = [], 0
    for sign, line in lines:
        if sign == "-":
            if line != CAST:
                out.append("takes out: " + line.strip())
            continue
        if sign != "+" or not line.strip():
            continue
        if depth:
            depth += line.count("{") - line.count("}")
        elif re.match(r"\s*if \(zy_state_(on|r >= 0)\) \{$", line):
            depth = 1
        elif not (re.match(r'#include "(\.\./video/)?SDL_zystate\.h"$', line)
                  or line in (CAST_NEW, "    ZY_StateInit();")):
            out.append(line.strip())
    if depth:
        out.append("a block that does not end")
    return out


def main():
    print("check-sdl-states: a port's save states in SDL2, for a program nobody saves")
    with open(PATCH) as f:
        got = files(f.read())
    for path in OWN + KMS + NEW + (HEAD,):
        if path not in got:
            fail("the patch does not change " + path)
    if failures:
        return 1
    for path in OWN:
        bad = loose(got[path])
        for line in bad:
            fail("%s, without a helper: %s" % (path, line))
        if not bad:
            print("  ok: %s is as SDL has it without a helper" % path[4:])
    if not loose(got[OWN[0]] + [("+", "    ZY_StatePump();")]):
        fail("a call behind no flag is not found")
    if sum(line == "    ZY_StateInit();" for p in OWN for _, line in got[p]) != 1:
        fail("ZY_StateInit is not called once")
    for path in KMS:
        if any(s == "-" for s, _ in got[path]):
            fail("%s loses a line" % path)
        text = "\n".join(line for s, line in got[path] if s == "+")
        for name in re.findall(r"^\w[^\n;(]*?\*?(\w+)\([^;]*?\)\n\{", text, re.M):
            if not re.match(r"ZY_(Kms|Rotator)", name):
                fail("%s gets a function that is not the states': %s" % (path, name))
    for path in NEW:
        code = [line for s, line in got[path] if s == "+"]
        if code[:2] != ['#include "../SDL_internal.h"', WITH] or not code[-1].startswith("#endif"):
            fail("%s is compiled without KMSDRM too" % path)
    head = "\n".join(line for s, line in got[HEAD] if s == "+")
    if WITH not in head or "#else" not in head:
        fail("SDL_zystate.h has nothing for an SDL without KMSDRM")
    else:
        used = {n for p in OWN for s, line in got[p] if s == "+" for n in re.findall(r"\b(?:ZY_\w+|zy_\w+)", line)}
        for name in sorted(used):
            if not re.search(r"^#define %s\b" % name, head.split("#else")[1], re.M):
                fail("an SDL without KMSDRM has no %s" % name)
    m = re.search(r"^void ZY_StateInit\(void\)\n\{.*?^\}\n",
                  "\n".join(line for s, line in got["src/video/SDL_zystate.c"] if s == "+"), re.M | re.S)
    if not m:
        fail("no ZY_StateInit in SDL_zystate.c")
        return 1
    with tempfile.TemporaryDirectory() as d:
        src, exe = os.path.join(d, "t.c"), os.path.join(d, "t")
        with open(src, "w") as f:
            f.write(HARNESS % m.group(0))
        cc = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-o", exe, src],
                            capture_output=True, text=True)
        if cc.returncode:
            fail("ZY_StateInit does not build: " + cc.stderr)
        else:
            for what, args, want in (("no ZY_STATE_FDS", [], "0 0 0 0"), ("an empty one", [""], "0 0 0 0"),
                                     ("no pair", ["7"], "0 0 0 0"), ("closed pipes", ["207,208"], "0 0 0 0"),
                                     ("a helper's pipes", ["x", "y"], "1 1 1 3")):
                said = subprocess.run([exe] + args, capture_output=True, text=True).stdout.strip()
                if said != want:
                    fail("%s: on, asks, answers, parts are %s, not %s" % (what, said, want))
                else:
                    print("  ok: %s: %s" % (what, "off, nothing registered" if want[0] == "0" else "on, once"))
    if failures:
        print("check-sdl-states: %d failed" % len(failures))
        return 1
    print("check-sdl-states: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
