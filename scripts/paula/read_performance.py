#!/usr/bin/env python3
"""Decode one or more read-only PaulaPerf snapshots on a host computer."""
import argparse
from pathlib import Path

MODE_NAMES = {0: 'nearest', 1 << 14: 'linear', 1 << 19: 'cubic',
              1 << 20: 'sinc', 1 << 21: 'blep'}
MODE_MASK = sum(MODE_NAMES)


# Zero-based PaulaProbe v1 word indices from include/paula_probe.h.
PP_FLAGS = 3
PP_PCM_FRAMES = 4
PP_DROPPED = 6
PP_CACHE_MISSES = 13
PP_NONZERO_FRAMES = 26
PP_PEAK_LEFT = 27
PP_PEAK_RIGHT = 28
PP_MAI_ERROR = 30
PP_RENDER_FRAMES = 33
PP_RESYNCS = 40
PP_RESYNC_SKIPPED = 41
PP_REPLAY_LAG_US = 42
PP_REPLAY_SILENT_FRAMES = 43
PP_SNAPSHOT_RETRIES = 44
PP_HISTORY_FAILURES = 63


def decode(path, cm5=False):
    words = [int(x, 16) for x in path.read_text().split()]
    if len(words) != 128 or words[:3] != [0x5041554c, 1, 128]:
        raise ValueError('not a complete PaulaProbe v1 snapshot')
    freq, sample_rate = words[32], words[31]
    work, peak, frames, over, heap = words[123:128]
    mode = MODE_NAMES.get(words[99] & MODE_MASK, 'invalid')
    if not words[99] & 0x80000000:
        mode = 'not applied'
    print(f'{path.name}: {mode}; sample/history heap {heap / 1048576:.2f} MiB')
    if frames and freq and sample_rate and words[PP_FLAGS] & 4:
        if peak > work or over > frames:
            raise ValueError('inconsistent interval; take another snapshot')
        avg = work / frames / freq
        print(f'  {frames} frames: average {avg * 1e6:.3f} us, '
              f'peak {peak / freq * 1e6:.3f} us, '
              f'{100 * avg * sample_rate:.2f}% of frame budget')
        print(f'  Frames over budget: {over} ({100 * over / frames:.3f}%)')
    else:
        print('  No active performance interval (disabled, profiling off, or not yet reported)')
    print(f'  Replay lag: {words[PP_REPLAY_LAG_US]} us; '
          f'cumulative silent frames: {words[PP_REPLAY_SILENT_FRAMES]}; '
          f'cache misses: {words[PP_CACHE_MISSES]}; event drops: {words[PP_DROPPED]}; '
          f'history failures: {words[PP_HISTORY_FAILURES]}')
    print(f'  Resyncs: {words[PP_RESYNCS]}; '
          f'events skipped during resync: {words[PP_RESYNC_SKIPPED]}; '
          f'snapshot retries: {words[PP_SNAPSHOT_RETRIES]}; '
          f'flags: 0x{words[PP_FLAGS]:08x}; MAI error: {words[PP_MAI_ERROR]}')
    print(f'  Cumulative frames: rendered {words[PP_RENDER_FRAMES]}, '
          f'submitted {words[PP_PCM_FRAMES]}, nonzero {words[PP_NONZERO_FRAMES]}')
    print(f'  Cumulative output peaks: L=0x{words[PP_PEAK_LEFT]:08x}, '
          f'R=0x{words[PP_PEAK_RIGHT]:08x} (not a clipping count)')
    if cm5:
        # D2.1 repurposes these words only in live CM5 builds.
        addr, actual, expect, mask = words[51:55]
        if addr:
            print(f'  CM5 guard failure: address low32=0x{addr:08x}, '
                  f'actual=0x{actual:08x}, expected=0x{expect:08x}, mask=0x{mask:08x}')
        else:
            print('  CM5 guard failure: none latched')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cm5', action='store_true',
                        help='decode D2.1 guard words from live CM5 snapshots')
    parser.add_argument('files', nargs='+', type=Path)
    args = parser.parse_args()
    for path in args.files:
        try:
            decode(path, cm5=args.cm5)
        except (OSError, ValueError) as exc:
            parser.exit(1, f'{path}: {exc}\n')


if __name__ == '__main__':
    main()
