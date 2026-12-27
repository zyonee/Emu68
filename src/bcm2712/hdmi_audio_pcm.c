/* Independent fork: CM5-C3. Hardware ownership and nonblocking PCM
 * submission, restricted to HDMI0 1080p50/60 at the CM5-C1 clock.
 * No video/PHY/clock reprogramming and no MAI FIFO data reads.
 */
#include "hdmi_audio_pcm.h"

#define PV0    UINT64_C(0x107c410000)
#define DVP    UINT64_C(0x107c700000)
#define CORE   UINT64_C(0x107c701400)
#define HD     UINT64_C(0x107c720000)
#define PHY    UINT64_C(0x107c701d00)
#define RM     UINT64_C(0x107c702000)
#define RAM    UINT64_C(0x107c703890) /* audio infoframe slot 4 * 0x24 */
#define MAI    (HD+0x10u)
#define CFG    (CORE+0xc4u)
#define STAT   (CORE+0xccu)
#define SLOT   16u
#define FULL   (1u<<11)
#define EMPTY  (1u<<10)
#define BUSY   (1u<<14)
#define ENABLE (1u<<3)
#define RESET_FLUSH_ERRORS (1u|512u|32768u|6u)

static const uint64_t regs[]={MAI+4u,MAI+8u,MAI+16u,CORE+0xa4u,CORE+0xa8u,
        CORE+0xc0u,CORE+0xd0u,CORE+0xd4u,CORE+0xd8u};
static const uint32_t setup[]={0x10101010u,(9u<<8)|(2u<<16),2250u<<8,
        0x10u,(3u<<26)|3u,(1u<<24)|(1u<<29)|(15u<<10)|3u,
        (1u<<24)|6144u,148500u,148500u};

static bool wait_mask(const struct cm5_tone_io *io, uint64_t addr,
                      uint32_t mask, uint32_t want, uint64_t timeout)
{
    uint64_t start=io->ticks(io->ctx);
    do {
        uint32_t v=io->read(io->ctx,addr);
        if (v!=UINT32_MAX && (v&mask)==want) return true;
    } while (io->ticks(io->ctx)-start<timeout);
    return false;
}

static uint32_t subframe(int32_t sample, unsigned frame)
{
    static const uint8_t status[]={4,0,0,2,0xdb};
    uint32_t v=((uint32_t)sample&0xffffffu)<<4;
    if (frame<40u && (status[frame/8u]&(1u<<(frame%8u)))) v|=1u<<30;
    uint32_t p=v; p^=p>>16; p^=p>>8; p^=p>>4;
    if ((0x6996u>>(p&15u))&1u) v|=1u<<31;
    return v|(frame==0u?15u:0u);
}


#define R(a) io->read(io->ctx,(a))
#define W(a,v) io->write(io->ctx,(a),(v))
#define REPORT(n,v) io->report(io->ctx,(n),(v))

/* CM5-D2.1: latch the first failing guard comparison. The two retired
 * DMA-sync counters and two sample-audit counters (unsupported on CM5)
 * are reserved here for the register address, observed, expected and mask.
 * The existing probe layout and C3/C4 test behaviour are unchanged. */
#ifdef CM5_PAULA_HDMI
#include "paula_probe.h"
static void guard_failure(uint64_t addr, uint32_t observed,
                          uint32_t expected, uint32_t mask)
{
    if (paula_probe_get(PP_DMA_SYNC_GROUPS)) return;
    paula_probe_set(PP_DMA_SYNC_CHANNELS,observed);
    paula_probe_set(PP_AUDIT_WRITES,expected);
    paula_probe_set(PP_AUDIT_BYTES,mask);
    paula_probe_set(PP_DMA_SYNC_GROUPS,(uint32_t)addr);
}
#else
static inline void guard_failure(uint64_t addr, uint32_t observed,
                                 uint32_t expected, uint32_t mask)
{ (void)addr; (void)observed; (void)expected; (void)mask; }
#endif

static bool guard_reg(const struct cm5_tone_io *io, uint64_t addr,
                      uint32_t expected, uint32_t mask)
{
    uint32_t observed=R(addr);
    if ((observed&mask)==expected) return true;
    guard_failure(addr,observed,expected,mask);
    return false;
}

/* From bcm2712_hdmi.c: positive sync, 1920 active pixels, horizontal
 * front porch 88 (60 Hz) or 528 (50 Hz). Both use the same 148.5 MHz
 * TMDS clock, sync width, back porch and vertical timing. */
#define HORZA_1080P60 0x0058c780u
#define HORZA_1080P50 0x0210c780u
#define COLOR_FIRMWARE 4u
#define COLOR_MODESET 0x200u
#define VID_BASE 0x80010000u
/* Upstream sets these additional video control bits when applying a
 * vc5-hdmi mode: UNDERFLOW_ENABLE, FRAME_COUNTER_RESET and CLRRGB.
 * Permit their readback variations only for the explicit modeset color
 * configuration; latch the actual value for subsequent checks. */
