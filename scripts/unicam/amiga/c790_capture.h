/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * One buffer, CSI0 channel 0, RGB888, no AUTO_ARM or HVS changes.
 */
#ifndef C790_CAPTURE_H
#define C790_CAPTURE_H
#include "c790_rxphy.h"
#include "c790_dma_audit.h"

#define C790_CAP_OFF 0x00100000u
#define C790_CAP_LEN 0x00200000u
#define C790_CAP_FILL 0xa55ac33cu
#define C790_CSI 0xf3110000u
#define C790_CH_MASK 0x00011111u
#define C790_CH_ACTIVE 0x2000b201u
#define C790_FE_ACK 0x100u
#define C790_ERRORS 0x00700000u

struct c790_capture {
    uint32_t base, width,height,stride,addr_lo,addr_hi,length;
    uint32_t pcie[6];
    uint32_t status,debug,frame_id,discard[4],ctrl_after;
    uint32_t programmed[6], idle[5], active_hi, active_ctrl;
    uint32_t quiet[3][7];
    unsigned zero_idle, quiet_samples;
    unsigned touched, idle_latched, armed, ack, stopped, polls;
};

/* Exact PCIe2 mapping configured by Emu68's BCM2712 support code.
 * If firmware supplied a different inbound window, report and refuse. */
static inline int c790_capture_pcie(struct c790_capture *c,uint32_t (*rd)(uint32_t))
{
    static const uint32_t off[]={0x4034,0x4038,0x40b4,0x40b8,0x4068,0x4008};
    unsigned i;
    for(i=0;i<6;++i) c->pcie[i]=rd(0xf6120000u+off[i]);
    return c->pcie[0]==21u && c->pcie[1]==0x10u &&
           c->pcie[2]==1u && c->pcie[3]==0 &&
           (c->pcie[4]&0x30u)==0x30u && (c->pcie[5]>>27)==21u;
}

static inline int c790_capture_geometry(struct c790_capture *c,
                          uint32_t w,uint32_t h,uint32_t vi)
{
    uint64_t address;
    if(!c790_dma_bounds(c->base,C790_DMA_SIZE) || (vi&1) ||
       !((w==800 && (h==600||h==601)) || (w==720 && (h==576||h==577))))
        return 0;
    if(!c->length) c->length=C790_CAP_LEN;
    if(c->length>C790_CAP_LEN || (c->length&15u)) return 0;
    c->width=w; c->height=h; c->stride=(w*3u+15u)&~15u;
    if(c->stride*h>c->length || C790_CAP_OFF+c->length>C790_DMA_SIZE)
        return 0;
    address=(0x1000000000ULL+c->base+C790_CAP_OFF)>>4;
    c->addr_lo=(uint32_t)address;
    c->addr_hi=(uint32_t)(address>>32);
    return 1;
}

/* The U4C hardware reported LP11 on the clock and data lane 0
 * while muted (RX=0x10000, STOP=0x10001). Require that state
 * and no pending packet/discard evidence before a muted arm trial.
 * This is a source-quiescence check, not proof of DMA isolation. */
static inline int c790_capture_quiet(const struct c790_phy_ops *o,
                                 struct c790_capture *c)
{
    uint32_t *v;
    unsigned i;
    if(c->quiet_samples>=3) return 0;
    v=c->quiet[c->quiet_samples++];
    v[0]=o->read(0xf3114048u);
    v[1]=o->read(0xf311404cu);
    v[2]=o->read(C790_CSI);
    for(i=0;i<4;++i) v[3+i]=o->read(C790_CSI+8u+4u*i);
    if(v[0]!=0x00010000u || v[1]!=0x00010001u) return 0;
    for(i=2;i<7;++i) if(v[i]) return 0;
    return 1;
}

