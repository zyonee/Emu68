#!/bin/sh
# Run from the Emu68 source root.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
inc='-Iinclude -Isrc/raspi/paula'
flags='-DPAULA_HDMI -DPAULA_DIAGNOSTICS -DPAULA_MIRROR_HOST_TEST -DPAULA_SAMPLE_HISTORY -DPAULA_EARLY_PREFETCH'
${CC:-cc} -std=c11 -O2 -Wall -Wextra $inc $flags \
    scripts/paula/test_copper_observation.c src/raspi/paula/paula_mirror.c src/raspi/paula/paula_probe.c -o "$work/test"
"$work/test"
