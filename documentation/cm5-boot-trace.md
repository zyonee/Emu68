# CM5 local boot trace

For diagnosing the BCM2712 boot failure reproduced in both upstream 31323005
and the rebased Paula branch, with all Paula options disabled.

Configure with `-DCM5_BOOT_TRACE=ON` on bcm2712/pistorm only. The option
defaults to OFF and is mutually exclusive with the Paula and CM5 HDMI probes.
It mirrors existing formatted CPU0 log messages to the top-left portion of
the existing splash framebuffer. A short tail of existing telemetry is
replayed first; live messages follow. The original UART/SWD telemetry is
unchanged. No additional Chip RAM, Split-Bus, HDMI audio, reset, or GPU
mailbox transactions are introduced.

The display is bounded to 640 pixels by 384 text pixels, 23 circular
numbered rows plus a heading, and a 30-second/256-line budget starting
after splash creation. Highest line number is newest; text may wrap.
A changed framebuffer geometry disables the sink. It does not show
anything before a usable splash exists, or guarantee display visibility
once the guest switches graphics modes. It can only show existing reset
logging within this window and while the splash is still visible.
This is a local diagnostic, not a general-purpose console or fix.
Framebuffer drawing can perturb timing; if Workbench starts, return
to a normal kernel rather than using the trace for daily operation.

Host cursor test:

    cc -std=c99 -Wall -Wextra -Werror scripts/paula/test_cm5_boot_trace.c -o /tmp/test_cm5_boot_trace
    /tmp/test_cm5_boot_trace
    python3 scripts/paula/test_build_config.py

Keep DTBs, overlays, ROM and AmigaOS drivers identical for A/B tests.
Photograph the last numbered lines after a stalled cold boot and, if
observable, the reset sequence. Remove the diagnostic overlay buptest;
the BCM2712 protocol supplies only a stub for that test.
