#!/bin/sh
# Run from the Emu68 source root; no target toolchain required.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CXX:-c++} -std=c++17 -O2 -Wall -Wextra -Iinclude -Isrc/raspi/paula \
    scripts/paula/test_analog_filter.cpp -o "$work/test"
"$work/test"
