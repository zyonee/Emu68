#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Iinclude -Isrc/raspi/paula \
    -DCM5_PAULA_HDMI -DPAULA_HDMI -DPAULA_CAPTURE -DPAULA_SAMPLE_HISTORY \
    -DPAULA_EARLY_PREFETCH -DPAULA_HDMI_PORT=0 \
    -DPAULA_MIRROR_HOST_TEST -DPAULA_PPC_LOCK_HOST_TEST \
    scripts/paula/test_cm5_ppc_lock.c src/raspi/paula/paula_mirror.c \
    src/raspi/paula/paula_probe.c -o "$work/test"
"$work/test"
