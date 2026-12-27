/* Independent fork: CM5-C4 one-shot CPU1 PCM test, no Paula/bus activity. */
#include "hdmi_audio_runtime.h"

struct cm5_runtime_gate cm5_runtime_gate;

static bool transition(struct cm5_runtime_gate *g, unsigned from, unsigned to)
{
    return __atomic_compare_exchange_n(&g->state,&from,to,false,
                                       __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
bool cm5_runtime_request(struct cm5_runtime_gate *g)
{ return transition(g,CM5_RT_IDLE,CM5_RT_REQUESTED); }
bool cm5_runtime_ready(struct cm5_runtime_gate *g)
{ return transition(g,CM5_RT_REQUESTED,CM5_RT_READY); }
bool cm5_runtime_go(struct cm5_runtime_gate *g)
{ return transition(g,CM5_RT_READY,CM5_RT_GO); }
bool cm5_runtime_take(struct cm5_runtime_gate *g)
{ return transition(g,CM5_RT_GO,CM5_RT_RUNNING); }
bool cm5_runtime_finish(struct cm5_runtime_gate *g)
{ return transition(g,CM5_RT_RUNNING,CM5_RT_DONE); }
void cm5_runtime_cancel(struct cm5_runtime_gate *g)
{
    /* Startup cancellation cannot revoke a running owner's session. */
    unsigned state=cm5_runtime_state(g);
    while (state<CM5_RT_RUNNING &&
           !__atomic_compare_exchange_n(&g->state,&state,CM5_RT_CANCELLED,
                                        false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {}
}
unsigned cm5_runtime_state(const struct cm5_runtime_gate *g)
{ return __atomic_load_n(&g->state,__ATOMIC_ACQUIRE); }

static void samples(unsigned frame, int32_t *left, int32_t *right)
{
    *left=*right=0;
    /* Five seconds silence, six L/R/both cycles of 15 s, one second tail. */
    if (frame<5u*CM5_RUNTIME_RATE || frame>=95u*CM5_RUNTIME_RATE) return;
    unsigned t=frame-5u*CM5_RUNTIME_RATE;
    unsigned pos=t%(5u*CM5_RUNTIME_RATE);
    unsigned channel=(t/(5u*CM5_RUNTIME_RATE))%3u;
    unsigned phase=t%48u, ramp=480u;
    if (pos<ramp) ramp=pos;
    if (5u*CM5_RUNTIME_RATE-1u-pos<ramp) ramp=5u*CM5_RUNTIME_RATE-1u-pos;
    int32_t sample=((int32_t)(phase<24u?phase:48u-phase)-12)*20000;
    sample=sample*(int32_t)ramp/480;
    if (channel!=1u) *left=sample;
    if (channel!=0u) *right=sample;
}

unsigned cm5_runtime_pcm_test(const struct cm5_tone_io *io)
{
    struct cm5_pcm pcm={0};
    if (!cm5_pcm_open(&pcm,io)) return 7u;
    io->report(io->ctx,"PCM_TEST_SECONDS",CM5_RUNTIME_SECONDS);
    if (!cm5_pcm_start(&pcm)) {
        bool restored=cm5_pcm_close(&pcm);
        io->report(io->ctx,"RESULT",restored?5u:4u);
        return restored?5u:4u;
    }
    const uint64_t start=io->ticks(io->ctx);
    uint64_t progress=start, guard=start, words=0;
    unsigned result=0, waits=0;
    bool lost=false;
    while (pcm.frames<CM5_RUNTIME_FRAMES) {
        uint64_t now=io->ticks(io->ctx);
        if (now-start>=100u*io->hz) { result=2u; break; }
        /* Mode changes/hotplug are not supported. Detect visible drift
         * without racing a restore of stale registers into a new mode. */
        if (now-guard>=io->hz/100u) {
            guard=now;
            if (!cm5_pcm_session_matches(&pcm)) {
                lost=true; result=6u; break;
            }
        }
        int32_t left,right;
        samples((unsigned)pcm.frames,&left,&right);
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
    if (!lost && !cm5_pcm_session_matches(&pcm)) lost=true;
    if (lost) {
        /* Do not write to a controller whose mode/ownership changed.
         * No retry or recovery until cold boot. */
        result=6u;
        pcm.active=false; pcm.started=false;
        io->report(io->ctx,"RESTORE_SKIPPED",1u);
    } else if (!cm5_pcm_close(&pcm)) result=4u;
    io->report(io->ctx,"FRAMES",(uint32_t)pcm.frames);
    io->report(io->ctx,"WORDS",(uint32_t)pcm.words);
    io->report(io->ctx,"ELAPSED_MS",(uint32_t)(elapsed*1000u/io->hz));
    io->report(io->ctx,"FIFO_WAITS",waits);
    io->report(io->ctx,"PARTIAL_FRAME",complete?0u:1u);
    if (!lost) io->report(io->ctx,"RESTORED_PACKET_CFG",pcm.restored_cfg);
    io->report(io->ctx,"RESULT",result);
    return result;
}
