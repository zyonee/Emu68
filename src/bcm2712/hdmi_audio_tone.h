#ifndef BCM2712_HDMI_AUDIO_TONE_H
#define BCM2712_HDMI_AUDIO_TONE_H
#include "hdmi_audio_probe.h"

struct cm5_tone_io {
    cm5_probe_read_fn read;
    void (*write)(void *, uint64_t, uint32_t);
    uint64_t (*ticks)(void *);
    cm5_probe_report_fn report;
    void *ctx;
    uint64_t hz;
};
void bcm2712_hdmi_audio_tone(const struct cm5_tone_io *io);
#endif
