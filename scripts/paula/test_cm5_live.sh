#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
inc='-Iinclude -Isrc/raspi/paula -Isrc/bcm2712'
flags='-DCM5_PAULA_HDMI -DPAULA_HDMI -DPAULA_CAPTURE -DPAULA_SAMPLE_HISTORY -DPAULA_EARLY_PREFETCH -DPAULA_DMA_BLOCK_QUEUE -DPAULA_MIRROR_HOST_TEST -DPAULA_STREAM_HOST_TEST -DPAULA_HDMI_PORT=0'
for name in paula_mirror paula_probe paula_boot; do
    ${CC:-cc} -std=c11 -O2 $inc $flags -c "src/raspi/paula/$name.c" -o "$work/$name.o"
done
for name in paula paula_live; do
    ${CXX:-c++} -std=c++17 -O2 $inc $flags -c "src/raspi/paula/$name.cpp" -o "$work/$name.o"
done
${CC:-cc} -std=c11 -O2 $inc $flags -c scripts/paula/test_cm5_live.c -o "$work/test.o"
${CXX:-c++} "$work"/*.o -o "$work/test"
"$work/test"
