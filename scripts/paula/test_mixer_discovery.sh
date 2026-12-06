#!/bin/sh
# Run from repository root; no target toolchain needed.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Iinclude \
    scripts/paula/test_mixer_discovery.c -o "$work/test"
"$work/test"
python3 scripts/paula/test_mixer_icon.py