#define VID_MODESET_BITS ((1u<<30)|(1u<<29)|(1u<<23))
#define VID_RUNTIME_VARIATION (1u<<19)

static bool mode_registers(const struct cm5_tone_io *io,
                           const struct cm5_pcm_mode *selected,
                           struct cm5_pcm_mode *detected)
{
    if (selected) {
        /* No runtime migration even between two supported modes. */
        return guard_reg(io,HD+0x44u,selected->vid_ctl,~VID_RUNTIME_VARIATION) &&
               guard_reg(io,CORE+0xecu,selected->horza,UINT32_MAX) &&
               guard_reg(io,CORE+0x18cu,selected->color,UINT32_MAX);
    }

    uint32_t horza=R(CORE+0xecu);
    if (horza!=HORZA_1080P60 && horza!=HORZA_1080P50) {
        guard_failure(CORE+0xecu,horza,HORZA_1080P60,UINT32_MAX);
        return false;
    }
    uint32_t color=R(CORE+0x18cu);
    if (color!=COLOR_FIRMWARE && color!=COLOR_MODESET) {
        guard_failure(CORE+0x18cu,color,COLOR_FIRMWARE,UINT32_MAX);
        return false;
    }
    uint32_t vid_mask=color==COLOR_MODESET ? ~VID_MODESET_BITS : UINT32_MAX;
    uint32_t vid=R(HD+0x44u);
    if ((vid&vid_mask)!=VID_BASE) {
        guard_failure(HD+0x44u,vid,VID_BASE,vid_mask);
        return false;
    }
    *detected=(struct cm5_pcm_mode){horza,color,vid};
    return true;
}

/* Read-only check shared by open and the runtime diagnostic. */
static const char *mode_failure(const struct cm5_tone_io *io,
                                const struct cm5_pcm_mode *selected,
                                struct cm5_pcm_mode *detected)
{
    uint32_t pv=R(PV0);
    if (!io->hz || pv==UINT32_MAX || !(pv&1u)) {
        guard_failure(PV0,pv,1u,1u);
        return "SKIP_PV_OR_TIMER";
    }
    uint32_t sched=R(CORE+0xe8u);
    if (sched==UINT32_MAX || (sched&3u)!=3u) {
        guard_failure(CORE+0xe8u,sched,3u,3u);
        return "SKIP_NOT_HDMI";
    }
    uint32_t gate=R(DVP+8u);
    if (gate==UINT32_MAX || (gate&8u)) {
        guard_failure(DVP+8u,gate,0u,8u);
        return "SKIP_MAI_GATE";
    }
    /* Preserve C1's common timing and clock checks. Only the exact
     * porch and source-backed 8-bpc modeset state have been extended.
     * D2.2 allows the observed bit 19 variation only while running. */
    if (!mode_registers(io,selected,detected) ||
        !guard_reg(io,CORE+0xf0u,0x0094002cu,UINT32_MAX) ||
        !guard_reg(io,CORE+0xf4u,0x05000438u,UINT32_MAX) ||
        !guard_reg(io,CORE+0xf8u,0x00000024u,UINT32_MAX) ||
        !guard_reg(io,CORE+0x1e4u,0u,1u) ||
        !guard_reg(io,PHY+0x1cu,0x2036u,UINT32_MAX) ||
        !guard_reg(io,PHY+0x2cu,0x407u,UINT32_MAX) ||
        !guard_reg(io,RM+0x18u,0x98100000u,UINT32_MAX)) {
        return "SKIP_MODE_UNSUPPORTED";
    }
    return 0;
}

bool cm5_pcm_session_matches(const struct cm5_pcm *pcm)
{
    if (!pcm || !pcm->active || !pcm->started) return false;
    const struct cm5_tone_io *io=pcm->io;
    if (mode_failure(io,&pcm->mode,0)) return false;
    uint32_t cfg=R(CFG), ctl=R(MAI), stat=R(STAT);
    if (cfg!=(pcm->cfg|SLOT)) {
        guard_failure(CFG,cfg,pcm->cfg|SLOT,UINT32_MAX);
        return false;
    }
    if (ctl==UINT32_MAX || !(ctl&ENABLE)) {
        guard_failure(MAI,ctl,ENABLE,ENABLE);
        return false;
    }
    if (stat==UINT32_MAX || !(stat&SLOT)) {
        guard_failure(STAT,stat,SLOT,SLOT);
        return false;
    }
    return true;
}

