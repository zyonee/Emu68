#!/usr/bin/env python3
"""Generate reloc-free AmigaOS 68000 commands for PaulaMixer v5.
LEGACY: accesses the private probe without discovery; current tools use
amiga/build_tools.sh.
CLI entry: A0 points to the raw argument string, D0 is its length.
One decimal percentage 0..100, optional surrounding ASCII whitespace.
Return 0 on accepted request, 20 on invalid arguments or ABI/readback failure.
No output or OS calls. Run only on an Emu68 Paula-probe-enabled build.
"""
import argparse
import sys
import struct
from pathlib import Path


def build(stereo=False):
    code = bytearray()
    labels, fixups = {}, []
    def w(*values):
        code.extend(struct.pack('>' + 'H'*len(values), *values))
    def l(value):
        code.extend(struct.pack('>I', value))
    def label(name):
        labels[name] = len(code)
    def branch(op, target):
        w(op)  # word displacement, relative to displacement word
        fixups.append((len(code), target))
        w(0)
    def getbyte():
        w(0x7000, 0x1018, 0x5381)  # MOVEQ #0,D0; MOVE.B (A0)+,D0; SUBQ.L #1,D1

    w(0x2f02, 0x2200, 0x7400)  # save D2; MOVE.L D0,D1; MOVEQ #0,D2
    w(0x0c81); l(256)  # bound input length (also rejects negative)
    branch(0x6200, 'fail')  # BHI
    label('leading')
    w(0x4a81)  # TST.L D1
    branch(0x6700, 'fail')
    getbyte()
    w(0x0c00, 32)  # CMPI.B #32,D0
    branch(0x6300, 'leading')  # BLS
    label('digit')
    w(0x0c00, 48)
    branch(0x6500, 'fail')  # BCS
    w(0x0c00, 57)
    branch(0x6200, 'fail')
    w(0x0400, 48, 0xc4fc, 10, 0xd480)  # SUBI.B #48,D0; MULU.W #10,D2; ADD.L D0,D2
    w(0x0c82); l(100)
    branch(0x6200, 'fail')
    w(0x4a81)
    branch(0x6700, 'parsed')
    getbyte()
    w(0x0c00, 32)
    branch(0x6200, 'digit')
    label('trailing')
    w(0x4a81)
    branch(0x6700, 'parsed')
    getbyte()
    w(0x0c00, 32)
    branch(0x6300, 'trailing')
    branch(0x6000, 'fail')
    label('parsed')
    if stereo:
        w(0xef8a)  # LSL.L #7,D2
    w(0x207c); l(0xDEADB000)  # MOVEA.L #probe,A0
    w(0x2028, 384, 0x0c80); l(0x504d4958)
    branch(0x6600, 'fail')
    w(0x2028, 388, 0x0c80); l(5)
    branch(0x6600, 'fail')
    w(0x2028, 392, 0x0280); l(0xffffc07f if stereo else 0xffffff80)
    w(0x8082, 0x2140, 392, 0xb0a8, 392)  # OR.L D2,D0; write; CMP.L readback,D0
    branch(0x6600, 'fail')
    w(0x7000)
    branch(0x6000, 'exit')
    label('fail')
    w(0x7014)
    label('exit')
    w(0x241f, 0x4e75)  # restore D2; RTS
    for pos, target in fixups:
        struct.pack_into('>h', code, pos, labels[target]-pos)
    code.extend(b'\0' * (-len(code) % 4))
    size = len(code)//4
    return struct.pack('>8I', 1011,0,1,0,0,size,1001,size) + code + struct.pack('>I',1010)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, nargs='?', default=Path('.'))
    args = parser.parse_args()
    print("WARNING: legacy tool accesses private probe without discovery; use amiga/build_tools.sh for current firmware.", file=sys.stderr)
    args.output.mkdir(parents=True, exist_ok=True)
    for name, stereo in [('PaulaVolume', False), ('PaulaStereo', True)]:
        (args.output/name).write_bytes(build(stereo))
