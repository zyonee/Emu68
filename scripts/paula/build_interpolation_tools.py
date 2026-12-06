#!/usr/bin/env python3
"""Emit five reloc-free AmigaOS 68000 HUNK commands for PaulaMixer v5.
LEGACY: accesses the private probe without discovery; current tools use
amiga/build_tools.sh.
Run on the host. Output directory defaults to the current directory.
Only D0/A0 and condition codes are clobbered. Return 0 if request accepted,
20 if mixer signature/version or readback does not match. No DOS calls.
Run ONLY on Emu68 with the Paula probe enabled (debug page 0xDEADB000).
"""
import argparse
import sys
import struct
from pathlib import Path


def build(mode):
    code = bytearray()
    fixups = []
    def w(*values):
        code.extend(struct.pack('>' + 'H'*len(values), *values))
    def l(value):
        code.extend(struct.pack('>I', value))
    def bne_fail():
        w(0x6600)  # BNE.W fail, PC points to displacement word
        fixups.append(len(code))
        w(0)

    w(0x207c); l(0xDEADB000)       # MOVEA.L #probe,A0
    w(0x2028, 384)                 # MOVE.L 384(A0),D0 ; PM_MAGIC
    w(0x0c80); l(0x504d4958)       # CMPI.L #PMIX,D0
    bne_fail()
    w(0x2028, 388)                 # MOVE.L 388(A0),D0 ; PM_VERSION
    w(0x0c80); l(5)                # CMPI.L #5,D0
    bne_fail()
    w(0x2028, 392)                 # MOVE.L 392(A0),D0 ; PM_REQUEST
    w(0x0280); l(0xffc7bfff)       # ANDI.L #~(linear|cubic|sinc|blep),D0
    if mode:
        w(0x0080); l(mode)         # ORI.L #selected mode,D0
    w(0x2140, 392)                 # MOVE.L D0,392(A0)
    w(0xb0a8, 392)                 # CMP.L 392(A0),D0 ; request readback
    bne_fail()
    w(0x7000, 0x4e75)             # MOVEQ #0,D0; RTS
    fail = len(code)
    w(0x7014, 0x4e75)             # MOVEQ #20,D0; RTS
    for pos in fixups:
        struct.pack_into('>h', code, pos, fail-pos)
    code.extend(b'\0' * (-len(code) % 4))
    size = len(code)//4
    return struct.pack('>8I', 1011,0,1,0,0,size,1001,size) + code + struct.pack('>I',1010)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, nargs='?', default=Path('.'))
    args = parser.parse_args()
    print("WARNING: legacy tool accesses private probe without discovery; use amiga/build_tools.sh for current firmware.", file=sys.stderr)
    args.output.mkdir(parents=True, exist_ok=True)
    for name, mode in [('PaulaNearest', 0), ('PaulaLinear', 0x4000),
                       ('PaulaCubic', 0x80000), ('PaulaSinc', 0x100000),
                       ('PaulaBlep', 0x200000)]:
        (args.output/name).write_bytes(build(mode))
