#!/bin/sh
# Run from the Emu68 source root. Optional output path, default ./PaulaMixer.
set -eu
output=${1:-PaulaMixer}
${M68K_CC:-m68k-amigaos-gcc} -m68020 -mcrt=nix20 -O2 -fomit-frame-pointer -Wall -Wextra -Iinclude \
    scripts/paula/amiga/paula_mixer.c -o "$output"
cp scripts/paula/amiga/PaulaMixer.info "$output.info"
