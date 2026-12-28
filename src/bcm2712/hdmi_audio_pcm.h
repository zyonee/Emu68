#ifndef BCM2712_HDMI_AUDIO_PCM_H
#define BCM2712_HDMI_AUDIO_PCM_H
#include "hdmi_audio_probe.h"
#include <stdbool.h>

struct cm5_tone_io {
    cm5_probe_read_fn read;
    void (*write)(void *, uint64_t, uint32_t);
    uint64_t (*ticks)(void *);
    cm5_probe_report_fn report;
    void *ctx;
    uint64_t hz;
};
/* Single owner, no allocation; initialize to {0}. IO must outlive session.
 * The open/close control-plane operations perform bounded packet handshakes.
 * submit is nonblocking: at most two status reads and two FIFO writes.
 * A WAIT means the caller MUST retry the same frame; a pending right word
 * is retained internally. Only OK consumes a complete stereo frame.
 * signed PCM is clipped to 24 bits. No implicit silence insertion.
 */
enum cm5_pcm_result { CM5_PCM_WAIT, CM5_PCM_OK, CM5_PCM_FAULT };
/* Mode registers owned by upstream video; snapshot only after validation. */
struct cm5_pcm_mode {
    uint32_t index, color, vid_ctl, verta;
};
struct cm5_pcm {
    const struct cm5_tone_io *io;
    struct cm5_pcm_mode mode;
    uint32_t cfg, ctl, old[9], packet[9];
    uint32_t right_word, phase, final_ctl, final_stat, restored_cfg;
    uint64_t frames, words;
    bool active, started, right_pending, fault;
};
bool cm5_pcm_open(struct cm5_pcm *, const struct cm5_tone_io *);
bool cm5_pcm_start(struct cm5_pcm *);
enum cm5_pcm_result cm5_pcm_submit(struct cm5_pcm *, int32_t left, int32_t right);
/* Read-only best-effort runtime guard, not a modeset synchronization lock. */
bool cm5_pcm_session_matches(const struct cm5_pcm *);
bool cm5_pcm_close(struct cm5_pcm *);
#endif
