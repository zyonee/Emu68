#!/bin/sh
# Run from the Emu68 source root; no target toolchain required.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
inc='-Iinclude -Isrc/raspi/paula'
flags='-DPAULA_DMA_BLOCK_QUEUE -DPAULA_SAMPLE_HISTORY'
${CXX:-c++} -std=c++17 -O2 -Wall -Wextra $inc $flags -c src/raspi/paula/paula.cpp -o "$work/core.o"
${CXX:-c++} -std=c++17 -O2 -Wall -Wextra $inc $flags -c src/raspi/paula/paula_live.cpp -o "$work/live.o"
${CC:-cc} -std=c11 -O2 $inc $flags -c src/raspi/paula/paula_probe.c -o "$work/probe.o"
${CXX:-c++} -std=c++17 -O2 -Wall -Wextra $inc $flags scripts/paula/test_subframe_timing.cpp "$work/core.o" "$work/live.o" "$work/probe.o" -o "$work/test"
"$work/test"
