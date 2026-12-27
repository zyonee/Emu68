#ifndef BCM2712_HDMI_AUDIO_TONE_H
#define BCM2712_HDMI_AUDIO_TONE_H
#include "hdmi_audio_pcm.h"
void bcm2712_hdmi_audio_tone(const struct cm5_tone_io *io);
void bcm2712_hdmi_audio_pcm_test(const struct cm5_tone_io *io);
#endif
