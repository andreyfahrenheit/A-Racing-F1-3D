# frames.py RAW -> helpers: decode raw 1024-byte frames, GrayMode look, contact sheet
import sys, numpy as np
from PIL import Image
def load(path):
    b = np.fromfile(path, np.uint8).reshape(-1, 8, 128)
    bits = np.unpackbits(b[:, :, None, :], axis=2, bitorder='little')   # (n, page, 8, x)
    return bits.reshape(-1, 64, 128)
def grey(f):
    # GrayMode: each row is seen mixed with the one below
    nxt = np.vstack([f[1:], np.zeros((1, 128), np.uint8)])
    return ((f.astype(np.uint16) + nxt) * 127).astype(np.uint8)
def oled(g, scale=3):
    im = Image.fromarray(g, 'L').resize((128 * scale, 64 * scale), Image.NEAREST)
    return im
if __name__ == '__main__':
    fr = load(sys.argv[1]); step = int(sys.argv[3]) if len(sys.argv) > 3 else 40
    pick = list(range(0, len(fr), step))[:24]
    W = Image.new('L', (6 * 260, ((len(pick) + 5) // 6) * 134), 60)
    for i, k in enumerate(pick):
        W.paste(oled(grey(fr[k]), 2), ((i % 6) * 260, (i // 6) * 134))
    W.save(sys.argv[2]); print(len(fr), 'frames; sheet of', pick)
