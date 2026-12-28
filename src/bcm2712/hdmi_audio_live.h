#ifndef BCM2712_HDMI_AUDIO_LIVE_H
#define BCM2712_HDMI_AUDIO_LIVE_H
/* CPU0 publishes run/reset/stop; CPU1 owns the PCM session and renderer. */
enum cm5_live_state {
    CM5_LIVE_IDLE, CM5_LIVE_RUN, CM5_LIVE_PAUSE,
    CM5_LIVE_PAUSED, CM5_LIVE_STOP, CM5_LIVE_STOPPED
};
enum cm5_live_reset_action {
    CM5_RESET_IGNORE, CM5_RESET_PAUSE, CM5_RESET_DISARM
};
/* A cold boot (IDLE) must not cancel the later initial arm. In the
 * concurrent case a guest reset cannot establish producer quiescence. */
static inline enum cm5_live_reset_action
cm5_live_reset_policy(unsigned state, unsigned ppc_enabled)
{
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
    if (ppc_enabled)
        return (state==CM5_LIVE_RUN || state==CM5_LIVE_PAUSE ||
                state==CM5_LIVE_PAUSED) ? CM5_RESET_DISARM : CM5_RESET_IGNORE;
#else
    (void)ppc_enabled;
#endif
    return state==CM5_LIVE_RUN ? CM5_RESET_PAUSE : CM5_RESET_IGNORE;
}
void cm5_live_arm(void);
void cm5_live_disarm(void);
void cm5_live_guest_reset_begin(void);
void cm5_live_guest_reset_end(void);
void bcm2712_hdmi_live_worker(void);
#endif
