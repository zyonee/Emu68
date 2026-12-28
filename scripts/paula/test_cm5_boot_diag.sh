#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
for flags in '' '-DCM5_PAULA_PPC_EXPERIMENTAL'; do
    ${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror $flags \
        -DCM5_PAULA_HDMI -DPAULA_HDMI -Iinclude -Isrc/bcm2712 \
        scripts/paula/test_cm5_boot_diag.c src/raspi/paula/paula_probe.c -o "$work/test"
    "$work/test"
done
