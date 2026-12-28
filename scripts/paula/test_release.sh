#!/bin/sh
# AI-generated Stage 8F release regression entry point. Run from source root.
# Pass the previous tested source ref to compare core PCM/DMA/IRQ streams.
set -eu
ref=${1:-HEAD}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
export PYTHONDONTWRITEBYTECODE=1
python3 scripts/paula/test_build_config.py
sh scripts/paula/test_cm5_hdmi_pcm.sh
sh scripts/paula/test_cm5_capture.sh
sh scripts/paula/test_cm5_cache.sh
sh scripts/paula/test_cm5_ppc_lock.sh
sh scripts/paula/test_cm5_ppc_policy.sh
sh scripts/paula/test_cm5_boot_diag.sh
sh scripts/paula/test_cm5_live.sh
for test in boot_config startup_overlay analog_filter manual_audio volume_attach \
    period_attach hardware_volume copper_observation chip_observation subframe_timing \
    mixer_control mixer_discovery guest_probe capture_format; do
    printf '\n== %s ==\n' "$test"
    sh "scripts/paula/test_$test.sh"
done
python3 scripts/paula/test_cli.py
python3 scripts/paula/test_mixer_tools.py
for test in test_interpolation test_sinc_spectrum; do
    ${CXX:-c++} -std=c++17 -O2 -DPAULA_DMA_BLOCK_QUEUE -Iinclude -Isrc/raspi/paula \
        "scripts/paula/$test.cpp" src/raspi/paula/paula.cpp -o "$work/$test"
    "$work/$test"
done
sh scripts/paula/test_performance.sh "$ref"
printf '\nPaula host release regression suite passed. Target build and hardware tests are separate.\n'
