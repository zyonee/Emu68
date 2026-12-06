#!/bin/sh
# Build the supported GUI, CLI and capture tools from the repository root.
# Default output is ignored by Git; do not overwrite historical HUNK tools.
set -eu
out=${1:-build/paula-tools}
mkdir -p "$out"
sh scripts/paula/amiga/build_mixer.sh "$out/PaulaMixer"
sh scripts/paula/amiga/build_capture.sh "$out/PaulaCapture"
kind=0
for name in PaulaNearest PaulaLinear PaulaCubic PaulaSinc PaulaBlep PaulaVolume PaulaStereo PaulaPerf; do
    ${M68K_CC:-m68k-amigaos-gcc} -m68020 -mcrt=nix20 -O2 -fomit-frame-pointer -Wall -Wextra -Iinclude \
        -DPAULA_CLI_KIND="$kind" scripts/paula/amiga/paula_cli.c -o "$out/$name"
    kind=$((kind+1))
done
printf 'Paula tools and Workbench icon: %s\n' "$out"
