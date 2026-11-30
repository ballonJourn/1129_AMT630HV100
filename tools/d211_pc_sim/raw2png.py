#!/usr/bin/env python3
"""把 sim 截图的 .raw 转成 PNG：python3 raw2png.py in.raw out.png [in2.raw out2.png ...]"""
import struct, sys
from PIL import Image
a = sys.argv[1:]
for i in range(0, len(a) - 1, 2):
    d = open(a[i], 'rb').read(); w, h, s = struct.unpack('<III', d[:12])
    Image.frombuffer('RGBA', (w, h), d[12:12 + s * h], 'raw', 'BGRA', s, 1).convert('RGB').save(a[i + 1])
    print('saved', a[i + 1])
