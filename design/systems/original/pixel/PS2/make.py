"""PlayStation 2: the black tower standing on its side, its ribbed front, its tray and its blue stand.
The standby light turns from red to green, the tray slides out with a blue disc on it, waits, and goes back in.
Run from pixel/:  /usr/bin/python3 PS2/make.py   then   ../../../tools/systemart-pixel.py PS2"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import draw
C = {'line': ('#0b0c14', 'the outline'), 'case': ('#262a38', 'the front'), 'casehi': ('#3a4054', 'the top'), 'edge': ('#646c88', 'an edge, lit'), 'caselo': ('#191c27', 'a groove'),
     'side': ('#1e2230', 'the lower front'), 'tray': ('#343a4e', "the tray's face"), 'trayhi': ('#565e78', "the tray's face, lit"), 'bed': ('#2b3042', 'the tray'), 'bedlo': ('#1a1d29', 'the tray, in shade'),
     'disc': ('#4f7fe0', 'the disc'), 'dischi': ('#a9c6ff', 'the disc, lit'), 'disclo': ('#2f54a8', 'the disc, in shade'), 'hub': ('#d5def2', "the disc's middle"),
     'slot': ('#0f111a', 'a slot'), 'port': ('#8089a4', "a port's edge"), 'red': ('#ff4a4a', 'the standby light'), 'green': ('#4ff08a', 'the power light'),
     'blue': ('#3f5ba9', "the stand and the case's blue"), 'bluehi': ('#6f8fe0', 'the blue, lit'), 'bluelo': ('#2a3f7c', 'the blue, in shade')}
def oval(cx, cy, rx, ry): return lambda x, y: ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1
def body(k, light):
    k.trap(32, 45, 22, 105, 8, 119, 'casehi'); k.trap(32, 33, 22, 105, 21, 106, 'edge')                 # the top, seen from above
    for i in range(5): k.trap(35, 43, 34 + 13 * i, 35 + 13 * i, 28 + 15 * i, 29 + 15 * i, 'caselo')
    k.rect(8, 46, 119, 76, 'case'); k.rect(8, 46, 119, 47, 'edge')                                      # the upper deck
    for y in (53, 59, 65, 71): k.rect(8, y, 45, y + 1, 'caselo')                                        # its ribs, left of the tray
    k.rect(48, 52, 107, 66, 'slot')                                                                     # where the tray goes
    k.rect(110, 52, 115, 57, 'port'); k.rect(111, 53, 114, 56, 'slot')                                  # the two buttons
    k.rect(110, 60, 115, 65, 'port'); k.rect(111, 61, 114, 64, 'slot')
    k.rect(112, 54, 113, 55, 'green' if light else 'red'); k.rect(112, 62, 113, 63, 'bluehi' if light else 'bluelo')
    k.rect(48, 70, 72, 73, 'slot'); k.rect(76, 70, 100, 73, 'slot')                                     # the memory cards
    k.rect(14, 77, 113, 94, 'side'); k.rect(14, 77, 113, 78, 'slot')                                    # the lower deck, set back
    for x in (50, 78):                                                                                  # two controller ports
        k.rrect(x, 82, x + 21, 90, 2, 'port'); k.rrect(x + 1, 83, x + 20, 89, 2, 'slot'); k.rect(x + 4, 86, x + 17, 86, 'port')
    k.rect(18, 83, 28, 86, 'slot'); k.rect(32, 83, 42, 86, 'slot')                                      # USB
    k.rect(10, 95, 117, 98, 'blue'); k.rect(10, 95, 117, 95, 'bluehi'); k.rect(10, 98, 117, 98, 'bluelo')
    k.rect(20, 99, 34, 101, 'bluelo'); k.rect(93, 99, 107, 101, 'bluelo')
def tray(k, out):                                                                                       # out: how many cells its face has come down
    if not out:
        k.rect(48, 52, 107, 66, 'tray'); k.rect(48, 52, 107, 53, 'trayhi'); k.rect(48, 65, 107, 66, 'caselo'); k.rect(74, 58, 81, 60, 'bluehi'); return
    k.trap(54, 58 + out, 50, 105, 50 - out // 5, 105 + out // 5, 'bed')
    a, b = 77.5, 56 + out * .52; rx, ry = 22 + out * .1, max(2, out * .42)
    k.where(oval(a, b + 1, rx + 1.5, ry + 1), 'bedlo'); k.where(oval(a, b, rx, ry), 'disc')
    k.where(lambda x, y: oval(a, b, rx, ry)(x, y) and abs((y - b) * rx / ry - (x - a) * .6) < abs(x - a) * .28 + 1, 'dischi')
    k.where(lambda x, y: oval(a, b, rx, ry)(x, y) and abs((y - b) * rx / ry + (x - a) * 1.4) < abs(x - a) * .3 + .6, 'disclo')
    k.where(oval(a, b, rx * .24, max(1, ry * .26)), 'hub'); k.where(oval(a, b, rx * .1, max(.8, ry * .11)), 'slot')
    y = 57 + out; w = out // 5
    k.rect(48 - w, y, 107 + w, y + 9, 'tray'); k.rect(48 - w, y, 107 + w, y + 1, 'trayhi'); k.rect(48 - w, y + 8, 107 + w, y + 9, 'caselo'); k.rect(74, y + 4, 81, y + 6, 'bluehi')
def scene(light, out):
    s = draw.Sheet(C); k = draw.Sheet(C); body(k, light); k.outline('line', 1); s.stamp(k)
    k = draw.Sheet(C); tray(k, out)
    if out: k.outline('line', 1)
    s.stamp(k); s.outline('line', 1); return s
loop = [('rest', (False, 0), 1300), ('on', (True, 0), 700), ('out1', (True, 8), 80), ('out2', (True, 17), 80), ('out3', (True, 26), 1500), ('out2', (True, 17), 80),
        ('out1', (True, 8), 80), ('on', (True, 0), 1400)]
poses = {}
for n, st, _ in loop: poses.setdefault(n, scene(*st))
box = (6, 28, 121, 104)
draw.write(os.path.dirname(os.path.abspath(__file__)), 'PS2', 'PlayStation 2', 'The light turns green, the tray slides out with a blue disc, and goes back in',
           C, poses['rest'], poses, box, 'rest', [(n, ms) for n, _, ms in loop])
print('PS2', len(poses), 'poses', sum(ms for _, _, ms in loop), 'ms')
