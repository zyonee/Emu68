#!/bin/sh
# Run from the Emu68 source root; no target toolchain needed.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Iinclude \
    scripts/paula/test_mixer_control.c src/raspi/paula/paula_probe.c -o "$work/test"
"$work/test"
