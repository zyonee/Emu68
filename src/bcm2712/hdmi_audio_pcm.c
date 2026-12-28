/* Independent fork: CM5-C3. Hardware ownership and nonblocking PCM
 * submission, restricted to validated HDMI0 progressive modes and clocks.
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
        (1u<<24)|6144u}; /* CTS registers use the validated mode clock. */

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

/* CM5-E3: exact signatures of the progressive modes in upstream
 * bcm2712_hdmi.c. Clock is the nominal TMDS rate in kHz at 8 bpc,
 * no pixel repetition or scrambling. Divider and RM values are derived
 * from vc6_get_vco_freq / vc6_get_rm_offset, not guessed from resolution.
 * These are independent read-only signatures, not modeset instructions.
 * Keep in sync with upstream's mode table and PLL calculation. */
struct mode_signature {
    uint16_t width,height,refresh;
    uint32_t clock_khz,horza,horzb,verta,vertb,divider,rm;
};
static const struct mode_signature modes[]={
    {  640,  480, 50,  25200, 0x00a00280u, 0x00400060u, 0x020a01e0u, 0x00000021u, 0x00000427u, 0x96c00000u },
    {  640,  480, 60,  25175, 0x00100280u, 0x00300060u, 0x020a01e0u, 0x00000021u, 0x00000427u, 0x96ba38e3u },
    {  800,  600, 50,  33000, 0x0028c320u, 0x00580080u, 0x04010258u, 0x00000014u, 0x0000041eu, 0x96eaaaaau },
    {  800,  600, 60,  40000, 0x0028c320u, 0x00580080u, 0x04010258u, 0x00000017u, 0x00000418u, 0x9638e38eu },
    { 1024,  768, 50,  54000, 0x00180400u, 0x00a00088u, 0x06030300u, 0x0000001bu, 0x00000412u, 0x96800000u },
    { 1024,  768, 60,  65000, 0x00180400u, 0x00a00088u, 0x06030300u, 0x0000001du, 0x0000040fu, 0x9691c71cu },
    { 1280,  720, 50,  74250, 0x01b8c500u, 0x00dc0028u, 0x050502d0u, 0x00000014u, 0x0000040du, 0x96580000u },
    { 1280,  720, 60,  74250, 0x006ec500u, 0x00dc0028u, 0x050502d0u, 0x00000014u, 0x0000040du, 0x96580000u },
    { 1280,  800, 50,  59250, 0x00304500u, 0x00500020u, 0x06030320u, 0x0000000eu, 0x00000411u, 0x9750e38eu },
    { 1280,  800, 60,  71000, 0x00304500u, 0x00500020u, 0x06030320u, 0x0000000eu, 0x0000040eu, 0x97025ed0u },
    { 1280, 1024, 50,  90000, 0x0030c500u, 0x00f80070u, 0x03010400u, 0x00000026u, 0x0000040bu, 0x96eaaaaau },
    { 1280, 1024, 60, 108000, 0x0030c500u, 0x00f80070u, 0x03010400u, 0x00000026u, 0x00000409u, 0x96800000u },
    { 1360,  768, 50,  71250, 0x0040c550u, 0x01000070u, 0x06030300u, 0x00000012u, 0x0000040eu, 0x97171c71u },
    { 1360,  768, 60,  85500, 0x0040c550u, 0x01000070u, 0x06030300u, 0x00000012u, 0x0000040cu, 0x97c00000u },
    { 1366,  768, 50,  60250, 0x00304556u, 0x00500020u, 0x05030300u, 0x0000000eu, 0x00000410u, 0x965097b4u },
    { 1366,  768, 60,  72000, 0x00304556u, 0x00500020u, 0x05030300u, 0x0000000eu, 0x0000040eu, 0x97555555u },
    { 1440,  900, 50,  88750, 0x005085a0u, 0x00e80098u, 0x06030384u, 0x00000019u, 0x0000040bu, 0x96992f68u },
    { 1440,  900, 60, 106500, 0x005085a0u, 0x00e80098u, 0x06030384u, 0x00000019u, 0x00000409u, 0x96300000u },
    { 1600,  900, 50,  90000, 0x0018c640u, 0x00600050u, 0x03010384u, 0x00000060u, 0x0000040bu, 0x96eaaaaau },
    { 1600,  900, 60, 108000, 0x0018c640u, 0x00600050u, 0x03010384u, 0x00000060u, 0x00000409u, 0x96800000u },
    { 1680, 1050, 50,  99250, 0x00304690u, 0x00500020u, 0x0603041au, 0x00000015u, 0x0000040au, 0x96f97b42u },
    { 1680, 1050, 60, 119000, 0x00304690u, 0x00500020u, 0x0603041au, 0x00000015u, 0x00000408u, 0x96097b42u },
    { 1920, 1080, 50, 148500, 0x0210c780u, 0x0094002cu, 0x05040438u, 0x00000024u, 0x00000407u, 0x98100000u },
    { 1920, 1080, 60, 148500, 0x0058c780u, 0x0094002cu, 0x05040438u, 0x00000024u, 0x00000407u, 0x98100000u },
    { 1920, 1200, 50, 128500, 0x00304780u, 0x00500020u, 0x060304b0u, 0x0000001au, 0x00000408u, 0x97cbda12u },
    { 1920, 1200, 60, 154000, 0x00304780u, 0x00500020u, 0x060304b0u, 0x0000001au, 0x00000406u, 0x95638e38u },
};
#define COLOR_FIRMWARE 4u
#define COLOR_MODESET 0x200u
#define VID_BASE 0x80010000u
#define VID_MODESET_BITS ((1u<<30)|(1u<<29)|(1u<<23))
#define VID_RUNTIME_VARIATION (1u<<19)
#define VFP_MASK 0x007f0000u

