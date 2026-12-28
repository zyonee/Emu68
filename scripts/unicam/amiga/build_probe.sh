#!/bin/sh
# Run from the Emu68 repository root.
set -eu
out=${1:-build/unicam-tools/C790Probe}
mkdir -p "$(dirname "$out")"
${M68K_CC:-m68k-amigaos-gcc} -m68020 -mcrt=nix20 -O2 -fomit-frame-pointer \
    -Wall -Wextra scripts/unicam/amiga/c790_probe.c -o "$out"
printf 'C790 device-tree probe: %s\n' "$out"
