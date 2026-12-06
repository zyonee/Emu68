#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
import struct
import sys
import zlib
from pathlib import Path
from read_capture import decode, MAX_RECORDS, MAX_FRAMES

p, empty = map(Path, sys.argv[1:])
meta, pcm, words = decode(p)
assert meta['trace_counts'] == [MAX_RECORDS, MAX_RECORDS]
assert meta['lost'] == [17, 23] and meta['frames'] == MAX_FRAMES
assert pcm == bytes.fromhex('ffff7f000080') * MAX_FRAMES
assert meta['records'][0]['ticks'] == 1
assert meta['records'][MAX_RECORDS]['ticks'] == (40960 << 32) | 40961
assert decode(empty)[0]['trace_counts'] == [0, 0] and not decode(empty)[1]
# Legacy hex round trip, including trace-only output from a PCM build.
legacy = p.with_suffix('.txt')
legacy.write_text(''.join(f'{v:08x}\n' for v in words))
lm, lp, lw = decode(legacy)
assert lp == pcm and lw == words
assert lm['records'] == meta['records'] and lm['lost'] == meta['lost']
legacy.write_text(''.join(f'{v:08x}\n' for v in words[:256+5*2*MAX_RECORDS]))
assert decode(legacy)[0]['frames'] == 0
raw = empty.read_bytes()
bad = p.with_suffix('.bad')
def reject(data):
    bad.write_bytes(data)
    try:
        decode(bad)
    except ValueError:
        return
    raise AssertionError('accepted invalid capture')
reject(raw[:-1]); reject(raw[:-8]); reject(raw+b'\0'*4)
for i in (0, 4, 8, 24, 48, 512, len(raw)-8, len(raw)-1):
    x = bytearray(raw); x[i] ^= 1; reject(x)
# Valid checksum but inconsistent counts, unsupported version, or invalid snapshot.
for offset, v in ((4, 2), (28, 1), (48, 0), (48+128*4+101*4, 0)):
    x = bytearray(raw); struct.pack_into('>I',x,offset,v)
    struct.pack_into('>I',x,len(x)-4,zlib.crc32(x[:-8])); reject(x)
reject(b'5041554c\n'); reject(b'not a capture\n')
print('PDC1/legacy decoding: maximum and empty captures, signed PCM, trace ordering, CRC/length validation passed')
