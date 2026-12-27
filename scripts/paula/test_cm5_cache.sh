#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Iinclude -Isrc/raspi/paula \
    -DCM5_PAULA_CAPTURE_TEST -DCM5_PAULA_CACHE_TEST -DPAULA_CAPTURE -DPAULA_DIAGNOSTICS -DPAULA_MIRROR_HOST_TEST \
    scripts/paula/test_cm5_cache.c src/raspi/paula/paula_mirror.c src/raspi/paula/paula_probe.c -o "$work/test"
"$work/test"
