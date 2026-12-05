#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CXX:-c++} -std=c++17 -O2 -Wall -Wextra -DPAULA_DMA_BLOCK_QUEUE \
    -Isrc/raspi/paula scripts/paula/test_hardware_volume.cpp \
    src/raspi/paula/paula.cpp -o "$work/volume"
"$work/volume"
