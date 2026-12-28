#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
for flags in '-DCM5_PAULA_HDMI' \
    '-DCM5_PAULA_HDMI -DCM5_PAULA_PPC_EXPERIMENTAL' \
    '-DCM5_PAULA_CAPTURE_TEST'; do
    ${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror $flags -Isrc/bcm2712 \
        scripts/paula/test_cm5_ppc_policy.c -o "$work/test"
    "$work/test"
done
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror \
    -DCM5_PAULA_HDMI -DCM5_PAULA_PPC_EXPERIMENTAL -Iinclude -Isrc/bcm2712 \
    scripts/paula/test_cm5_ppc_reset.c -o "$work/reset"
"$work/reset"
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Iinclude \
    scripts/paula/test_ppc_reset_wait.c -o "$work/wait"
"$work/wait"
