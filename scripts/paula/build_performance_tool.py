#!/usr/bin/env python3
"""Generate a standalone 68000 HUNK snapshot utility; no assembler required.
LEGACY: accesses the private probe without discovery; current tools use
amiga/build_tools.sh.
Read the 128-word Paula probe bank into local storage before printing, without
arming or writing any diagnostic registers. Compatible with PaulaProbe v1.
"""
import argparse
import sys
import struct
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('output', nargs='?', default='PaulaPerf', type=Path)
args = parser.parse_args()
print("WARNING: legacy tool accesses private probe without discovery; use amiga/build_tools.sh for current firmware.", file=sys.stderr)
b = bytearray()
labels = {}
fixes = []

def w(*values):
    for value in values:
        b.extend(struct.pack('>H', value & 0xffff))

def l(value):
    b.extend(struct.pack('>I', value & 0xffffffff))

def label(name):
    labels[name] = len(b)

def rel(opcode, name):
    w(opcode)
    fixes.append((len(b), name))
    w(0)

def jsr(offset):
    w(0x4eae, offset)

# Save nonvolatile registers; 12-byte text buffer plus 512-byte snapshot.
w(0x48e7, 0x3f3e, 0x4fef, -524, 0x2a4f)
w(0x2c78, 4)                  # movea.l 4.w,a6
rel(0x43fa, 'dos')             # lea dos(pc),a1
w(0x7000); jsr(-552)           # OpenLibrary
w(0x4a80); rel(0x6700, 'fail'); w(0x2c40)
jsr(-60); w(0x2e00)            # Output -> d7
w(0x287c); l(0xdeadb000)       # movea.l #base,a4
w(0x2014, 0x0c80); l(0x5041554c); rel(0x6600, 'bad')
w(0x202c, 8, 0x0c80); l(128); rel(0x6600, 'bad')
# Copy all probe words into the local buffer before DOS I/O.
w(0x47ed, 12, 0x204c, 0x787f) # lea 12(a5),a3; movea.l a4,a0; moveq #127,d4
label('copy'); w(0x26d8)       # move.l (a0)+,(a3)+
rel(0x51cc, 'copy')
w(0x47ed, 12, 0x787f)
label('print'); w(0x201b); rel(0x6100, 'hex'); rel(0x51cc, 'print')
w(0x7800); rel(0x6000, 'close')
label('bad'); w(0x7814); rel(0x6000, 'close')
label('fail'); w(0x7014); rel(0x6000, 'exit')
label('close'); w(0x224e, 0x2c78, 4); jsr(-414); w(0x2004)
label('exit'); w(0x4fef, 524, 0x4cdf, 0x7cfc, 0x4e75)
# The same eight-digit hex output routine as PaulaDiag.
label('hex'); w(0x204d, 0x7607)
label('digit'); w(0xe998, 0x2200, 0x0281); l(15)
w(0x0601, 48, 0x0c01, 57); rel(0x6300, 'decimal'); w(0x5e01)
label('decimal'); w(0x10c1); rel(0x51cb, 'digit')
w(0x10bc, 10, 0x2207, 0x240d, 0x7609); jsr(-48); w(0x4e75)
label('dos'); b.extend(b'dos.library\0')
for pos, name in fixes:
    struct.pack_into('>h', b, pos, labels[name] - pos)
while len(b) % 4:
    b.append(0)
size = len(b) // 4
args.output.write_bytes(struct.pack('>8I', 1011, 0, 1, 0, 0, size, 1001, size)
                        + b + struct.pack('>I', 1010))
