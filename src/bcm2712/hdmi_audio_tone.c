/* Independent fork: bounded CM5-C2/C3 PCM diagnostics.
 * All hardware operations live in hdmi_audio_pcm.c.
 */
#include "hdmi_audio_tone.h"
#define RATE 48000u
#define PRIME_FRAMES (5u*RATE)

static int32_t sample_at(unsigned frame)
{
    unsigned phase=frame%48u, pos=frame%48000u;
    unsigned ramp=pos<480u?pos:pos>=47520u?47999u-pos:480u;
    int32_t sample=((int32_t)(phase<24u?phase:48u-phase)-12)*20000;
    return sample*(int32_t)ramp/480;
}


static void run(const struct cm5_tone_io *io, bool continuous)
{
    struct cm5_pcm pcm={0};
    const unsigned segment_frames=(continuous?5u:1u)*RATE;
    const unsigned total=PRIME_FRAMES+3u*segment_frames+(continuous?RATE:0u);
    if (!cm5_pcm_open(&pcm,io)) return;
    io->report(io->ctx,"PRIME_FRAMES",PRIME_FRAMES);
    io->report(io->ctx,continuous?"PCM_TEST_SECONDS":"TONE_LEFT_RIGHT_BOTH",
               continuous?21u:1u);
    if (!cm5_pcm_start(&pcm)) { cm5_pcm_close(&pcm); return; }
    uint64_t start=io->ticks(io->ctx), progress=start, words=0;
    uint64_t max_ticks=(continuous?23u:9u)*io->hz;
    uint32_t result=0;
    unsigned waits=0;
    while (pcm.frames<total) {
        uint64_t now=io->ticks(io->ctx);
        if (now-start>=max_ticks) { result=2u; break; }
        unsigned frame=(unsigned)pcm.frames;
        int32_t left=0,right=0;
        if (frame>=PRIME_FRAMES && frame<PRIME_FRAMES+3u*segment_frames) {
            unsigned t=frame-PRIME_FRAMES;
            unsigned segment=t/segment_frames;
            int32_t sample;
            if (continuous) {
                /* A sustained 1 kHz triangle, with 10 ms ramps only at
                 * channel transitions. Unlike C2, no per-second gaps. */
                unsigned pos=t%segment_frames, ramp=480u;
                if (pos<480u) ramp=pos;
                if (segment_frames-1u-pos<ramp) ramp=segment_frames-1u-pos;
                unsigned phase=t%48u;
                sample=((int32_t)(phase<24u?phase:48u-phase)-12)*20000;
                sample=sample*(int32_t)ramp/480;
            } else sample=sample_at(t);
            if (segment!=1u) left=sample;
            if (segment!=0u) right=sample;
        }
        enum cm5_pcm_result r=cm5_pcm_submit(&pcm,left,right);
        if (r==CM5_PCM_FAULT) { result=5u; break; }
        if (pcm.words!=words) { words=pcm.words; progress=now; }
        if (r==CM5_PCM_WAIT) {
            waits++;
            if (now-progress>=io->hz/100u) { result=3u; break; }
        }
    }
    uint64_t elapsed=io->ticks(io->ctx)-start;
    bool complete=!pcm.right_pending;
    if (!cm5_pcm_close(&pcm)) result=4u;
    io->report(io->ctx,"FRAMES",(uint32_t)pcm.frames);
    if (continuous) {
        io->report(io->ctx,"WORDS",(uint32_t)pcm.words);
        io->report(io->ctx,"ELAPSED_MS",(uint32_t)(elapsed*1000u/io->hz));
        io->report(io->ctx,"FIFO_WAITS",waits);
        io->report(io->ctx,"PARTIAL_FRAME",complete?0u:1u);
    }
    io->report(io->ctx,"FINAL_MAI_CTL",pcm.final_ctl);
    io->report(io->ctx,"FINAL_PACKET_STATUS",pcm.final_stat);
    io->report(io->ctx,"RESULT",result);
    io->report(io->ctx,"RESTORED_PACKET_CFG",pcm.restored_cfg);
}
void bcm2712_hdmi_audio_tone(const struct cm5_tone_io *io) { run(io,false); }
void bcm2712_hdmi_audio_pcm_test(const struct cm5_tone_io *io) { run(io,true); }
