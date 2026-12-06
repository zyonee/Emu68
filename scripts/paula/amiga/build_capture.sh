#!/bin/sh
# Run from the Emu68 source root. Optional output path, default ./PaulaCapture.
set -eu
${M68K_CC:-m68k-amigaos-gcc} -m68020 -mcrt=nix20 -O2 -fomit-frame-pointer -Wall -Wextra -Iinclude \
    scripts/paula/amiga/paula_capture.c -o "${1:-PaulaCapture}"