static inline int c790_capture_prepare_ex(const struct c790_phy_ops *o,void *arg,
                                          unsigned isolated_zero)
{
    struct c790_capture *c=arg;
    uint32_t b=C790_CSI;
    if(!c790_capture_geometry(c,c->width,c->height,0) ||
       o->read(b+0x20)!=0 || o->read(b+0x24)!=0 ||
       o->read(b+0x28)!=0x08020000u) return 0;
    c->touched=1;
    o->write(b+0x28,0);
    if(o->read(b+0x28)!=0) return 0;
    o->write(b+0x38,0);
    o->write(b,C790_CH_MASK);
    o->write(b+0x24,1); /* EOP_IS_EOL */
    o->write(b+0x40,(c->height<<16)|c->width);
    o->write(b+0x44,0);
    o->write(b+0x34,c->length>>4);
    o->write(b+0x30,c->stride>>4);
    o->write(b+0x3c,c->addr_hi);
    c->programmed[0]=o->read(b+0x34);
    c->programmed[1]=o->read(b+0x30);
    c->programmed[2]=o->read(b+0x3c);
    c->programmed[3]=o->read(b+0x40);
    if(c->programmed[0]!=(c->length>>4) ||
       c->programmed[1]!=(c->stride>>4) ||
       (c->programmed[2]!=0 && c->programmed[2]!=c->addr_hi) ||
       c->programmed[3]!=((c->height<<16)|c->width)) return 0;

    /* U5B on hardware: ADDR1 read zero before ADDR0 was written.
     * Linux documents ADDR0 as the double-buffer latch. First
     * trigger it with the channel disabled and source muted.
     * Do not infer the upper address from the intended write. */
    if(o->read(b+0x28)!=0) return 0;
    o->write(b+0x2c,c->addr_lo);
    c->idle_latched=1;
    o->delay(2);
    c->idle[0]=o->read(b+0x28);
    c->idle[1]=o->read(b+0x2c);
    c->idle[2]=o->read(b+0x3c);
    c->idle[3]=o->read(b+0x34);
    c->idle[4]=o->read(b+0x30);
    if(c->idle[0]!=0 || c->idle[3]!=(c->length>>4) ||
       c->idle[4]!=(c->stride>>4)) return 0;
    /* U5B.1: both address words read zero with the receiver idle.
     * Permit ONLY that exact ambiguity for a muted arm trial, not
     * an arbitrary mismatching nonzero address. Reconfirm quiet
     * bridge and receiver before this additional diagnostic. */
    c->zero_idle=(c->idle[1]==0 && c->idle[2]==0);
    if(!c->zero_idle &&
       (c->idle[1]!=c->addr_lo || c->idle[2]!=c->addr_hi)) return 0;
    if(c->zero_idle) {
        if(!c790_phy_mute(o) || !c790_capture_quiet(o,c)) return 0;
        o->delay(1);
        if(!c790_capture_quiet(o,c)) return 0;
    }

    /* Program the same bounded descriptor again. DMA_EN and
     * PACK_LINE, FS and FE_ACK status, DT=0x24, VC=0. MIPI IRQ
     * routing stays off; transmitter remains muted at this point. */
    o->write(b+0x34,c->length>>4);
    o->write(b+0x30,c->stride>>4);
    o->write(b+0x3c,c->addr_hi);
    c->armed=1; /* arm attempted: cleanup must latch FORCE even on mismatch */
    o->write(b+0x28,C790_CH_ACTIVE);
    c->programmed[4]=o->read(b+0x28);
    /* If the CTRL readback is also buffered, the final latch
     * may be needed. Permit only disabled or exact desired state. */
    if(c->programmed[4]!=0 && c->programmed[4]!=C790_CH_ACTIVE) return 0;
    o->write(b+0x2c,c->addr_lo);
    if(c->zero_idle) o->delay(1);
    c->programmed[5]=o->read(b+0x2c);
    c->active_hi=o->read(b+0x3c);
    c->active_ctrl=o->read(b+0x28);
    if(c->zero_idle && !c790_capture_quiet(o,c)) return 0;
    return c->active_ctrl==C790_CH_ACTIVE &&
        ((c->programmed[5]==c->addr_lo && c->active_hi==c->addr_hi) ||
         (isolated_zero && c->zero_idle && c->quiet_samples==3 &&
          c->programmed[5]==0 && c->active_hi==0));
}

static inline int c790_capture_prepare(const struct c790_phy_ops *o,void *arg)
{
    /* Guest capture NEVER accepts the ambiguous zero readback. */
    return c790_capture_prepare_ex(o,arg,0);
}

static inline int c790_capture_observe(const struct c790_phy_ops *o,void *arg)
{
    struct c790_capture *c=arg;
    unsigned i;
    for(c->polls=1;c->polls<=30;++c->polls) {
        o->delay(1);
        c->status=o->read(C790_CSI);
        if(c->status&C790_ERRORS) break;
        if(c->status&C790_FE_ACK) { c->ack=1; break; }
    }
    if(c->polls>30) c->polls=30;
    c->debug=o->read(C790_CSI+0x38);
    c->frame_id=o->read(C790_CSI+0x48);
    for(i=0;i<4;++i) c->discard[i]=o->read(C790_CSI+8u+4u*i);
    return c->ack;
}

static inline int c790_capture_finish(const struct c790_phy_ops *o,void *arg)
{
    struct c790_capture *c=arg;
    if(!c->touched) return 1;
    /* FORCE then latch twice (RP1 hardware requirement). Keep the
     * intended in-reservation address, never latch the address zero.
     * Even a failed prepare must not arm a different target. */
    o->write(C790_CSI+0x28,8);
    /* A failure before an arm attempt needs no stop latch. After
     * any arm attempt, repeat the intended bounded descriptor with
     * FORCE even if the active readback did not validate. */
    if(c->armed) {
        o->write(C790_CSI+0x2c,c->addr_lo);
        o->write(C790_CSI+0x2c,c->addr_lo);
    }
    o->delay(2);
    c->ctrl_after=o->read(C790_CSI+0x28);
    c->stopped=(c->ctrl_after&1u)==0;
    return c->stopped;
}
#endif
