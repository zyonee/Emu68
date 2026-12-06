#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Iinclude scripts/paula/test_capture_format.c -o "$work/test"
"$work/test" "$work/full.pdc" "$work/empty.pdc"
PYTHONDONTWRITEBYTECODE=1 python3 scripts/paula/test_capture_format.py "$work/full.pdc" "$work/empty.pdc"
