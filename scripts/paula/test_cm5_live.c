/* AI-assisted host regression of the actual shared CM5 render loop.
 * Simulated clock, PCM transport and CPU0 page reads; no hardware claims. */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "hdmi_audio_live.h"
#include "hdmi_audio_pcm.h"
#include "paula_boot.h"
#include "paula_probe.h"
#include "paula_live.h"
#include "paula_mirror.h"
#include "paula_replay.h"
#include "paula_timed_frame.h"

static uint64_t now;
static unsigned control, mode, nonzero, requests;
static int32_t saved_l,saved_r;
static uint64_t last_frame;
static unsigned cm5_live_state(void) { return control; }
uint64_t paula_stream_host_ticks(void) { return now+=100u; }
uint64_t paula_mirror_host_ticks(void) { return now; }
int paula_cm5_host_read_page(uint32_t addr,uint8_t *page)
{
    (void)addr; memset(page,0x55,256); return 1;
}
bool cm5_pcm_session_matches(const struct cm5_pcm *pcm)
{ (void)pcm; return mode!=2u; }
enum cm5_pcm_result cm5_pcm_submit(struct cm5_pcm *pcm,int32_t l,int32_t r)
{
    if (mode==1u) return CM5_PCM_WAIT;
    if (!pcm->right_pending) {
        saved_l=l; saved_r=r; last_frame=pcm->frames;
        pcm->right_pending=true; ++pcm->words; ++requests;
        return CM5_PCM_WAIT;
    }
    assert(l==saved_l && r==saved_r && pcm->frames==last_frame);
    pcm->right_pending=false;
    ++pcm->words; ++pcm->frames;
    if (l||r) ++nonzero;
    if (paula_mirror_service_pending()) paula_mirror_service();
    if (pcm->frames==1024u) control=CM5_LIVE_PAUSE;
    return CM5_PCM_OK;
}
#include "../../src/raspi/paula/paula_stream.inc"

int main(void)
{
    const struct cm5_tone_io io={0};
    struct cm5_pcm pcm={.io=&io};
    paula_boot=(paula_boot_config){.enabled=1,.core=1,.volume=100,
        .stereo=100,.analog=PAULA_ANALOG_RAW,.timing=PAULA_TIMING_SUBFRAME};
    assert(paula_probe_init(0,0));
    assert(paula_mirror_enable(malloc));
    paula_mirror_capture(0xdff0a0,0,2);
    paula_mirror_capture(0xdff0a2,0x100,2);
    paula_mirror_capture(0xdff0a4,128,2);
    paula_mirror_capture(0xdff0a6,200,2);
    paula_mirror_capture(0xdff0a8,64,2);
    paula_mirror_capture(0xdff096,0x8201,2);
    control=CM5_LIVE_RUN;
    assert(cm5_render(&pcm,48000000u)==8u);
    assert(pcm.frames==1024 && pcm.words==2048 && requests==1024 && nonzero);
    assert(paula_probe_get(PP_CACHE_FETCHES)>0 && paula_probe_get(PP_PCM_FRAMES)==1024);
    /* Model a parked worker and CPU0 reset. No old DMA/event data survives. */
    paula_cm5_probe_reset_runtime();
    assert(paula_mirror_enable(NULL));
    pcm=(struct cm5_pcm){.io=&io};
    control=CM5_LIVE_RUN; nonzero=0;
    assert(cm5_render(&pcm,48000000u)==8u);
    assert(pcm.frames==1024 && !nonzero && !paula_probe_get(PP_CACHE_FETCHES));
    pcm=(struct cm5_pcm){.io=&io};
    control=CM5_LIVE_RUN; mode=1;
    assert(cm5_render(&pcm,48000000u)==3u && !pcm.frames);
    pcm=(struct cm5_pcm){.io=&io};
    control=CM5_LIVE_RUN; mode=2;
    assert(cm5_render(&pcm,48000000u)==6u && pcm.frames<1024);
    paula_mirror_prefetch(0x800,256);
    assert(paula_mirror_pending_hint());
    paula_cm5_mirror_disable();
    assert(!paula_mirror_pending_hint() && !paula_mirror_service_pending() &&
           !(paula_probe_get(PP_FLAGS)&PP_FLAG_ARMED));
    puts("CM5-D2 live: actual renderer/cache, stereo retry, pause/reset silence, FIFO timeout and mode rejection passed");
    return 0;
}
