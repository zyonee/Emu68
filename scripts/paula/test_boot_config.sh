#!/bin/sh
# Run from the Emu68 source root. No ARM or Amiga toolchain required.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
inc='-Iinclude -Isrc/raspi/paula'
flags='-DPAULA_HDMI -DPAULA_DIAGNOSTICS -DPAULA_MIRROR_HOST_TEST -DPAULA_SAMPLE_HISTORY -DPAULA_EARLY_PREFETCH -DPAULA_DMA_BLOCK_QUEUE'
for defaults in '1 50 0' '3 0 1' '3 10 0'; do
    set -- $defaults
    ${CC:-cc} -std=c11 -O2 $inc $flags -DPAULA_AUDIO_CORE=$1 -DPAULA_REPLAY_LATENCY_MS=$2 -DPAULA_HDMI_PORT=$3 \
        scripts/paula/test_boot_config.c src/raspi/paula/paula_boot.c src/raspi/paula/paula_mirror.c src/raspi/paula/paula_probe.c -o "$work/test"
    "$work/test"
done
