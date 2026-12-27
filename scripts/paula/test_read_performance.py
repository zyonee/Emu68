#!/usr/bin/env python3
"""Regression for PaulaProbe v1 host performance and CM5 guard decoding."""
import contextlib
import io
from pathlib import Path
import tempfile

from read_performance import decode


def main():
    words = [0] * 128
    words[:3] = [0x5041554c, 1, 128]
    # Distinct sentinels detect index drift, including the historic +1 error.
    for index, value in {
        3: 7, 4: 48000, 6: 2, 13: 3, 26: 12000,
        27: 0x7fffff, 28: 0x123456, 30: 6, 31: 48000,
        32: 54000000, 33: 48000, 40: 14, 41: 86033,
        42: 23, 43: 17, 44: 19, 51: 0x7c720044, 52: 0x80090000,
        53: 0x80010000, 54: 0xffffffff, 63: 5,
        99: 0x80200000, 123: 2592000, 124: 1080,
        125: 48000, 126: 0, 127: 7602176,
    }.items():
        words[index] = value

    with tempfile.TemporaryDirectory() as work:
        path = Path(work) / 'profile.txt'

        def output(cm5=False):
            path.write_text(''.join(f'{word:08x}\n' for word in words))
            with contextlib.redirect_stdout(io.StringIO()) as result:
                decode(path, cm5=cm5)
            return result.getvalue()

        normal = output()
        assert 'blep; sample/history heap 7.25 MiB' in normal
        assert 'average 1.000 us, peak 20.000 us, 4.80%' in normal
        assert 'Replay lag: 23 us; cumulative silent frames: 17;' in normal
        assert 'cache misses: 3; event drops: 2; history failures: 5' in normal
        assert 'Resyncs: 14; events skipped during resync: 86033; snapshot retries: 19;' in normal
        assert 'MAI error: 6' in normal
        assert 'rendered 48000, submitted 48000, nonzero 12000' in normal
        assert 'L=0x007fffff, R=0x00123456 (not a clipping count)' in normal
        assert 'CM5 guard failure:' not in normal
        assert ('address low32=0x7c720044, actual=0x80090000, '
                'expected=0x80010000, mask=0xffffffff') in output(cm5=True)
        words[51:55] = [0] * 4
        words[123:127] = [0] * 4
        inactive = output(cm5=True)
        assert 'No active performance interval' in inactive
        assert 'CM5 guard failure: none latched' in inactive
        words[0] = 0
        try:
            output()
        except ValueError:
            pass
        else:
            raise AssertionError('invalid probe accepted')

    print('Paula performance decoding: timing, counters, CM5 guard and invalid ABI passed')


if __name__ == '__main__':
    main()
