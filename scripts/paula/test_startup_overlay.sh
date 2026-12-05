#!/bin/sh
# Run from the Emu68 source root. No ARM or Amiga toolchain required.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
inc='-Iinclude -Isrc/raspi/paula'
flags='-DPAULA_DMA_BLOCK_QUEUE -DPAULA_DIAGNOSTICS'
${CXX:-c++} -std=c++17 -O2 $inc $flags -c src/raspi/paula/paula.cpp -o "$work/core.o"
${CXX:-c++} -std=c++17 -O2 $inc $flags -c src/raspi/paula/paula_live.cpp -o "$work/live.o"
for mode in NEAREST LINEAR CUBIC SINC BLEP; do
    default=''
    if [ "$mode" != NEAREST ]; then default="-DPAULA_DEFAULT_$mode=1"; fi
    ${CC:-cc} -std=c11 -O2 $inc $flags $default -c src/raspi/paula/paula_probe.c -o "$work/probe.o"
    ${CXX:-c++} -std=c++17 -O2 $inc $flags $default scripts/paula/test_startup_overlay.cpp \
        "$work/core.o" "$work/live.o" "$work/probe.o" -o "$work/test"
    "$work/test"
done
