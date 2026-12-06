#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Validate the shipped DiskObject independently of the generator.
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent / 'amiga'
data = (root / 'PaulaMixer.info').read_bytes()
assert struct.unpack_from('>HH', data, 0) == (0xe310, 1)
w,h,flags,activation,kind,normal,selected = struct.unpack_from('>hhHHHII', data, 12)
assert (w,h,flags,activation,kind) == (48,32,6,3,1)
assert normal and selected and data[48:50] == b'\x03\x00'
assert struct.unpack_from('>IIIIIII',data,50) == (0,0,0x80000000,0x80000000,0,0,32768)
pos=78
images=[]
for _ in range(2):
    left,top,iw,ih,depth,pointer,pick,onoff,nextimage = struct.unpack_from('>hhhhhIBBI', data, pos)
    assert (left,top,iw,ih,depth,pick,onoff,nextimage) == (0,0,w,h,2,3,0,0)
    assert pointer
    pos+=20
    rowbytes=((w+15)//16)*2
    size=rowbytes*h
    pixels=[]
    for y in range(h):
        for x in range(w):
            at=pos+y*rowbytes+x//8
            bit=7-x%8
            pixels.append(((data[at]>>bit)&1)|(((data[at+size]>>bit)&1)<<1))
    assert set(pixels)=={0,1,2,3}
    images.append(pixels)
    pos+=size*depth
assert images[0]!=images[1]
# Parse the appended IFF independently: exact sizes, padding, palette,
# transparency and pixel indices for both ColorIcon states.
assert data[pos:pos+4] == b'FORM'
size, = struct.unpack_from('>I', data, pos+4)
assert pos+8+size == len(data) and data[pos+8:pos+12] == b'ICON'
pos += 12
chunks=[]
while pos < len(data):
    tag, count = struct.unpack_from('>4sI', data, pos)
    pos += 8
    assert pos+count <= len(data)
    chunks.append((tag, data[pos:pos+count]))
    pos += count+(count&1)
assert pos == len(data)
assert [tag for tag, _ in chunks] == [b'FACE', b'IMAG', b'IMAG']
assert struct.unpack('>BBBBH', chunks[0][1]) == (w-1,h-1,1,0x11,95)
color_images=[]
for _, payload in chunks[1:]:
    transparent, colors, flags, image_format, palette_format, depth, isize, psize = struct.unpack_from('>BBBBBBHH', payload)
    assert (transparent, colors, flags, image_format, palette_format, depth) == (0,31,3,0,0,5)
    assert isize+1 == w*h and psize+1 == 96
    assert len(payload) == 10+w*h+96
    pixels=payload[10:10+w*h]
    palette=payload[10+w*h:]
    assert min(pixels)==0 and max(pixels)<32 and len(set(pixels))>=16
    assert len({palette[i:i+3] for i in range(0,len(palette),3)})==32
    color_images.append(pixels)
assert color_images[0]!=color_images[1]
with tempfile.TemporaryDirectory() as work:
    p=Path(work)/'test.info'
    subprocess.run([sys.executable,str(root/'build_mixer_icon.py'),str(p)],check=True)
    assert p.read_bytes()==data
print('Icon: valid 48x32 WBTOOL, two 32-colour ColorIcon images with four-colour fallbacks, 32 KiB stack, reproducible bytes')
