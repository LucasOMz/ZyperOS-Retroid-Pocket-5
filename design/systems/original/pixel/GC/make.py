"""GameCube: the violet cube from the front and above, with its disc lid, its handle behind and its four controller ports.
The power light comes on, the lid opens on the small disc, the disc turns, and the lid is shut again.
Run from pixel/:  /usr/bin/python3 GC/make.py   then   ../../../tools/systemart-pixel.py GC"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import draw
C = {'line': ('#161230', 'the outline'), 'case': ('#5b4fa8', 'the front'), 'casehi': ('#7a6dca', 'the top'), 'edge': ('#a197e4', 'an edge, lit'), 'caselo': ('#40377d', 'the front, in shade'),
     'foot': ('#2a2456', 'the foot'), 'lid': ('#6a5dba', 'the disc lid'), 'lidhi': ('#8f83da', 'the lid, lit'), 'lidlo': ('#4c4292', "the lid's rim"), 'badge': ('#c9cbd6', "the lid's plate"), 'badgelo': ('#8f92a3', "the plate, in shade"),
     'well': ('#1f1b40', 'the disc well'), 'disc': ('#d5dbe6', 'the disc'), 'dischi': ('#f7f9fd', 'the disc, lit'), 'disclo': ('#98a3b8', 'the disc, in shade'), 'tint': ('#8fc3ea', "the disc's color"),
     'panel': ('#2f2a55', 'the ports\' panel'), 'port': ('#8a8d9c', "a port's ring"), 'hole': ('#14122a', 'a port'), 'slot': ('#14122a', 'a memory card slot'), 'button': ('#b7bac7', 'a button'),
     'grip': ('#3b3470', 'the handle'), 'griphi': ('#5f55a4', 'the handle, lit'), 'on': ('#ff9a3c', 'the power light'), 'off': ('#5a3a2c', 'the power light, dark')}
def oval(cx, cy, rx, ry): return lambda x, y: ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1
CX, CY = 64, 45
def handle(k):
    k.rrect(38, 13, 89, 40, 6, 'grip'); k.rect(42, 13, 85, 14, 'griphi')
    for y in range(20, 41):
        for x in range(45, 83): k.g[y][x] = None
def body(k, light):
    k.trap(28, 60, 26, 101, 16, 111, 'casehi'); k.trap(28, 29, 26, 101, 25, 102, 'edge')           # the top
    k.rect(16, 61, 111, 109, 'case'); k.rect(16, 61, 111, 62, 'edge'); k.rect(108, 63, 111, 109, 'caselo')   # the front
    k.rect(16, 104, 111, 109, 'caselo'); k.rect(22, 110, 34, 113, 'foot'); k.rect(93, 110, 105, 113, 'foot')
    k.rrect(24, 70, 103, 99, 4, 'panel')
    for px in (35, 54, 73, 92):                                                                      # four controller ports
        k.disc(px + .5, 79.5, 6, 'port'); k.disc(px + .5, 79.5, 4, 'hole'); k.rect(px - 1, 79, px + 1, 79, 'port')
    k.rect(29, 91, 57, 94, 'slot'); k.rect(70, 91, 98, 94, 'slot'); k.rect(29, 95, 57, 95, 'port'); k.rect(70, 95, 98, 95, 'port')
    for bx in (24, 101): k.where(oval(bx + .5, 55.5, 3.6, 2.2), 'button')                             # a button each side of the lid
    k.rect(62, 65, 65, 66, 'on' if light else 'off')
def shut(k):
    k.where(oval(CX, CY + 1, 28, 14), 'lidlo'); k.where(oval(CX, CY, 28, 13.4), 'lid'); k.where(oval(CX - 2, CY - 2, 23, 9.6), 'lidhi'); k.where(oval(CX, CY - .4, 22, 9.4), 'lid')
    k.where(oval(CX, CY, 10, 5), 'badgelo'); k.where(oval(CX, CY - 1, 10, 4.8), 'badge')
def well(k, turn):
    k.where(oval(CX, CY, 28, 13.4), 'lidlo'); k.where(oval(CX, CY + .6, 26, 12), 'well')
    if turn is None: return
    k.where(oval(CX, CY + 1, 20, 9.2), 'disclo'); k.where(oval(CX, CY, 20, 9), 'disc')
    a, b = (('dischi', 'tint'), ('tint', 'dischi'))[turn]
    k.where(lambda x, y: oval(CX, CY, 20, 9)(x, y) and abs((y - CY) * 2.2) < (x - CX) * .5, a); k.where(lambda x, y: oval(CX, CY, 20, 9)(x, y) and abs((y - CY) * 2.2) < (CX - x) * .5, a)
    k.where(lambda x, y: oval(CX, CY, 20, 9)(x, y) and abs(x - CX) < abs(y - CY) * 1.1, b)
    k.where(oval(CX, CY, 5, 2.6), 'disclo'); k.where(oval(CX, CY, 2.6, 1.5), 'well')
def lid(k, up):                                                                                      # half way up, then upright behind the well
    if up == 1: k.where(oval(CX, 32, 28, 9), 'lidlo'); k.where(oval(CX, 31, 28, 8), 'lid'); k.where(oval(CX, 31, 10, 3), 'badge')
    else: k.where(oval(CX, 19, 28, 15), 'lidlo'); k.where(oval(CX, 18, 26, 13), 'lid'); k.where(oval(CX, 18, 20, 9), 'lidhi'); k.where(oval(CX, 18, 18, 8), 'lid')
def scene(light, up, turn):
    s = draw.Sheet(C)
    def piece(f, *a):
        k = draw.Sheet(C); f(k, *a); k.outline('line', 1); s.stamp(k)
    piece(handle); piece(body, light)
    if up: piece(well, turn); piece(lid, up)
    else: piece(shut)
    if up: 
        k = draw.Sheet(C); well(k, turn); s.stamp(k)
    s.outline('line', 1); return s
loop = [('rest', (False, 0, None), 1200), ('half', (False, 1, 0), 90), ('open', (False, 2, 0), 700), ('half', (False, 1, 0), 90), ('rest', (False, 0, None), 260), ('on', (True, 0, None), 900),
        ('halfon', (True, 1, 0), 90)] + [('spin%d' % (i % 2), (True, 2, i % 2), 110) for i in range(12)] + [('halfon', (True, 1, 0), 90), ('on', (True, 0, None), 900)]
poses = {}
for n, st, _ in loop: poses.setdefault(n, scene(*st))
box = (14, 2, 113, 115)
draw.write(os.path.dirname(os.path.abspath(__file__)), 'GC', 'GameCube', 'The lid opens on the small disc and shuts, the power light comes on, and the disc turns',
           C, poses['rest'], poses, box, 'rest', [(n, ms) for n, _, ms in loop])
print('GC', len(poses), 'poses', sum(ms for _, _, ms in loop), 'ms')
