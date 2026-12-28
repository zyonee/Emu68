#ifndef BCM2712_HDMI_AUDIO_LIVE_H
#define BCM2712_HDMI_AUDIO_LIVE_H
#include <stdbool.h>
/* CPU0 publishes run/reset/stop; CPU1 owns the PCM session and renderer. */
enum cm5_live_state {
    CM5_LIVE_IDLE, CM5_LIVE_RUN, CM5_LIVE_PAUSE,
    CM5_LIVE_PAUSED, CM5_LIVE_STOP, CM5_LIVE_STOPPED
};
enum cm5_live_reset_action {
    CM5_RESET_IGNORE, CM5_RESET_PAUSE, CM5_RESET_DISARM
};
/* Never re-use an acknowledgement from an earlier reset. Cold boot and
 * permanently stopped sessions must not be rearmed by a guest reset. */
static inline enum cm5_live_reset_action
cm5_live_reset_policy(unsigned state, unsigned ppc_enabled, bool ppc_paused)
{
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
    if (ppc_enabled && ((state==CM5_LIVE_RUN && !ppc_paused) ||
                        state==CM5_LIVE_PAUSE || state==CM5_LIVE_PAUSED))
        return CM5_RESET_DISARM;
#else
    (void)ppc_enabled;
    (void)ppc_paused;
#endif
    return state==CM5_LIVE_RUN ? CM5_RESET_PAUSE : CM5_RESET_IGNORE;
}
void cm5_live_arm(void);
void cm5_live_disarm(void);
void cm5_live_guest_reset_begin(bool ppc_paused);
bool cm5_live_reset_active(void);
bool cm5_live_reset_pending(void);
void cm5_live_guest_reset_end(bool ppc_paused, bool link_ready);
void bcm2712_hdmi_live_worker(void);
#endif
