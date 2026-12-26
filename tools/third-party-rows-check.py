#!/usr/bin/env python3
"""Each handheld's package list (plastron/buildroot/board/<board>/
third-party-packages.md) has a row for every package its config turns on
that any board's list names, or that is plastron's own (its package/
folder):

    make check-third-party-rows

The list is made from a release build's manifest (plastron's
scripts/third-party.py), and release.sh refuses a list that no longer
matches - at the very end of a release (the Smart Pro's lacked dav1d,
usbdrive and zyperos-eq on 2026-11-24). This finds that gap offline: a
package another board's list credits and this board's defconfig enables is
one this board's list must credit too. A board's config is its defconfig and
the changes to it for ZyperOS's image (board/<board>/<board>.config, which
build.sh merges after it), where the R36S's first program is turned on. A
package from elsewhere that no list names yet is the release build's to find."""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BR = os.path.join(ROOT, "plastron", "buildroot")
sys.path.insert(0, os.path.join(ROOT, "tools"))
from plastron_flavors import released_boards  # noqa: E402

# Each board a release builds, with its defconfig: the flavors with
# RELEASE=1 (tools/plastron_flavors.py)
BOARDS = released_boards()


def norm(name):
    return name.strip().lower().replace("_", "-")


def rows(board):
    with open(os.path.join(BR, "board", board, "third-party-packages.md"), encoding="utf-8") as f:
        return {norm(m.group(1)) for m in re.finditer(r"^\| ([^|]+?) \|", f.read(), re.M)} - {"package", "---"}


def configs(board):
    """The defconfig, then the board's own changes to it, where it has some"""
    own = os.path.join("board", board, board + ".config")
    return [os.path.join("configs", BOARDS[board] + "_defconfig")] + [own] * os.path.exists(os.path.join(BR, own))


def turned_on(text, on):
    """What is on after these lines: a later one counts over an earlier"""
    for m in re.finditer(r"^(# )?BR2_PACKAGE_([A-Z0-9_]+)(=y| is not set|=n)$", text, re.M):
        (on.add if m.group(3) == "=y" else on.discard)(norm(m.group(2)))
    return on


def enabled(board):
    on = set()
    for c in configs(board):
        with open(os.path.join(BR, c), encoding="utf-8") as f:
            turned_on(f.read(), on)
    return on


def own():
    """plastron's own packages: no list has to name one first"""
    p = os.path.join(BR, "package")
    return {norm(d) for d in os.listdir(p) if os.path.exists(os.path.join(p, d, d + ".mk"))}


def gaps(on, known, credited):
    return sorted((on & known) - credited)


def self_test():
    """A package only the board's own config turns on, with no row, is found;
    with its row, or turned off there, it is not"""
    on = turned_on("# a comment\nBR2_PACKAGE_ZYSTART=y\nBR2_PACKAGE_ZYSTART_DEVICE=\"r36s\"\n", {"splash"})
    off = turned_on("# BR2_PACKAGE_SPLASH is not set\n", {"splash"})
    return (gaps(on, {"splash", "zystart"}, {"splash"}) == ["zystart"] and
            gaps(on, {"splash", "zystart"}, {"splash", "zystart"}) == [] and off == set())


def main():
    lists = {b: rows(b) for b in BOARDS}
    known = set().union(*lists.values()) | own()
    if not self_test():
        print("  FAIL: the check no longer finds a package that only a board's own config turns on")
        return 1
    bad = 0
    for b in BOARDS:
        for name in gaps(enabled(b), known, lists[b]):
            bad += 1
            print(f"  FAIL: board/{b}/third-party-packages.md has no row for {name}, "
                  f"which {' or '.join(configs(b))} turns on")
    if bad:
        print("run plastron's make third-party after a release build, or add the row as the other boards have it")
        return 1
    print(f"ok: each board's package list credits every listed package its defconfig turns on ({len(known)} names)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
