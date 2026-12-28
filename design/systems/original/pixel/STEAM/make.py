"""Steam: a handheld PC of nobody's make, seen from the front, with a kettle's steam rising over it.
Its screen comes on, a bar fills, a grid of games shows, and the steam curls up from behind it.
Run from pixel/:  /usr/bin/python3 STEAM/make.py   then   ../../../tools/systemart-pixel.py STEAM"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import draw
C = {'line': ('#0b0e16', 'the outline'), 'case': ('#2b3240', 'the case'), 'casehi': ('#4a5568', 'the case, lit'), 'caselo': ('#1c212c', 'the case, in shade'),
     'key': ('#12151d', 'a button'), 'keyhi': ('#7d8aa3', "a button's edge"), 'off': ('#0f1622', 'the screen, off'), 'on': ('#17304d', 'the screen, on'),
     'onhi': ('#24507d', 'the screen, lit'), 'bar': ('#66a3d9', 'the bar'), 'barlo': ('#0f2136', "the bar's bed"),
     'g1': ('#e8704f', 'a game'), 'g2': ('#f2c14e', 'a game'), 'g3': ('#5fc08a', 'a game'), 'g4': ('#9a7be0', 'a game'), 'g5': ('#66a3d9', 'a game'), 'g6': ('#e07ba8', 'a game'),
     'puff': ('#dfe9f5', 'the steam'), 'pufflo': ('#a9bdd6', 'the steam, in shade')}
def body(k):
    k.rrect(8, 60, 119, 107, 12, 'case'); k.rect(20, 60, 107, 61, 'casehi'); k.rect(20, 106, 107, 107, 'caselo')
    k.rrect(30, 65, 97, 102, 2, 'key')                                                  # the screen's frame
    k.rect(15, 68, 17, 76, 'keyhi'); k.rect(12, 71, 20, 73, 'keyhi')                    # the pad's cross
    k.disc(20, 90, 6.2, 'key'); k.disc(20, 90, 4.2, 'keyhi'); k.disc(107.5, 90, 6.2, 'key'); k.disc(107.5, 90, 4.2, 'keyhi')   # the sticks
    for x, y in ((111, 68), (107, 72), (115, 72), (111, 76)): k.disc(x, y, 2.2, 'keyhi')  # the four buttons
    k.rect(24, 56, 40, 59, 'caselo'); k.rect(87, 56, 103, 59, 'caselo')                 # the shoulders
def screen(k, st):
    k.rect(32, 67, 95, 100, 'off' if st == 'off' else 'on')
    if st == 'off': return
    k.rect(32, 67, 95, 68, 'onhi')
    if st in ('b1', 'b2', 'b3'):
        k.rect(42, 82, 85, 85, 'barlo'); k.rect(42, 82, 42 + {'b1': 10, 'b2': 27, 'b3': 43}[st], 85, 'bar'); return
    for i in range(6):                                                                  # the games, one of them picked
        x, y = 37 + 19 * (i % 3), 72 + 14 * (i // 3)
        if i == int(st[1]): k.rect(x - 1, y - 1, x + 16, y + 11, 'puff')
        k.rect(x, y, x + 15, y + 10, 'g%d' % (i + 1))
def steam(k, step):                                                                     # step 0: none; then three heights of it
    if not step: return
    P = [[(50, 50, 4)], [(50, 48, 4), (54, 41, 5), (72, 50, 4)], [(49, 48, 4), (54, 40, 5), (50, 31, 6), (72, 47, 4), (77, 40, 4)],
         [(53, 41, 4), (49, 31, 5), (54, 21, 5), (77, 46, 4), (72, 38, 5), (76, 29, 4)]][step]
    for x, y, r in P: k.disc(x + 1, y + 1, r, 'pufflo')
    for x, y, r in P: k.disc(x, y, r, 'puff')
def scene(st, step):
    s = draw.Sheet(C); k = draw.Sheet(C); steam(k, step); k.outline('line', 1); s.stamp(k)
    k = draw.Sheet(C); body(k); screen(k, st); k.outline('line', 2); s.stamp(k); return s
loop = [('rest', ('off', 0), 1300), ('b1', ('b1', 0), 220), ('b2', ('b2', 1), 220), ('b3', ('b3', 1), 260), ('g0', ('g0', 2), 500),
        ('g1', ('g1', 3), 500), ('g2', ('g2', 2), 500), ('g5', ('g5', 3), 1100), ('g4', ('g4', 2), 900)]
poses = {}
for n, st, _ in loop: poses.setdefault(n, scene(*st))
box = (30, 14, 97, 102)
draw.write(os.path.dirname(os.path.abspath(__file__)), 'STEAM', 'Steam', 'The screen comes on, a bar fills, the games show, and steam rises behind it',
           C, poses['rest'], poses, box, 'rest', [(n, ms) for n, _, ms in loop])
print('STEAM', len(poses), 'poses', sum(ms for _, _, ms in loop), 'ms')
