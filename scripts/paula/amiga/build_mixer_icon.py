#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# AI-generated original ColorIcon with 4-colour fallback; no external assets.
import struct
import sys
from pathlib import Path

W, H = 48, 32

def pixels(selected):
    p = [[0] * W for _ in range(H)]
    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1+1):
            p[y][x0:x1+1] = [c]*(x1-x0+1)
    # Native WB2 pens: grey=0, black=1, white=2, blue=3.
    rect(2, 2, 45, 29, 1)
    rect(3, 3, 44, 28, 2 if not selected else 1)
    rect(4, 4, 43, 27, 3 if selected else 0)
    rect(3, 28, 44, 28, 1 if not selected else 2)
    rect(44, 3, 44, 28, 1 if not selected else 2)
    # Four mixer faders with recessed tracks and raised slider caps.
    for x, y in zip((10,19,28,37), (10,18,13,22)):
        rect(x-1, 7, x+1, 25, 1)
        rect(x, 8, x, 24, 2)
        rect(x-3, y-2, x+3, y+2, 1)
        rect(x-2, y-1, x+2, y+1, 0 if selected else 3)
        rect(x-2, y-1, x+2, y-1, 2)
    return p

def image(p):
    out = bytearray(struct.pack('>hhhhhIBBI', 0,0,W,H,2,1,3,0,0))
    for plane in range(2):
        for row in p:
            for x in range(0,W,16):
                word=sum(((row[x+i]>>plane)&1)<<(15-i) for i in range(16))
                out += struct.pack('>H', word)
    return out

def classic_icon():
    h=bytearray(78)
    struct.pack_into('>HH',h,0,0xe310,1)
    struct.pack_into('>hhHHHII',h,12,W,H,6,3,1,1,1)
    h[48]=3 # WBTOOL, not WBPROJECT
    struct.pack_into('>II',h,58,0x80000000,0x80000000)
    struct.pack_into('>I',h,74,32768)
    return h+image(pixels(False))+image(pixels(True))


# OS 3.5 ColorIcon / GlowIcon extension. Uncompressed chunky pixel data,
# embedded RGB palette, transparent index zero. Format reference:
# https://en.wikibooks.org/wiki/Aros/Developer/Docs/Libraries/Icon#OS3.5_extension
PALETTE = (
    0x000000, 0x202935, 0x374555, 0x526576,
    0x697e90, 0x8297a9, 0x9caebd, 0xb7c7d2,
    0xd5e0e6, 0xf3f7fa, 0x101c27, 0x193242,
    0x224f62, 0x32768d, 0x4ca9bc, 0x87e1e2,
    0xc3faf1, 0x236e52, 0x3eac73, 0x85e49a,
    0xb8f7af, 0x74471c, 0xc17a2b, 0xf5b84f,
    0xffe6a1, 0x28333e, 0x46525f, 0x63717d,
    0x8c99a3, 0xb3bfc5, 0xdee6e8, 0xffffff,
)

def color_pixels(selected):
    p = [[0] * W for _ in range(H)]
    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            p[y][x0:x1 + 1] = [c] * (x1 - x0 + 1)
    # Compact rounded console silhouette and dark drop shadow.
    rect(5, 5, 45, 28, 1)
    rect(7, 29, 43, 29, 1)
    rect(5, 3, 42, 27, 2)
    rect(3, 5, 44, 25, 2)
    rect(4, 4, 43, 26, 2)
    rect(5, 4, 42, 4, 24 if selected else 9)
    rect(4, 5, 4, 25, 23 if selected else 8)
    rect(43, 5, 43, 25, 22 if selected else 3)
    rect(5, 26, 42, 26, 21 if selected else 1)
    # Brushed-metal face with a subtle vertical gradient.
    for y in range(5, 26):
        rect(5, y, 42, y, (8, 7, 6, 5, 4)[min(4, (y - 5) // 5)])
    # Recessed display with a tiny waveform and level meters.
    rect(7, 6, 40, 12, 1)
    rect(8, 7, 39, 11, 10)
    rect(8, 7, 39, 7, 11)
    for x, y in enumerate((9,9,10,9,8,7,9,10,11,9,8,9,9,10,9,8,9,9), 9):
        rect(x, y, x, y, 24 if selected else 15)
    for x, n in ((30, 4), (32, 3), (35, 5), (37, 2)):
        for j in range(n):
            rect(x, 11-j, x+1, 11-j, 19 if j < 3 else 23)
    # Four faders, dark rails and metallic raised caps.
    for x, y in zip((11, 19, 28, 36), (17, 22, 16, 20)):
        rect(x-1, 14, x+1, 24, 2)
        rect(x, 14, x, 24, 10)
        rect(x+1, 15, x+1, 24, 7)
        for ty in (15, 18, 21, 24):
            rect(x+3, ty, x+3, ty, 3)
        rect(x-3, y-1, x+3, y+2, 1)
        rect(x-2, y-1, x+2, y-1, 31)
        rect(x-2, y, x+2, y, 30)
        rect(x-2, y+1, x+2, y+1, 23 if selected else 14)
        rect(x-2, y+2, x+2, y+2, 25)
    return bytes(c for row in p for c in row)

def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + b'\0' * (len(data) & 1)

def color_extension():
    palette = b''.join(c.to_bytes(3, 'big') for c in PALETTE)
    face = struct.pack('>BBBBH', W-1, H-1, 1, 0x11, len(palette)-1)
    content = b'ICON' + chunk(b'FACE', face)
    for selected in (False, True):
        pixels = color_pixels(selected)
        # Transparency and palette flags, uncompressed image/palette, 5 bits.
        header = struct.pack('>BBBBBBHH', 0, len(PALETTE)-1, 3, 0, 0, 5,
                             len(pixels)-1, len(palette)-1)
        content += chunk(b'IMAG', header + pixels + palette)
    return chunk(b'FORM', content)

def icon():
    return classic_icon() + color_extension()

if __name__ == '__main__':
    out=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name('PaulaMixer.info')
    out.write_bytes(icon())
