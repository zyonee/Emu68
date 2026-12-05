#!/usr/bin/env python3
"""Decode one or more read-only PaulaPerf snapshots on a host computer."""
import argparse
from pathlib import Path

MODE_NAMES = {0: 'nearest', 1 << 14: 'linear', 1 << 19: 'cubic',
              1 << 20: 'sinc', 1 << 21: 'blep'}
MODE_MASK = sum(MODE_NAMES)


def decode(path):
    words = [int(x, 16) for x in path.read_text().split()]
    if len(words) != 128 or words[:3] != [0x5041554c, 1, 128]:
        raise ValueError('not a complete PaulaProbe v1 snapshot')
    freq, sample_rate = words[32], words[31]
    work, peak, frames, over, heap = words[123:128]
    mode = MODE_NAMES.get(words[99] & MODE_MASK, 'invalid')
    if not words[99] & 0x80000000:
        mode = 'not applied'
    print(f'{path.name}: {mode}; sample/history heap {heap / 1048576:.2f} MiB')
    if frames and freq and sample_rate and words[3] & 4:
        if peak > work or over > frames:
            raise ValueError('inconsistent interval; take another snapshot')
        avg = work / frames / freq
        print(f'  {frames} frames: average {avg * 1e6:.3f} us, '
              f'peak {peak / freq * 1e6:.3f} us, '
              f'{100 * avg * sample_rate:.2f}% of frame budget')
        print(f'  Frames over budget: {over} ({100 * over / frames:.3f}%)')
    else:
        print('  No active performance interval (disabled, profiling off, or not yet reported)')
    print(f'  Replay lag: {words[42]} us; cumulative silent frames: {words[43]}; '
          f'cache misses: {words[13]}; event drops: {words[6]}; '
          f'history failures: {words[63]}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('files', nargs='+', type=Path)
    args = parser.parse_args()
    for path in args.files:
        try:
            decode(path)
        except (OSError, ValueError) as exc:
            parser.exit(1, f'{path}: {exc}\n')


if __name__ == '__main__':
    main()
