/* Independent fork: BCM2712 HDMI0 Paula runtime. MPL-2.0. */
#include "support.h"
#include "globals.h"
#include "bcm2712_rp1.h"
#include "hdmi_audio_pcm.h"
#include "hdmi_audio_live.h"
#include "paula_boot_diag.h"
#include "paula_boot.h"
#include "paula_probe.h"
#include "../raspi/paula/paula_live.h"
#include "../raspi/paula/paula_mirror.h"
#include "../raspi/paula/paula_replay.h"
#include "../raspi/paula/paula_timed_frame.h"

static unsigned control;
static unsigned cm5_live_state(void)
{ return __atomic_load_n(&control,__ATOMIC_ACQUIRE); }
static bool change(unsigned from,unsigned to)
{
    return __atomic_compare_exchange_n(&control,&from,to,false,
                                      __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static void cm5_live_signal(void) { __asm__ volatile("sev" ::: "memory"); }
void cm5_live_arm(void) { (void)change(CM5_LIVE_IDLE,CM5_LIVE_RUN); }
void cm5_live_disarm(void)
{
    __atomic_store_n(&control,CM5_LIVE_STOP,__ATOMIC_RELEASE);
    paula_cm5_mirror_disable();
    cm5_live_signal();
}

/* Called on CPU0 before physical reset. CPU1 acknowledges only after it
 * relinquishes all renderer/cache references and closes its PCM session.
 * Never clear shared queues if the acknowledgement times out. */
void cm5_live_guest_reset_begin(void)
{
    const enum cm5_live_reset_action action =
        cm5_live_reset_policy(cm5_live_state(),globals.ppc_enable);
    if (action==CM5_RESET_DISARM) {
        /* No queue clearing, allocation or rearm, even if a PPC producer
         * was already inside capture. Storage remains allocated. */
        cm5_boot_flag(CM5_BF_RESET_DISARM);
        cm5_live_disarm();
        kprintf("[PAULA] PPC guest reset: audio disabled until full Emu68 reboot\n");
        return;
    }
    if (action!=CM5_RESET_PAUSE || !change(CM5_LIVE_RUN,CM5_LIVE_PAUSE)) return;
    cm5_live_signal();
    const uint64_t start=bcm2712_cntpct();
    while (cm5_live_state()==CM5_LIVE_PAUSE &&
           bcm2712_cntpct()-start<bcm2712_cntfrq())
        __asm__ volatile("yield");
    if (cm5_live_state()!=CM5_LIVE_PAUSED) {
        cm5_live_disarm();
        return;
    }
}

/* CPU0 after the physical reset and Split-Bus restoration. The worker is
 * still parked, including throughout the hardware reset hold interval. */
void cm5_live_guest_reset_end(void)
{
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
    if (globals.ppc_enable) return;
#endif
    if (cm5_live_state()!=CM5_LIVE_PAUSED) return;
    paula_cm5_probe_reset_runtime();
    if (!paula_mirror_enable(NULL)) {
        cm5_live_disarm();
        return;
    }
    paula_mirror_cia_seed(0,0);
    (void)change(CM5_LIVE_PAUSED,CM5_LIVE_RUN);
    cm5_live_signal();
}

static uint32_t read_reg(void *ctx,uint64_t pa)
{ (void)ctx; return rd32le(BCM2712_PA_TO_KVA(pa)); }
static void write_reg(void *ctx,uint64_t pa,uint32_t v)
{ (void)ctx; wr32le(BCM2712_PA_TO_KVA(pa),v); }
static uint64_t read_ticks(void *ctx)
{ (void)ctx; return bcm2712_cntpct(); }
static void report(void *ctx,const char *label,uint32_t value)
{ (void)ctx; (void)label; (void)value; }

#include "../raspi/paula/paula_stream.inc"

void bcm2712_hdmi_live_worker(void)
{
    uint64_t mpidr;
    __asm__ volatile("mrs %0, mpidr_el1":"=r"(mpidr));
    if ((((mpidr>>8)|mpidr)&3u)!=1u) return;
    const struct cm5_tone_io io={read_reg,write_reg,read_ticks,report,
                                NULL,bcm2712_cntfrq()};
    unsigned result=0;
    for (;;) {
        if (cm5_live_state()==CM5_LIVE_PAUSE) {
            if (change(CM5_LIVE_PAUSE,CM5_LIVE_PAUSED)) cm5_live_signal();
            while (cm5_live_state()==CM5_LIVE_PAUSED)
                __asm__ volatile("wfe");
        }
        if (cm5_live_state()!=CM5_LIVE_RUN) break;
        struct cm5_pcm pcm={0};
        if (!cm5_pcm_open(&pcm,&io)) { result=7u; break; }
        if (!cm5_pcm_start(&pcm)) {
            result=cm5_pcm_close(&pcm)?5u:4u;
            break;
        }
        result=cm5_render(&pcm,io.hz);
        paula_probe_flag(PP_FLAG_RENDERING|PP_FLAG_HDMI_READY,0);
        if (!cm5_pcm_session_matches(&pcm)) {
            /* Never restore an unrelated mode's registers. */
            result=6u;
            break;
        }
        if (!cm5_pcm_close(&pcm)) { result=4u; break; }
        if (result!=8u) break;
        result=0;
    }
    if (result) {
        paula_probe_set(PP_MAI_ERROR,result);
        paula_probe_flag(PP_FLAG_MAI_FAILED,1);
    }
    paula_probe_flag(PP_FLAG_RENDERING|PP_FLAG_HDMI_READY,0);
    paula_cm5_mirror_disable();
    __atomic_store_n(&control,CM5_LIVE_STOPPED,__ATOMIC_RELEASE);
    cm5_live_signal();
}
