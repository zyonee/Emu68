#ifndef BCM2712_HDMI_AUDIO_PROBE_H
#define BCM2712_HDMI_AUDIO_PROBE_H

#include <stdint.h>

typedef uint32_t (*cm5_probe_read_fn)(void *, uint64_t);
typedef void (*cm5_probe_report_fn)(void *, const char *, uint32_t);

void bcm2712_hdmi_audio_probe(cm5_probe_read_fn read_reg,
                             cm5_probe_report_fn report, void *ctx);
#endif
