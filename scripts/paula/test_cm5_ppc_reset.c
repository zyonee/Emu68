/* CM5-P5: execute the actual CPU0 reset control with mocked core/hardware
 * acknowledgements. This is not a hardware or PPC JIT execution test. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include "hdmi_audio_live.h"
#include "paula_probe.h"

static struct { bool ppc_enable; } globals;
static unsigned control, flags, probe_clears, mirror_clears, cia_seeds;
static bool worker_ack, allocation_ok, capture, ppc_parked;
static uint64_t ticks;
static unsigned cm5_live_state(void) { return control; }
static bool change(unsigned from,unsigned to)
{
    if (control!=from) return false;
    control=to;
    return true;
}
static void cm5_boot_flag(unsigned bits) { flags |= bits; }
static void cm5_live_signal(void) {}
static void paula_cm5_mirror_disable(void) { capture=false; }
void cm5_live_disarm(void) { control=CM5_LIVE_STOP; capture=false; }
static uint64_t bcm2712_cntpct(void) { return ticks++; }
static uint64_t bcm2712_cntfrq(void) { return 10; }
static void cm5_reset_yield(void)
{
    if (control==CM5_LIVE_PAUSE && worker_ack) control=CM5_LIVE_PAUSED;
}
static void check_quiescence(void)
{
    assert(control==CM5_LIVE_PAUSED);
    assert(!globals.ppc_enable || ppc_parked);
}
void paula_cm5_probe_reset_runtime(void)
{
    check_quiescence();
    assert(!capture);
    ++probe_clears;
}
static bool paula_mirror_enable(void *allocate)
{
    check_quiescence();
    assert(!allocate && !capture);
    ++mirror_clears;
    if (allocation_ok) capture=true;
    return allocation_ok;
}
static void paula_mirror_cia_seed(unsigned pra,unsigned ddra)
{
    check_quiescence();
    assert(capture && pra==0 && ddra==0);
    ++cia_seeds;
}
#define kprintf(...) ((void)0)
#include "hdmi_audio_reset.inc"

static void init(unsigned state, bool ppc, bool audio_ack)
{
    control=state; globals.ppc_enable=ppc; worker_ack=audio_ack;
    ticks=flags=probe_clears=mirror_clears=cia_seeds=0;
    capture=state==CM5_LIVE_RUN;
    allocation_ok=true; ppc_parked=false;
}
int main(void)
{
    /* Cold boot never arms a previously inactive session. */
    init(CM5_LIVE_IDLE,true,true);
    cm5_live_guest_reset_begin(false);
    cm5_live_guest_reset_end(false,false);
    assert(control==CM5_LIVE_IDLE && !capture && !flags && !probe_clears);
    assert(!cm5_live_reset_pending() && !cm5_live_reset_active());
    init(CM5_LIVE_PAUSED,true,true);
    ppc_parked=true;
    cm5_live_guest_reset_begin(true);
    cm5_live_guest_reset_end(true,true);
    assert(control==CM5_LIVE_STOP && !probe_clears);

    /* Exhaustive acknowledgement and link matrix. */
    for (unsigned ppc=0; ppc<2; ++ppc)
        for (unsigned cpu3=0; cpu3<2; ++cpu3)
            for (unsigned cpu1=0; cpu1<2; ++cpu1)
                for (unsigned link=0; link<2; ++link) {
                    init(CM5_LIVE_RUN,ppc,cpu1);
                    ppc_parked=cpu3;
                    assert(cm5_live_reset_active());
                    cm5_live_guest_reset_begin(cpu3);
                    assert(!cm5_live_reset_active());
                    assert(!probe_clears && !mirror_clears && !capture);
                    assert(cm5_live_reset_pending()==(cpu1 && (!ppc || cpu3)));
                    cm5_live_guest_reset_end(cpu3,link);
                    bool ok=cpu1 && (!ppc || (cpu3 && link));
                    assert(control==(ok ? CM5_LIVE_RUN : CM5_LIVE_STOP));
                    assert(capture==ok && probe_clears==ok &&
                           mirror_clears==ok && cia_seeds==ok);
                    assert(!!(flags&CM5_BF_RESET_DISARM)==(ppc && !ok));
                    assert(!!(flags&CM5_BF_RESET_REARMED)==(ppc && ok));
                    /* Late acknowledgements cannot revive a stopped session. */
                    if (!ok) {
                        ppc_parked=worker_ack=true;
                        cm5_live_guest_reset_begin(true);
                        cm5_live_guest_reset_end(true,true);
                        assert(control==CM5_LIVE_STOP && !capture && !probe_clears);
                    }
                }
    init(CM5_LIVE_RUN,true,true);
    ppc_parked=true;
    cm5_live_guest_reset_begin(true);
    allocation_ok=false;
    cm5_live_guest_reset_end(true,true);
    assert(control==CM5_LIVE_STOP && !capture && !cia_seeds);
    assert(flags&CM5_BF_RESET_DISARM);

    /* A second reset must use new evidence, not sticky success flags. */
    init(CM5_LIVE_RUN,true,true);
    ppc_parked=true;
    cm5_live_guest_reset_begin(true);
    cm5_live_guest_reset_end(true,true);
    assert(capture && probe_clears==1 && (flags&CM5_BF_RESET_REARMED));
    cm5_live_guest_reset_begin(true);
    cm5_live_guest_reset_end(true,true);
    assert(capture && probe_clears==2 && cia_seeds==2);
    ppc_parked=false;
    cm5_live_guest_reset_begin(false);
    cm5_live_guest_reset_end(false,true);
    assert(!capture && control==CM5_LIVE_STOP && probe_clears==2);
    assert(flags&CM5_BF_RESET_DISARM);
    puts("CM5-P5: actual reset control: two-core acknowledgements, link failure, late ACK, repeated reset and allocation failure passed");
}
