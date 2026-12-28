#!/bin/sh
# AI-generated CM5-C2/C3/C4/E2/E3 host regression; run from source root.
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -Isrc/bcm2712 \
    scripts/paula/test_cm5_hdmi_tone.c src/bcm2712/hdmi_audio_tone.c \
    src/bcm2712/hdmi_audio_pcm.c src/bcm2712/hdmi_audio_runtime.c -o "$work/test"
"$work/test"
# Check the live guard probe path as well as the standalone diagnostic.
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -DCM5_PAULA_HDMI -Iinclude -Isrc/bcm2712 \
    scripts/paula/test_cm5_hdmi_tone.c src/bcm2712/hdmi_audio_tone.c \
    src/bcm2712/hdmi_audio_pcm.c src/bcm2712/hdmi_audio_runtime.c -o "$work/live-test"
"$work/live-test"
