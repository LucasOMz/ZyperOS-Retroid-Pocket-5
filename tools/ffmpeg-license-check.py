#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""No image's FFmpeg has a part under the GPL (a part of make check-zyvideo):

    python3 tools/ffmpeg-license-check.py [ROOT]

An app links libzyvideo.so.1 and through it the image's FFmpeg, and keeps the
license it has only while FFmpeg is under the LGPL. What a program of the
system's own links for itself is another matter: x264 (GPL) may be in the
image, as a package and a row in its list, linked by the program that needs
it. So this holds exactly:

  - nothing the images are configured with turns on FFmpeg's GPL or nonfree
    parts: every config and fragment, not the defconfigs alone (the Pixel
    2's FFmpeg is in board/zyperos/zyperos.config), what a package selects,
    and options given to its configure by hand;
  - FFmpeg is not told to use libx264 or libx265, which need them;
  - each released handheld's package list, made from its build's own
    manifest, says LGPL for FFmpeg;
  - libzyvideo links no x264 or x265 of its own.

Then it puts each fault, and x264 as a program's own, into a copy and looks
that the first are found and the last is not."""
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(HERE, "tools"))
from plastron_flavors import released_boards  # noqa: E402

TURNED_ON = re.compile(r"BR2_PACKAGE_FFMPEG_(GPL|NONFREE)\s*=\s*\"?y|(select|imply)\s+BR2_PACKAGE_FFMPEG_(GPL|NONFREE)\b|"
                       r"--enable-(gpl|nonfree|libx26[45])\b")
ROW = re.compile(r"^\| ffmpeg \| [^|]* \| ([^|]*) \|", re.M)


def faults(root, boards):
    found, read = [], 0
    br = os.path.join(root, "plastron", "buildroot")
    for top in (br, os.path.join(root, "plastron", "scripts")):
        for folder, _, names in os.walk(top):
            for name in names:
                path = os.path.join(folder, name)
                if name.endswith((".md", ".patch")) or os.path.islink(path):
                    continue
                try:
                    with open(path, encoding="utf-8") as f:
                        lines = f.read().split("\n")
                except UnicodeDecodeError:
                    continue
                read += 1
                for n, line in enumerate(lines, 1):
                    if TURNED_ON.search(line.split("#", 1)[0]):
                        found.append("%s:%d: %s" % (os.path.relpath(path, root), n, line.strip()))
    for board in boards:
        with open(os.path.join(br, "board", board, "third-party-packages.md"), encoding="utf-8") as f:
            row = ROW.search(f.read())
        if not row or not row.group(1).startswith("LGPL-") or re.search(r"(?<!L)GPL", row.group(1)):
            found.append("board/%s/third-party-packages.md: FFmpeg's license is %s" % (board, row.group(1) if row else "not there"))
    with open(os.path.join(root, "mk", "cross.mk"), encoding="utf-8") as f:
        rule = re.search(r"^\$\(BUILD\)/libzyvideo\.so\.1:.*?(?=^$)", f.read(), re.M | re.S)
    if not rule or re.search(r"x26[45]", rule.group(0), re.I):
        found.append("mk/cross.mk: libzyvideo.so.1 has no rule, or links x264 or x265")
    return found, read


def add(path, text):
    with open(path, "a", encoding="utf-8") as f:
        f.write(text)


def swap(path, a, b):
    with open(path, encoding="utf-8") as f:
        s = f.read()
    assert a in s, (path, a)
    with open(path, "w", encoding="utf-8") as f:
        f.write(s.replace(a, b))


def proof(boards):
    """What this says of a copy with one thing changed"""
    br = os.path.join("plastron", "buildroot")
    bad = {
        "the option in a fragment": lambda r: add(os.path.join(r, br, "board/zyperos/zyperos.config"), "\nBR2_PACKAGE_FFMPEG_GPL=y\n"),
        "the option in a defconfig": lambda r: add(os.path.join(r, br, "configs/brick_defconfig"), "\nBR2_PACKAGE_FFMPEG_NONFREE=y\n"),
        "a package that selects it": lambda r: add(os.path.join(r, br, "package/zyperos/Config.in"), "\tselect BR2_PACKAGE_FFMPEG_GPL\n"),
        "configure's own word": lambda r: add(os.path.join(r, br, "external.mk"), "\nFFMPEG_CONF_OPTS += --enable-gpl --enable-libx264\n"),
        "a list that says GPL": lambda r: swap(os.path.join(r, br, "board/px2/third-party-packages.md"), "| LGPL-2.1+, libjpeg license |",
                                               "| LGPL-2.1+, libjpeg license, GPL-2.0+ |"),
        "x264 in libzyvideo": lambda r: swap(os.path.join(r, "mk/cross.mk"), "$(SDK_VIDEO_SRC) $(BUILD)/libzyper.so.1 -lavcodec",
                                             "$(SDK_VIDEO_SRC) $(BUILD)/libzyper.so.1 -lx264 -lavcodec"),
    }

    def own(r):
        add(os.path.join(r, br, "package/zyperos/Config.in"), "\tselect BR2_PACKAGE_X264 # one program's\n")
        add(os.path.join(r, br, "external.mk"), "\nX264_CONF_OPTS += --bit-depth=8\n# FFmpeg without --enable-gpl\n")
        for b in boards:
            add(os.path.join(r, br, "board", b, "third-party-packages.md"), "| x264 | 1 | GPL-2.0+ | https://example.com |\n")

    wrong = []
    with tempfile.TemporaryDirectory() as tmp:
        base = os.path.join(tmp, "base")
        for part in (br, "plastron/scripts"):
            shutil.copytree(os.path.join(HERE, part), os.path.join(base, part), symlinks=True,
                            ignore=lambda d, names: [n for n in names if os.path.isfile(os.path.join(d, n)) and
                                                     os.path.getsize(os.path.join(d, n)) > 1 << 20])
        os.makedirs(os.path.join(base, "mk"))
        shutil.copy(os.path.join(HERE, "mk", "cross.mk"), os.path.join(base, "mk"))
        for i, (what, change) in enumerate([*bad.items(), ("", own)]):
            root = os.path.join(tmp, str(i))
            shutil.copytree(base, root, symlinks=True)
            change(root)
            n = len(faults(root, boards)[0])
            if what and n != 1:
                wrong.append("%s: %d faults found, not 1" % (what, n))
            if not what and n:
                wrong.append("x264 linked by a program of the system's own is called a fault: %s" % faults(root, boards)[0])
            shutil.rmtree(root)
    return wrong


def main():
    boards = sorted(released_boards())
    found, read = faults(sys.argv[1] if len(sys.argv) > 1 else HERE, boards)
    for line in found:
        print("  FAIL FFmpeg with a part under the GPL: " + line)
    wrong = [] if found else proof(boards)
    for line in wrong:
        print("  FAIL this check itself: " + line)
    if found or wrong:
        return 1
    print("  ok   no image's FFmpeg has a part under the GPL (%d files of plastron, %d handhelds' lists), so an app keeps its own license" %
          (read, len(boards)))
    print("  ok   which is said of the option in a fragment, a select, configure's own word, a list and a link, and not of x264 in a program of the system's")
    return 0


if __name__ == "__main__":
    sys.exit(main())
