#!/bin/sh
# Run from the Emu68 source root. Optional output path, default ./PaulaMixer.
set -eu
${M68K_CC:-m68k-amigaos-gcc} -m68020 -mcrt=nix20 -O2 -Wall -Wextra -Iinclude \
    scripts/paula/amiga/paula_mixer.c -o "${1:-PaulaMixer}"
