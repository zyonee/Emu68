/* Independent fork: CM5-C2, HDMI0 only. Reuses the existing CM4 test
 * signal/framing and audio configuration, with VC6's register layout.
 * The clock/format guard is intentionally restricted to the CM5-C1
 * observed 1080p60 mode. No video, PHY or clock control writes.
 */
#include "hdmi_audio_tone.h"
#include <stdbool.h>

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
#define PRIME_FRAMES 240000u /* 5 s of valid silent PCM before the tone */
#define TONE_FRAMES 144000u
#define MAX_FRAMES (PRIME_FRAMES + TONE_FRAMES)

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

static int32_t sample_at(unsigned frame)
{
    unsigned phase=frame%48u, pos=frame%48000u;
    unsigned ramp=pos<480u?pos:pos>=47520u?47999u-pos:480u;
    int32_t sample=((int32_t)(phase<24u?phase:48u-phase)-12)*20000;
    return sample*(int32_t)ramp/480;
}

void bcm2712_hdmi_audio_tone(const struct cm5_tone_io *io)
{
    #define R(a) io->read(io->ctx,(a))
    #define W(a,v) io->write(io->ctx,(a),(v))
    #define REPORT(n,v) io->report(io->ctx,(n),(v))
    uint32_t pv=R(PV0);
    if (!io->hz || pv==UINT32_MAX || !(pv&1u)) {
        REPORT("SKIP_PV_OR_TIMER",1u); return;
    }
    uint32_t sched=R(CORE+0xe8u);
    if (sched==UINT32_MAX || (sched&3u)!=3u) {
        REPORT("SKIP_NOT_HDMI",1u); return;
    }
    uint32_t gate=R(DVP+8u);
    if (gate==UINT32_MAX || (gate&8u)) {
        REPORT("SKIP_MAI_GATE",1u); return;
    }
    /* Exact mode/PHY readbacks from CM5-C1. RM+divider identify a
     * nominal 148.5 MHz TMDS clock; never retune to make this test pass. */
    if (R(HD+0x44u)!=0x80010000u ||
        R(CORE+0xecu)!=0x0058c780u || R(CORE+0xf0u)!=0x0094002cu ||
        R(CORE+0xf4u)!=0x05000438u || R(CORE+0xf8u)!=0x00000024u ||
        R(CORE+0x18cu)!=4u || (R(CORE+0x1e4u)&1u) ||
        R(PHY+0x1cu)!=0x2036u || R(PHY+0x2cu)!=0x407u ||
        R(RM+0x18u)!=0x98100000u) {
        REPORT("SKIP_MODE_NOT_C1",1u); return;
    }
    uint32_t cfg=R(CFG), ctl=R(MAI);
    if (cfg==UINT32_MAX || !(cfg&(1u<<16)) || ctl==UINT32_MAX ||
        (ctl&(ENABLE|BUSY|FULL)) || !(ctl&EMPTY)) {
        REPORT("SKIP_PACKET_OR_BUSY",1u); return;
    }
    const uint64_t regs[]={MAI+4u,MAI+8u,MAI+16u,CORE+0xa4u,CORE+0xa8u,
        CORE+0xc0u,CORE+0xd0u,CORE+0xd4u,CORE+0xd8u};
    const uint32_t setup[]={0x10101010u,(9u<<8)|(2u<<16),2250u<<8,
        0x10u,(3u<<26)|3u,(1u<<24)|(1u<<29)|(15u<<10)|3u,
        (1u<<24)|6144u,148500u,148500u};
    uint32_t old[9], packet[9], frames=0, result=0;
    for (unsigned i=0;i<9;i++) old[i]=R(regs[i]);
    W(CFG,cfg&~SLOT);
    if (!wait_mask(io,STAT,SLOT,0,io->hz/10u)) {
        W(CFG,cfg); REPORT("PACKET_DISABLE_TIMEOUT",1u); return;
    }
    for (unsigned i=0;i<9;i++) packet[i]=R(RAM+4u*i);
    W(MAI,RESET_FLUSH_ERRORS);
    for (unsigned i=0;i<9;i++) W(regs[i],setup[i]);
    W(RAM,0x000a0184u); W(RAM+4u,0x00000170u);
    for (unsigned i=2;i<9;i++) W(RAM+4u*i,0);
    W(CFG,cfg|SLOT);
    if (wait_mask(io,STAT,SLOT,SLOT,io->hz/10u)) {
        REPORT("PRIME_FRAMES",PRIME_FRAMES);
        REPORT("TONE_LEFT_RIGHT_BOTH",1u);
        W(MAI,0x3028u);
        uint64_t start=io->ticks(io->ctx);
        for (;frames<MAX_FRAMES;frames++) {
            if (io->ticks(io->ctx)-start>=9u*io->hz) { result=2u; break; }
            const bool priming=frames<PRIME_FRAMES;
            const unsigned tone_frame=priming?0u:frames-PRIME_FRAMES;
            int32_t s=priming?0:sample_at(tone_frame);
            if (!wait_mask(io,MAI,FULL,0,io->hz/100u)) { result=3u; break; }
            W(MAI+12u,subframe(tone_frame/48000u==1u?0:s,frames%192u));
            if (!wait_mask(io,MAI,FULL,0,io->hz/100u)) { result=3u; break; }
            W(MAI+12u,subframe(tone_frame/48000u==0u?0:s,frames%192u));
        }
    } else result=1u;
    uint32_t final_ctl=R(MAI), final_stat=R(STAT);
    /* Stop and flush first. Restore non-status control bits only;
     * never write back read-only or write-one-to-clear status bits. */
    W(MAI,RESET_FLUSH_ERRORS);
    W(MAI,0u);
    W(CFG,cfg&~SLOT);
    bool disabled=wait_mask(io,STAT,SLOT,0,io->hz/10u);
    if (disabled) for (unsigned i=0;i<9;i++) W(RAM+4u*i,packet[i]);
    for (unsigned i=0;i<9;i++) W(regs[i],old[i]);
    W(MAI,ctl&0x31f8u);
    if (disabled) W(CFG,cfg);
    else result=4u; /* Audio slot left disabled if packet RAM cannot be safely restored. */
    REPORT("FRAMES",frames);
    REPORT("FINAL_MAI_CTL",final_ctl);
    REPORT("FINAL_PACKET_STATUS",final_stat);
    REPORT("RESULT",result);
    REPORT("RESTORED_PACKET_CFG",R(CFG));
    #undef R
    #undef W
    #undef REPORT
}