static const uint64_t timing_regs[]={CORE+0xecu,CORE+0xf0u,CORE+0xf4u,
                                      CORE+0xf8u,PHY+0x2cu,RM+0x18u};
static bool legacy_mode(const struct mode_signature *m)
{ return m->width==1920u && m->height==1080u; }

static void expected_timing(const struct mode_signature *m, uint32_t v[6])
{
    v[0]=m->horza; v[1]=m->horzb; v[2]=m->verta; v[3]=m->vertb;
    v[4]=m->divider; v[5]=m->rm;
}

/* The E2 hardware path observed VERTA0 with VFP zero. Keep that exact
 * alternate signature for 1080p. For other modes accept cleared VFP
 * only if the independent PV0 vertical timing confirms the intended VFP. */
static bool verta_matches(const struct mode_signature *m, uint32_t v,
                          uint32_t pv_vertb)
{
    if(v==m->verta) return true;
    return v==(m->verta&~VFP_MASK) &&
        (legacy_mode(m) || pv_vertb==((m->verta&VFP_MASK)|m->height));
}

static bool mode_registers(const struct cm5_tone_io *io,
                           const struct cm5_pcm_mode *selected,
                           struct cm5_pcm_mode *detected)
{
    if(selected) {
        const struct mode_signature *m=&modes[selected->index];
        if(!guard_reg(io,HD+0x44u,selected->vid_ctl&~VID_RUNTIME_VARIATION,
                      ~VID_RUNTIME_VARIATION) ||
           !guard_reg(io,CORE+0x18cu,selected->color,UINT32_MAX)) return false;
        uint32_t expected[6]; expected_timing(m,expected);
        expected[2]=selected->verta;
        for(unsigned j=0;j<6;j++)
            if(!guard_reg(io,timing_regs[j],expected[j],UINT32_MAX)) return false;
        if(!legacy_mode(m) &&
           (!guard_reg(io,CORE+0x114u,0u,15u) ||
            !guard_reg(io,PV0+0x18u,(m->verta&VFP_MASK)|m->height,UINT32_MAX)))
            return false;
        return true;
    }
    uint32_t actual[6];
    for(unsigned j=0;j<6;j++) actual[j]=R(timing_regs[j]);
    /* Do not read extra registers on the already hardware-tested path. */
    uint32_t pv_vertb=0;
    if(actual[0]!=0x0058c780u && actual[0]!=0x0210c780u)
        pv_vertb=R(PV0+0x18u);
    unsigned best=0,best_score=0,found=0,index=0;
    for(unsigned i=0;i<sizeof modes/sizeof modes[0];i++) {
        const struct mode_signature *m=&modes[i];
        uint32_t expected[6]; expected_timing(m,expected);
        unsigned score=0;
        for(unsigned j=0;j<6;j++)
            score+=(j==2?verta_matches(m,actual[j],pv_vertb):actual[j]==expected[j]);
        if(score>best_score) { best=i; best_score=score; }
        if(score==6u) { found++; index=i; }
    }
    if(found!=1u) {
        uint32_t expected[6]; expected_timing(&modes[best],expected);
        for(unsigned j=0;j<6;j++) {
            if(j==2?verta_matches(&modes[best],actual[j],pv_vertb):actual[j]==expected[j]) continue;
            guard_failure(timing_regs[j],actual[j],expected[j],UINT32_MAX);
            break;
        }
        return false;
    }
    const struct mode_signature *m=&modes[index];
    uint32_t color=R(CORE+0x18cu);
    /* Additional modes require the upstream explicit RGB modeset state.
     * Firmware-negotiated modes beyond 1080p remain unqualified. */
    if(color!=COLOR_MODESET && !(legacy_mode(m) && color==COLOR_FIRMWARE)) {
        guard_failure(CORE+0x18cu,color,COLOR_MODESET,UINT32_MAX);
        return false;
    }
    /* Bit 19 already varies during live playback. CM5-P6 readback after
     * warm reset showed it set before reopening an explicit modeset.
     * Permit that same variation here, without relaxing firmware mode
     * preflight, sync polarity, timing, PLL or other ownership checks. */
    uint32_t vid_mask=color==COLOR_MODESET ?
        ~(VID_MODESET_BITS|VID_RUNTIME_VARIATION) : UINT32_MAX;
    /* Upstream HD_VID_CTL inverts the sync polarities from HDMI_HORZA:
     * negative VSync sets bit 28, negative HSync sets bit 27. Validate
     * the mode-specific value rather than masking either polarity bit. */
    uint32_t vid_expected=VID_BASE |
        ((m->horza&(1u<<15)) ? 0u : (1u<<28)) |
        ((m->horza&(1u<<14)) ? 0u : (1u<<27));
    uint32_t vid=R(HD+0x44u);
    if((vid&vid_mask)!=vid_expected) {
        guard_failure(HD+0x44u,vid,vid_expected,vid_mask);
        return false;
    }
    if(!legacy_mode(m) &&
       (!guard_reg(io,CORE+0x114u,0u,15u) ||
        !guard_reg(io,PV0+0x18u,(m->verta&VFP_MASK)|m->height,UINT32_MAX)))
        return false;
    *detected=(struct cm5_pcm_mode){index,color,vid,actual[2]};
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
    /* Common 54 MHz reference clock and unscrambled HDMI transport. */
    if (!mode_registers(io,selected,detected) ||
        !guard_reg(io,CORE+0x1e4u,0u,1u) ||
        !guard_reg(io,PHY+0x1cu,0x2036u,UINT32_MAX)) {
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
    const struct mode_signature *mode=&modes[pcm->mode.index];
    /* ACR: Fs=TMDS*N/(128*CTS). With N=6144 and Fs=48000,
     * CTS is exactly the validated nominal TMDS rate in kHz. */
    REPORT("MODE_REFRESH_HZ",mode->refresh);
    REPORT("MODE_WIDTH",mode->width);
    REPORT("MODE_HEIGHT",mode->height);
    REPORT("MODE_TMDS_KHZ",mode->clock_khz);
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
    for (unsigned i=0;i<sizeof setup/sizeof setup[0];i++) W(regs[i],setup[i]);
    W(CORE+0xd4u,mode->clock_khz); W(CORE+0xd8u,mode->clock_khz);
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
