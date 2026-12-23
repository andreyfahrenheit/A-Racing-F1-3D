#!/usr/bin/env python3
"""sim/page.tpl.html + sim/game.wasm + fxdata.bin -> index.html (the simulator)"""
import base64, os
d = os.path.dirname(os.path.abspath(__file__))
t = open(os.path.join(d, 'page.tpl.html')).read()
t = t.replace('@@WASM@@', base64.b64encode(open(os.path.join(d, 'game.wasm'), 'rb').read()).decode())
t = t.replace('@@FXDATA@@', base64.b64encode(open(os.path.join(d, '..', 'fxdata.bin'), 'rb').read()).decode())
open(os.path.join(d, '..', 'index.html'), 'w').write(t)
print("index.html: %d bytes" % len(t))
