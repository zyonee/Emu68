#!/usr/bin/env python3
"""Read PDC1 binary or legacy PaulaDiag/PaulaCapture hex; export JSON and 24-bit WAV."""
# SPDX-License-Identifier: MIT
import argparse
import json
import struct
import wave
import zlib
from pathlib import Path

MAGIC = 0x50444331
END = 0x454e4421
PROBE_MAGIC = 0x5041554c
DIAG_MAGIC = 0x50444934
MAX_RECORDS = 8192
MAX_FRAMES = 240000
MAX_WORDS = 256 + 5 * 2 * MAX_RECORDS + 2 * MAX_FRAMES


def decode(path):
    with path.open('rb') as f:
        data = f.read(MAX_WORDS * 9 + 4096)
        if f.read(1):
            raise ValueError('capture exceeds maximum size')
    binary = data[:4] == b'PDC1'
    if binary:
        if len(data) < (12 + 256 + 2) * 4 or len(data) % 4:
            raise ValueError('truncated PDC1 capture')
        h = struct.unpack_from('>12I', data)
        if h[:7] != (MAGIC, 1, 12, 128, 5, 2, 24):
            raise ValueError('unsupported PDC1 format')
        n, m, frames, rate, hz = h[7:]
        if n > MAX_RECORDS or m > MAX_RECORDS or frames > MAX_FRAMES:
            raise ValueError('capture counts exceed capacity')
        if len(data) != 4 * (12 + 256 + 5 * (n + m) + 2 * frames + 2):
            raise ValueError('incorrect PDC1 size')
        end, crc = struct.unpack_from('>2I', data, len(data) - 8)
        if end != END or crc != zlib.crc32(data[:-8]):
            raise ValueError('missing completion marker or CRC32 mismatch')
        words = [v for (v,) in struct.iter_unpack('>I', data[48:-8])]
    else:
        try:
            tokens = data.split()
            if len(tokens) > MAX_WORDS or any(len(t) != 8 or any(c not in b'0123456789abcdefABCDEF' for c in t) for t in tokens):
                raise ValueError('invalid legacy hex words')
            words = [int(t, 16) for t in tokens]
        except ValueError as exc:
            raise ValueError('invalid legacy capture') from exc
    if len(words) < 256:
        raise ValueError('missing probe snapshots')
    before, after = words[:128], words[128:256]
    for s in (before, after):
        if s[:3] != [PROBE_MAGIC, 1, 128] or s[101] != DIAG_MAGIC or s[102]:
            raise ValueError('invalid or active probe snapshot')
    counts = after[103], after[104], after[109], after[31], after[32]
    if binary and counts != (n, m, frames, rate, hz):
        raise ValueError('header and snapshot disagree')
    n, m, frames, rate, hz = counts
    if n > MAX_RECORDS or m > MAX_RECORDS or frames > MAX_FRAMES:
        raise ValueError('capture counts exceed capacity')
    off = 256 + 5 * (n + m)
    # Historical PaulaDiag did not export PCM even on a PCM-capable build.
    if not binary and len(words) == off:
        frames = 0
    if len(words) != off + 2 * frames or (frames and rate != 48000):
        raise ValueError('invalid capture length or PCM rate')
    records = []
    for stream, start, count in ((0, 256, n), (1, 256 + 5 * n, m)):
        for i in range(start, start + 5 * count, 5):
            hi, lo, kind, a, b = words[i:i + 5]
            records.append(dict(stream=stream, ticks=(hi << 32) | lo,
                                kind=hex(kind), a=hex(a), b=hex(b)))
    pcm = bytearray()
    for v in words[off:]:
        if v >= 0x80000000:
            v -= 0x100000000
        if not -8388608 <= v <= 8388607:
            raise ValueError('invalid sign-extended PCM sample')
        pcm.extend(v.to_bytes(3, 'little', signed=True))
    meta = dict(format='PDC1' if binary else 'legacy-hex', counter_hz=hz,
                sample_rate=rate, frames=frames, trace_counts=[n, m],
                lost=[after[107], after[108]], before=before, after=after,
                records=records)
    return meta, pcm, words


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=Path)
    parser.add_argument('--output', type=Path, help='WAV output path (JSON uses the same stem)')
    parser.add_argument('--legacy-text', type=Path, help='also export original hex-word layout')
    args = parser.parse_args()
    try:
        meta, pcm, words = decode(args.report)
        wav = args.output or args.report.with_suffix('.wav')
        js = wav.with_suffix('.json')
        outputs = [js] + ([wav] if pcm else []) + ([args.legacy_text] if args.legacy_text else [])
        paths = [p.resolve() for p in outputs]
        if args.report.resolve() in paths or len(set(paths)) != len(paths):
            raise ValueError('output paths must be distinct from each other and the input')
        js.write_text(json.dumps(meta, indent=2) + '\n')
        if pcm:
            with wave.open(str(wav), 'wb') as out:
                out.setnchannels(2)
                out.setsampwidth(3)
                out.setframerate(meta['sample_rate'])
                out.writeframes(pcm)
            print(f"{meta['frames']} PCM frames ({meta['frames']/meta['sample_rate']:.3f} s): {wav}")
        if args.legacy_text:
            with args.legacy_text.open('w') as f:
                f.writelines(f'{v:08x}\n' for v in words)
        print(f"Trace counts {meta['trace_counts']}, lost {meta['lost']}: {js}")
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f'{args.report}: {exc}\n')


if __name__ == '__main__':
    main()
