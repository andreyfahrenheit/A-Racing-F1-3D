# mkgif.py REC_DIR OUT_DIR -- README preview GIF + screenshots from three recordings
# (record.js, tracks 0..2 -> REC_DIR/rec0.raw .. rec2.raw); clip frame numbers below
# fit the recordings made with the bot settings in record.js
import os, sys, numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); from frames import load, grey
rec, out = sys.argv[1], sys.argv[2]
R = [load(f'{rec}/rec{t}.raw') for t in range(3)]
clips = [(1, 0, 30), (1, 56, 101), (1, 101, 170), (0, 200, 290), (2, 400, 480), (1, 530, 678)]
seq = [R[t][k] for t, a, b in clips for k in range(a, b)]
pal = [(0,0,0),(110,110,110),(255,255,255)]   # 3 levels the OLED shows
def img(f, s):
    g = grey(f)                               # 0,127,254
    q = (g // 127).astype(np.uint8)
    im = Image.fromarray(q, 'P'); im.putpalette(sum(pal, ()) + (0,0,0) * 253)
    return im.resize((128 * s, 64 * s), Image.NEAREST)
for s, name in [(3, 'preview.gif'), (2, 'preview-small.gif')]:
    fr = [img(f, s) for f in seq]
    fr[0].save(f'{out}/{name}', save_all=True, append_images=fr[1:], duration=66, loop=0, optimize=False, disposal=1)
    print(name, len(fr), 'frames', round(len(fr) * .066, 1), 's')
shots = {'title': (1, 20), 'setup': (1, 90), 'forest': (0, 230), 'fields': (1, 380), 'city': (2, 430), 'finish': (1, 620), 'results': (1, 670)}
for n, (t, k) in shots.items(): img(R[t][k], 4).save(f'{out}/{n}.png')
