#!/bin/sh
# Run from the source root, passing the Git ref of the unmodified comparison baseline.
set -eu
ref=${1:-HEAD}
mode=${2:-}
case "$mode" in ""|--timing-only) ;; *) echo "Unknown comparison mode: $mode" >&2; exit 2;; esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
base=src/raspi/paula
for name in paula.cpp paula.h paula_sinc_table.h paula_blep_table.h; do
    git show "$ref:$base/$name" > "$work/$name"
done
flags='-std=c++17 -O3 -DPAULA_DMA_BLOCK_QUEUE -Iinclude'
${CXX:-c++} $flags -I"$work" scripts/paula/test_performance.cpp "$work/paula.cpp" -o "$work/baseline"
${CXX:-c++} $flags -I"$base" scripts/paula/test_performance.cpp "$base/paula.cpp" -o "$work/optimized"
"$work/baseline" "$mode" > "$work/base.pcm"
"$work/optimized" "$mode" > "$work/new.pcm"
cmp "$work/base.pcm" "$work/new.pcm"
if [ "$mode" = --timing-only ]; then
    echo "17 scenarios: identical DMA byte addresses, IRQ and reload streams (PCM not compared)"
else
    echo "17 scenarios: bit-identical float PCM, DMA byte addresses, IRQ and reload streams"
fi
echo 'Baseline:'
"$work/baseline" bench
echo 'Optimized:'
"$work/optimized" bench