bool cm5_pcm_open(struct cm5_pcm *pcm, const struct cm5_tone_io *io)
{
    /* A zero-initialized object is required; do not overwrite a live session. */
    if (!pcm || pcm->active || !io || !io->read || !io->write ||
        !io->ticks || !io->report) return false;
    *pcm = (struct cm5_pcm){0};
    pcm->io=io;
    const char *reason=mode_failure(io,0,&pcm->mode);
    if (reason) { REPORT(reason,1u); return false; }
    REPORT("MODE_REFRESH_HZ",pcm->mode.horza==HORZA_1080P50?50u:60u);
    uint32_t cfg=R(CFG), ctl=R(MAI);
    if (cfg==UINT32_MAX || !(cfg&(1u<<16)) || ctl==UINT32_MAX ||
        (ctl&(ENABLE|BUSY|FULL)) || !(ctl&EMPTY)) {
        REPORT("SKIP_PACKET_OR_BUSY",1u); return false;
    }
    /* Snapshot every register before the first write. */
    pcm->cfg=cfg; pcm->ctl=ctl;
    for (unsigned i=0;i<9;i++) {
        pcm->old[i]=R(regs[i]);
        if (pcm->old[i]==UINT32_MAX) { REPORT("SKIP_READBACK",1u); return false; }
    }
    W(CFG,cfg&~SLOT);
    if (!wait_mask(io,STAT,SLOT,0,io->hz/10u)) {
        W(CFG,cfg); REPORT("PACKET_DISABLE_TIMEOUT",1u); return false;
    }
    for (unsigned i=0;i<9;i++) {
        pcm->packet[i]=R(RAM+4u*i);
        /* Packet RAM may legitimately contain all ones; keep its raw value. */
    }
    W(MAI,RESET_FLUSH_ERRORS);
    for (unsigned i=0;i<9;i++) W(regs[i],setup[i]);
    W(RAM,0x000a0184u); W(RAM+4u,0x00000170u);
    for (unsigned i=2;i<9;i++) W(RAM+4u*i,0);
    pcm->active=true;
    W(CFG,cfg|SLOT);
    if (!wait_mask(io,STAT,SLOT,SLOT,io->hz/10u)) {
        REPORT("PACKET_ENABLE_TIMEOUT",1u);
        bool restored=cm5_pcm_close(pcm);
        REPORT("RESULT",restored?1u:4u);
        return false;
    }
    return true;
}

bool cm5_pcm_start(struct cm5_pcm *pcm)
{
    if (!pcm || !pcm->active || pcm->started || pcm->fault) return false;
    const struct cm5_tone_io *io=pcm->io;
    W(MAI,0x3028u);
    pcm->started=true;
    return true;
}

static int32_t clip24(int32_t sample)
{
    if (sample>8388607) return 8388607;
    if (sample<-8388608) return -8388608;
    return sample;
}

enum cm5_pcm_result cm5_pcm_submit(struct cm5_pcm *pcm, int32_t left, int32_t right)
{
    if (!pcm || !pcm->active || !pcm->started || pcm->fault) return CM5_PCM_FAULT;
    const struct cm5_tone_io *io=pcm->io;
    unsigned phase=pcm->phase;
    uint32_t ctl=R(MAI);
    if (ctl==UINT32_MAX) goto fault;
    if (ctl&FULL) return CM5_PCM_WAIT;
    if (!pcm->right_pending) {
        W(MAI+12u,subframe(clip24(left),phase));
        pcm->right_word=subframe(clip24(right),phase);
        pcm->right_pending=true;
        pcm->words++;
        ctl=R(MAI);
        if (ctl==UINT32_MAX) goto fault;
        if (ctl&FULL) return CM5_PCM_WAIT;
    }
    W(MAI+12u,pcm->right_word);
    pcm->words++;
    pcm->right_pending=false;
    pcm->frames++;
    pcm->phase=(phase+1u)%192u;
    return CM5_PCM_OK;
fault:
    pcm->fault=true;
    return CM5_PCM_FAULT;
}

bool cm5_pcm_close(struct cm5_pcm *pcm)
{
    if (!pcm || !pcm->active) return false;
    const struct cm5_tone_io *io=pcm->io;
    pcm->final_ctl=R(MAI); pcm->final_stat=R(STAT);
    /* Stop/flush before restoring audio state. Never write status bits back. */
    W(MAI,RESET_FLUSH_ERRORS);
    W(MAI,0u);
    W(CFG,pcm->cfg&~SLOT);
    bool disabled=wait_mask(io,STAT,SLOT,0,io->hz/10u);
    if (disabled) for (unsigned i=0;i<9;i++) W(RAM+4u*i,pcm->packet[i]);
    for (unsigned i=0;i<9;i++) W(regs[i],pcm->old[i]);
    W(MAI,pcm->ctl&0x31f8u);
    if (disabled) W(CFG,pcm->cfg);
    /* A partial stereo frame is discarded by the flush, never replayed. */
    pcm->active=false;
    pcm->started=false;
    pcm->restored_cfg=R(CFG);
    return disabled && pcm->restored_cfg==pcm->cfg;
}
#undef R
#undef W
#undef REPORT
