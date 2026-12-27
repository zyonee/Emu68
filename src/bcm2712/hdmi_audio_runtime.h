#ifndef BCM2712_HDMI_AUDIO_RUNTIME_H
#define BCM2712_HDMI_AUDIO_RUNTIME_H

#include "hdmi_audio_pcm.h"

/* One cold-boot request, CPU0 publishes and CPU1 consumes. No restart. */
enum cm5_runtime_state {
    CM5_RT_IDLE, CM5_RT_REQUESTED, CM5_RT_READY, CM5_RT_GO,
    CM5_RT_RUNNING, CM5_RT_DONE, CM5_RT_CANCELLED
};
struct cm5_runtime_gate { unsigned state; };
bool cm5_runtime_request(struct cm5_runtime_gate *);
bool cm5_runtime_ready(struct cm5_runtime_gate *);
bool cm5_runtime_go(struct cm5_runtime_gate *);
bool cm5_runtime_take(struct cm5_runtime_gate *);
bool cm5_runtime_finish(struct cm5_runtime_gate *);
void cm5_runtime_cancel(struct cm5_runtime_gate *);
unsigned cm5_runtime_state(const struct cm5_runtime_gate *);

#define CM5_RUNTIME_RATE 48000u
#define CM5_RUNTIME_SECONDS 96u
#define CM5_RUNTIME_FRAMES (CM5_RUNTIME_RATE * CM5_RUNTIME_SECONDS)

/* Single owner (CPU1 on target). Return after a bounded session. */
unsigned cm5_runtime_pcm_test(const struct cm5_tone_io *);

/* Target glue, linked only for the C4 diagnostic. */
extern struct cm5_runtime_gate cm5_runtime_gate;
void bcm2712_hdmi_runtime_worker(void);

#endif
