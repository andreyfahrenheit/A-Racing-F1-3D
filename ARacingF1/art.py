#!/usr/bin/env python3
"""Full-screen pictures -> img_<name>.bin for the FX chip: 128x64, one bit a
pixel, in the display's own layout (8 pages of 128 column bytes, bit 0 on
top), so drawing one is a straight 1 KB copy into the screen buffer.

The menu text that never changes is drawn into the pictures here, in the
game's own 3x5 font, rather than by code in the program: flash on the
Arduboy is short, the FX chip is not. Edit the texts below and rerun
(then fxbuild.py).
"""
from PIL import Image
import importlib.util, os
spec = importlib.util.spec_from_file_location('fontgen_src', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fontgen.py'))
src = open(spec.origin).read()
G = {}
exec(src.split('ORDER =')[0], {}, G)          # just the glyph pictures
G = G['G']

TITLE_MENU = ['START', 'OPTIONS', 'CREDITS']
OPTIONS    = ['SOUND', 'CAMERA']
CREDITS    = ['A-RACING F1 3D', '', 'GAME, ART AND MUSIC', 'SKRTM', 'CODE', 'CLAUDE', '2026']
RESULTS    = ['POSITION', 'TIME', 'BEST LAP']
G[','] = ["...", "...", "...", ".#.", "#.."]
G[' '] = ["...", "..."]

def load(n):
    im = Image.open('art/%s.png' % n).convert('L')
    assert im.size == (128, 64), "%s.png must be 128x64" % n
    return im.point(lambda v: 255 if v >= 128 else 0)

def text(im, x, y, s, ink):
    px = im.load()
    for ch in s:
        if ch != ' ':
            g = G[ch]
            for r in range(5):
                for c in range(3):
                    if g[r][c] == '#' and 0 <= x + c < 128 and 0 <= y + r < 64:
                        px[x + c, y + r] = 255 if ink else 0
        x += 4
    return x

def box(im, x, y, w, h, ink):
    px = im.load()
    for j in range(h):
        for i in range(w):
            if 0 <= x + i < 128 and 0 <= y + j < 64: px[x + i, y + j] = 255 if ink else 0

def panel(im, y, h):                      # black box, white rule round it
    box(im, 10, y, 108, h, 1); box(im, 11, y + 1, 106, h - 2, 0)

def ctext(im, y, s):
    text(im, 65 - len(s) * 2, y, s, 1)

def save(im, name):
    px = im.load(); b = bytearray(1024)
    for pg in range(8):
        for x in range(128):
            b[pg * 128 + x] = sum(1 << r for r in range(8) if px[x, pg * 8 + r])
    open('img_%s.bin' % name, 'wb').write(b)
    im.save('art/out_%s.png' % name)
    return name

IMAGES = []
# the title, once per highlighted item: the pick in a black bar
for k in range(3):
    im = load('title')
    for i, s in enumerate(TITLE_MENU):
        y = 45 + i * 6
        if i == k:
            box(im, 0, y - 1, len(s) * 4 + 5, 7, 0)
            text(im, 1, y, '>', 1); text(im, 5, y, s, 1)
        else:
            text(im, 5, y, s, 0)
    IMAGES.append(save(im, 'title%d' % k))
# options: one picture per state -- pointer row, sound off/on, camera far/near
# (consecutive on the chip: options0 + ((sel * 2 + sound) * 2 + camera) KB)
VALUES = [['OFF', 'ON'], ['FAR', 'NEAR']]
for k in range(8):
    sel, snd, cam = k >> 2, (k >> 1) & 1, k & 1
    im = load('flag'); panel(im, 18, 24)
    for i, s_ in enumerate(OPTIONS):
        y = 22 + i * 8
        text(im, 22, y, s_, 1)
        text(im, 76, y, VALUES[i][snd if i == 0 else cam], 1)
        if i == sel: text(im, 16, y, '>', 1)
    IMAGES.append(save(im, 'options%d' % k))
# credits
im = load('flag'); panel(im, 6, 52)
for s, y in zip(CREDITS, (10, 0, 19, 25, 33, 39, 49)):
    if s: ctext(im, y, s)
IMAGES.append(save(im, 'credits'))
# results: labels; the program adds the numbers
im = load('flag'); panel(im, 11, 42)
ctext(im, 15, 'RESULTS')
for i, s in enumerate(RESULTS): text(im, 18, 26 + i * 8, s, 1)
IMAGES.append(save(im, 'results'))
# race set-up, one per circuit: the circuit's own treeline (the lower two
# pages of its sky), a rule under it, the name and the outline. The program
# adds the laps and the arrows.
import re
from PIL import ImageDraw
for name, title in re.findall(r"\('(\w+)', 'track_\w+\.obj', '[^']+', \([^)]*\), \d+, '(\w+)'\)", open('obj2h.py').read()):
    im = Image.new('L', (128, 64), 0); px = im.load()
    sky = open('sky_%s.bin' % name, 'rb').read()
    for pg in (1, 2):
        for x in range(128):
            v = sky[pg * 128 + x]
            for r in range(8):
                if v >> r & 1: px[x, (pg - 1) * 8 + r] = 255
    for x in range(128): px[x, 17] = 255
    text(im, 9, 30, title, 1)
    IMAGES.append(save(im, 'setup_%s' % name))
print("pictures: " + ", ".join(IMAGES))

# The outline on the race set-up screen turns slowly in 3D, as on the arcade
# select screens: SPIN_N views a full turn, drawn here from the centreline
# (heights and all) and put on the FX chip, one box of SPIN_W columns by
# SPIN_PG pages per view, every circuit one after another (spin.bin). The game
# copies the current one into the black right half of the set-up picture.
# game.h has the same four numbers.
import math, struct
SPIN_N, SPIN_X, SPIN_W, SPIN_P0, SPIN_PG = 48, 60, 68, 3, 5
spin = bytearray()
for name, title in re.findall(r"\('(\w+)', 'track_\w+\.obj', '[^']+', \([^)]*\), \d+, '(\w+)'\)", open('obj2h.py').read()):
    cb = open('cen_%s.bin' % name, 'rb').read()
    nodes = []
    for i in range(len(cb) // 17):
        x, z, rx, rz, h, y = struct.unpack('<5hb', cb[i * 17:i * 17 + 11])
        nodes.append((-x, -z, y, -rx / 16384, -rz / 16384))       # Blender's top view: x, y, height
    cu = (max(n[0] for n in nodes) + min(n[0] for n in nodes)) / 2
    cv = (max(n[1] for n in nodes) + min(n[1] for n in nodes)) / 2
    R = max(math.hypot(n[0] - cu, n[1] - cv) for n in nodes)
    tilt = math.radians(38)                                       # looking down at it
    W_, H_ = SPIN_W, SPIN_PG * 8
    def raw(u, v, y, th):
        u, v = (u - cu) / R, (v - cv) / R
        X = u * math.cos(th) - v * math.sin(th)
        Z = u * math.sin(th) + v * math.cos(th)                   # away from the viewer
        Y = y / R * 1.5                                           # heights a little exaggerated
        f = 3.5 / (3.5 + Z * math.cos(tilt) - Y * math.sin(tilt))
        return (X * f, -(Z * math.sin(tilt) + Y * math.cos(tilt)) * f)
    # one scale and centre for every view of this circuit, so it turns
    # without breathing, and nothing ever touches the edge of the box
    allp = [raw(n[0], n[1], n[2], 2 * math.pi * k / SPIN_N) for k in range(SPIN_N) for n in nodes]
    x0_, x1_ = min(p[0] for p in allp), max(p[0] for p in allp)
    y0_, y1_ = min(p[1] for p in allp), max(p[1] for p in allp)
    sc = min((W_ - 5) / (x1_ - x0_), (H_ - 5) / (y1_ - y0_))
    ox, oy = W_ / 2 - (x0_ + x1_) / 2 * sc, H_ / 2 - (y0_ + y1_) / 2 * sc
    def proj(u, v, y, th):
        x, y_ = raw(u, v, y, th)
        return (ox + x * sc, oy + y_ * sc)
    for k in range(SPIN_N):
        th = 2 * math.pi * k / SPIN_N
        fr = Image.new('L', (W_, H_), 0); d = ImageDraw.Draw(fr)
        pts = [proj(n[0], n[1], n[2], th) for n in nodes]
        d.line(pts + [pts[0]], fill=255)
        n0 = nodes[0]; t = 0.07 * R                               # the start/finish tick
        d.line([proj(n0[0] - n0[3] * t, n0[1] - n0[4] * t, n0[2], th), proj(n0[0] + n0[3] * t, n0[1] + n0[4] * t, n0[2], th)], fill=255)
        fp = fr.load()
        for pg in range(SPIN_PG):
            for x in range(W_):
                spin.append(sum(1 << r for r in range(8) if fp[x, pg * 8 + r]))
        if k == 0: fr.save('art/out_spin_%s.png' % name)
open('spin.bin', 'wb').write(spin)
print("spin.bin: %d views of %d bytes per circuit" % (SPIN_N, SPIN_W * SPIN_PG))
