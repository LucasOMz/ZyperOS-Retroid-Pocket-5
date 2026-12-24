#!/usr/bin/env python3
"""ADD, the home's last card on a new card, Add your games: drawn by this
script on a 32-cell grid, each cell 8 pixels of the 256 one, as the other
placeholders are: a cartridge, ZyperOS's lime disc with a plus over its
corner, and two lime sparkles beside it. It does not move. Original work:
shapes from code, no source image.

    add-card.py OUT_DIR    writes ADD.png and ADD-still.png (256 x 256, the same)
"""
import math
import sys
from pathlib import Path

from PIL import Image

N, CELL = 32, 8
INK = (28, 26, 36, 255)          # the outline, and the plus
SHELL = (132, 136, 146, 255)
SHELL_LIGHT = (176, 180, 190, 255)
SHELL_DARK = (94, 98, 108, 255)
PAPER = (246, 240, 224, 255)     # the label
PURPLE = (138, 111, 192, 255)
BLUE = (91, 143, 214, 255)
LIME = (190, 242, 60, 255)       # ZyperOS's
LIME_DARK = (143, 192, 16, 255)


def fill(g, x0, y0, x1, y1, c):
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            g[y][x] = c


def grid():
    g = [[None] * N for _ in range(N)]
    # The cartridge, its corners rounded, lit at the top and shaded at the foot
    x0, y0, x1, y1 = 5, 3, 21, 27
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            edge_x, edge_y = x in (x0, x1), y in (y0, y1)
            if edge_x and edge_y:
                continue
            g[y][x] = INK if edge_x or edge_y else SHELL_LIGHT if y == y0 + 1 else SHELL_DARK if y == y1 - 1 else SHELL
    for y in (y0 + 2, y0 + 4):                       # the grip's ridges
        fill(g, x0 + 3, y, x1 - 3, y, SHELL_DARK)
    fill(g, 8, 10, 18, 21, INK)                      # the label
    fill(g, 9, 11, 17, 14, PAPER)
    fill(g, 9, 15, 17, 17, PURPLE)
    fill(g, 9, 18, 17, 20, BLUE)
    fill(g, 11, 24, 15, 25, SHELL_DARK)
    # The lime disc over its corner, shaded at its foot, and the plus in ink
    cx, cy = 22, 22
    for y in range(N):
        for x in range(N):
            d = math.hypot(x + .5 - cx, y + .5 - cy)
            if d <= 5.0:
                g[y][x] = LIME_DARK if y + .5 - cy > 2.6 else LIME
            elif d <= 6.1:
                g[y][x] = INK
    fill(g, cx - 3, cy - 1, cx + 2, cy, INK)
    fill(g, cx - 1, cy - 3, cx, cy + 2, INK)
    # The sparkles: new
    for x, y in ((25, 2), (25, 3), (25, 4), (25, 5), (25, 6), (23, 4), (24, 4), (26, 4), (27, 4),
                 (24, 3), (26, 3), (24, 5), (26, 5)):
        g[y][x] = LIME_DARK
    for x, y in ((25, 3), (25, 4), (25, 5), (24, 4), (26, 4)):
        g[y][x] = LIME
    for x, y in ((29, 9), (28, 10), (29, 10), (30, 10), (29, 11)):
        g[y][x] = LIME_DARK
    return g


def main():
    out = Path(sys.argv[1])
    img = Image.new('RGBA', (N * CELL, N * CELL), (0, 0, 0, 0))
    for y, row in enumerate(grid()):
        for x, c in enumerate(row):
            if c:
                img.paste(c, (x * CELL, y * CELL, (x + 1) * CELL, (y + 1) * CELL))
    img.save(out / 'ADD.png', optimize=True)
    img.save(out / 'ADD-still.png', optimize=True)


if __name__ == '__main__':
    main()
