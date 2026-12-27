#ifndef BCM2712_HDMI_AUDIO_LIVE_H
#define BCM2712_HDMI_AUDIO_LIVE_H
/* CPU0 publishes run/reset/stop; CPU1 owns the PCM session and renderer. */
enum cm5_live_state {
    CM5_LIVE_IDLE, CM5_LIVE_RUN, CM5_LIVE_PAUSE,
    CM5_LIVE_PAUSED, CM5_LIVE_STOP, CM5_LIVE_STOPPED
};
void cm5_live_arm(void);
void cm5_live_disarm(void);
void cm5_live_guest_reset_begin(void);
void cm5_live_guest_reset_end(void);
void bcm2712_hdmi_live_worker(void);
#endif
