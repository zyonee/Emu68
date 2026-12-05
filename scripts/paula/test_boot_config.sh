#!/bin/sh
# Run from the Emu68 source root. No ARM or Amiga toolchain required.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
inc='-Iinclude -Isrc/raspi/paula'
flags='-DPAULA_HDMI -DPAULA_DIAGNOSTICS -DPAULA_MIRROR_HOST_TEST -DPAULA_SAMPLE_HISTORY -DPAULA_EARLY_PREFETCH -DPAULA_DMA_BLOCK_QUEUE'
for port in 0 1; do
    ${CC:-cc} -std=c11 -O2 $inc $flags -DPAULA_HDMI_PORT=$port \
        scripts/paula/test_boot_config.c src/raspi/paula/paula_boot.c src/raspi/paula/paula_mirror.c src/raspi/paula/paula_probe.c -o "$work/test"
    "$work/test"
done
