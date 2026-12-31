/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * One bounded warm-PHY capture. No PCIe configuration or HVS writes.
 */
#ifndef C790_RUNTIME_CAPTURE_H
#define C790_RUNTIME_CAPTURE_H
#include "c790_capture.h"
#include "c790_frame_report.h"

enum { C790_RT_PASS, C790_RT_GATE, C790_RT_IDLE, C790_RT_LATCH,
       C790_RT_ARM, C790_RT_STREAM, C790_RT_ACK, C790_RT_EVIDENCE,
       C790_RT_STOP, C790_RT_MEMORY, C790_RT_GEOMETRY };
/* Capture the individual initial-state gates without hiding a
 * later mismatch behind the first failed boolean expression.
 * Bridge reads use the existing bounded and restoring I2C transport.
 * Do not continue bridge reads after a transport failure. */
enum {
    C790_RT_BAD_CTRL=1u<<0, C790_RT_BAD_CHANNELS=1u<<1,
    C790_RT_BAD_RX=1u<<2, C790_RT_BAD_STOP=1u<<3,
    C790_RT_BAD_MUTE=1u<<4, C790_RT_BAD_CONF=1u<<5,
    C790_RT_BAD_TX=1u<<6, C790_RT_BAD_BRIDGE_STATUS=1u<<7,
    C790_RT_BAD_LINK=1u<<8, C790_RT_BAD_VI=1u<<9,
    C790_RT_BAD_WIDTH=1u<<10, C790_RT_BAD_HEIGHT=1u<<11,
    C790_RT_BAD_LINK_AFTER=1u<<12, C790_RT_BAD_I2C=1u<<13,
    C790_RT_BAD_MAPPING=1u<<14, C790_RT_BAD_CTRL_CHANGE=1u<<15,
    C790_RT_BAD_GEOMETRY=1u<<16
};
struct c790_rt_initial {
    uint32_t failures,valid_bridge,ctrl,irq,mux_irq,other[3],rx,stop;
    uint32_t bridge[9];
};
struct c790_rt_latch {
    uint32_t ctrl,lo,hi,length,stride,size,status,debug,discard[4];
};
struct c790_rt_report {
    unsigned result, touched, armed, stopped, muted, polls, lines;
    unsigned initial_samples, geometry_check;
    uint32_t width,height,stride,vi;
    struct c790_rt_initial initial[2];
    uint32_t initial_ctrl,initial_lo,initial_hi,initial_debug;
    unsigned latch_samples,force_attempted, discard_samples,discard_cleared;
    struct c790_rt_latch discard[4];
    struct c790_rt_latch latch[5];
    uint32_t idle_ctrl,idle_lo,idle_hi,active_ctrl,active_lo,active_hi;
    uint32_t status,debug_before,debug_after,end_lo,end_hi,stop_ctrl;
};
struct c790_rt_ops {
    const struct c790_phy_ops *phy;
    int (*mapping)(void);
    int (*prepare_memory)(void); /* only while stopped */
};
static inline void c790_rt_sample_initial(const struct c790_phy_ops *p,
    struct c790_rt_initial *s)
{
    static const uint16_t reg[]={0x857f,0x0004,0x0238,0x0410,
        0x8520,0x8522,0x8582,0x8588,0x8520};
    static const uint8_t bytes[]={1,2,4,4,1,1,2,2,1};
    static const uint32_t expect[]={0xd0,0x0e24,0,0,0x87,0,0,0,0x87};
    static const uint32_t masks[]={UINT32_MAX,UINT32_MAX,UINT32_MAX,
        0x200,0x87,UINT32_MAX,UINT32_MAX,UINT32_MAX,0x87};
    s->ctrl=p->read(C790_CSI+0x28u);
    s->irq=p->read(C790_CSI+0x20u);
    s->mux_irq=p->read(0xf312002cu);
    for(unsigned i=0;i<3;++i)
        s->other[i]=p->read(C790_CSI+0x28u+0x40u*(i+1u));
    s->rx=p->read(0xf3114048u);
    s->stop=p->read(0xf311404cu);
    if(s->ctrl!=0 && s->ctrl!=8u && s->ctrl!=0x08020000u)
        s->failures|=C790_RT_BAD_CTRL;
    if(s->irq || s->mux_irq || ((s->other[0]|s->other[1]|s->other[2])&1))
        s->failures|=C790_RT_BAD_CHANNELS;
    if(s->rx!=0x10000u) s->failures|=C790_RT_BAD_RX;
    if(s->stop!=0x10001u) s->failures|=C790_RT_BAD_STOP;
    for(unsigned i=0;i<9;++i) {
        if(!p->bread(reg[i],bytes[i],&s->bridge[i])) {
            s->failures|=C790_RT_BAD_I2C;
            break;
        }
        s->valid_bridge|=1u<<i;
        if((i<5 || i==8) && (s->bridge[i]&masks[i])!=expect[i])
            s->failures|=1u<<(i+4u);
    }
}
/* Geometry belongs to the current source, not the boot frame.
 * Require link lock on both sides of each timing read. */
static inline int c790_rt_geometry_matches(const struct c790_phy_ops *p,
                                             const struct c790_rt_report *r)
{
    uint32_t v;
    return p->bread(0x8520,1,&v) && (v&0x87u)==0x87u &&
        c790_phy_bridge_eq(p,0x8522,1,r->vi) &&
        c790_phy_bridge_eq(p,0x8582,2,r->width) &&
        c790_phy_bridge_eq(p,0x8588,2,r->height) &&
        p->bread(0x8520,1,&v) && (v&0x87u)==0x87u;
}
static inline int c790_rt_channels(const struct c790_phy_ops *p)
{
    if(p->read(C790_CSI+0x20u) || p->read(0xf312002cu)) return 0;
    for(unsigned i=1;i<4;++i)
        if(p->read(C790_CSI+0x28u+0x40u*i)&1u) return 0;
    return 1;
}
static inline int c790_rt_quiet(const struct c790_phy_ops *p)
{
    uint32_t v;
    return c790_rt_channels(p) &&
        p->read(0xf3114048u)==0x10000u &&
        p->read(0xf311404cu)==0x10001u &&
        c790_phy_bridge_eq(p,0x857f,1,0xd0) &&
        c790_phy_bridge_eq(p,0x0004,2,0x0e24) &&
        c790_phy_bridge_eq(p,0x0238,4,0) &&
        p->bread(0x0410,4,&v) && !(v&0x200u);
}
/* Record the actual readback rather than treating a retained pointer
 * as proof of the newly staged destination. No DMA_EN writes here. */
static inline void c790_rt_snapshot(const struct c790_phy_ops *p,
                                     struct c790_rt_latch *l)
{
    const uint32_t b=C790_CSI;
    l->ctrl=p->read(b+0x28u);l->lo=p->read(b+0x2cu);
    l->hi=p->read(b+0x3cu);l->length=p->read(b+0x34u);
    l->stride=p->read(b+0x30u);l->size=p->read(b+0x40u);
    l->status=p->read(b);l->debug=p->read(b+0x38u);
    for(unsigned i=0;i<4;++i) l->discard[i]=p->read(b+8u+4u*i);
}
static inline void c790_rt_read_latch(const struct c790_phy_ops *p,
                                      struct c790_rt_report *r)
{
    c790_rt_snapshot(p,&r->latch[r->latch_samples++]);
}
/* Low 24 bits are counts; high byte retains last DT/VC metadata.
 * U10A.4 hardware cleared the count without clearing the metadata. */
#define C790_RT_DISCARD_AMOUNT 0x00ffffffu
static inline uint32_t c790_rt_discard_amount(const struct c790_rt_latch *l)
{
    return (l->discard[0]|l->discard[1]|l->discard[2]|l->discard[3]) &
        C790_RT_DISCARD_AMOUNT;
}
static inline int c790_rt_latch_quiet(const struct c790_rt_ops *o,
    const struct c790_rt_report *r,const struct c790_rt_latch *l)
{
    return (l->ctrl==0 || l->ctrl==8u) &&
        !(l->status&(C790_FE_ACK|C790_ERRORS)) &&
        l->debug==r->initial_debug &&
        !c790_rt_discard_amount(l) &&
        c790_rt_quiet(o->phy) && o->mapping();
}
static inline int c790_rt_latch_fields(const struct c790_rt_latch *l,
                                        const struct c790_capture *c)
{
    return l->length==(c->length>>4) && l->stride==(c->stride>>4) &&
        l->size==((c->height<<16)|c->width);
}
static inline int c790_rt_latch_address(const struct c790_rt_latch *l,
                                         const struct c790_capture *c)
{
    return l->lo==c->addr_lo && l->hi==c->addr_hi;
}
static inline int c790_rt_latch_prior(const struct c790_rt_latch *l,
                                       const struct c790_frame_report *f)
{
    return l->lo==f->run_last_lo && l->hi==f->run_last_hi;
}
/* RP1 CSI2 status bits 23/24 are latched unmatched/inactive discards.
 * Linux rp1-cfe/csi2.c acknowledges the status and zeroes the associated
 * registers. Never clear overflow, length-limit or unknown status here.
 * Only clear a stable historical snapshot while the old boot pointer
 * and counter, muted link and disabled channel are still verified. */
#define C790_RT_HIST_DISCARD 0x01800000u
static inline int c790_rt_no_discards(const struct c790_phy_ops *p)
{
    if(p->read(C790_CSI)&(C790_RT_HIST_DISCARD|C790_ERRORS|C790_FE_ACK))
        return 0;
    for(unsigned i=0;i<4;++i)
        if(p->read(C790_CSI+8u+4u*i)&C790_RT_DISCARD_AMOUNT) return 0;
    return 1;
}
static inline int c790_rt_same_latch(const struct c790_rt_latch *a,
                                      const struct c790_rt_latch *b)
{
    if(a->ctrl!=b->ctrl || a->lo!=b->lo || a->hi!=b->hi ||
       a->length!=b->length || a->stride!=b->stride ||
       a->size!=b->size || a->status!=b->status || a->debug!=b->debug) return 0;
    for(unsigned i=0;i<4;++i) if(a->discard[i]!=b->discard[i]) return 0;
    return 1;
}
static inline int c790_rt_clear_discard(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,struct c790_rt_report *r,
    const struct c790_capture *c)
{
    const struct c790_phy_ops *p=o->phy;
    const uint32_t b=C790_CSI;
    const struct c790_rt_latch *a=&r->discard[0];
    r->discard[0]=r->latch[0];r->discard_samples=1;
    if(a->ctrl || !a->status || (a->status&~C790_RT_HIST_DISCARD) ||
       ((a->discard[0]|a->discard[3])&C790_RT_DISCARD_AMOUNT) ||
       (!!(a->discard[1]&C790_RT_DISCARD_AMOUNT) != !!(a->status&0x01000000u)) ||
       (!!(a->discard[2]&C790_RT_DISCARD_AMOUNT) != !!(a->status&0x00800000u)) ||
       r->initial_lo!=f->run_last_lo || r->initial_hi!=f->run_last_hi ||
       r->initial_debug!=f->run_last_debug ||
       !c790_rt_latch_prior(a,f) || a->debug!=r->initial_debug ||
       !c790_rt_latch_fields(a,c) || !c790_rt_quiet(p) ||
       !c790_rt_geometry_matches(p,r) || !o->mapping()) return 0;
    p->delay(2);
    c790_rt_snapshot(p,&r->discard[1]);r->discard_samples=2;
    if(!c790_rt_same_latch(a,&r->discard[1]) || !c790_rt_quiet(p) ||
       !o->mapping()) return 0;
    /* Acknowledge only observed historical discard flags, then clear
     * only their matching counters, as in the reference driver. */
    p->write(b,a->status);
    if(a->status&0x01000000u) p->write(b+0x0cu,0);
    if(a->status&0x00800000u) p->write(b+0x10u,0);
    for(unsigned i=2;i<4;++i) {
        p->delay(2);
        struct c790_rt_latch *l=&r->discard[i];
        c790_rt_snapshot(p,l);r->discard_samples=i+1;
        if(l->ctrl || l->status || !c790_rt_latch_prior(l,f) ||
           !c790_rt_latch_fields(l,c) || !c790_rt_latch_quiet(o,r,l) ||
           (i==3 && !c790_rt_same_latch(&r->discard[2],l)))
            return 0;
    }
    r->discard_cleared=1;
    r->latch[0]=r->discard[3]; /* retain original evidence separately */
    return 1;
}
/* FORCE with DMA_EN clear is the existing stop sequence. Attempt it
 * only for the exact unchanged validated boot terminal pointer.
 * This is not a license to accept that pointer as a new DMA address. */
static inline int c790_rt_force_latch(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,struct c790_rt_report *r,
    const struct c790_capture *c)
{
    const struct c790_phy_ops *p=o->phy;
    const uint32_t b=C790_CSI;
    const struct c790_rt_latch *l=&r->latch[0];
    if(r->initial_lo!=f->run_last_lo || r->initial_hi!=f->run_last_hi ||
       r->initial_debug!=f->run_last_debug ||
       !c790_rt_latch_prior(l,f) || l->ctrl!=0 ||
       !c790_rt_latch_fields(l,c) || !c790_rt_latch_quiet(o,r,l) ||
       !c790_rt_geometry_matches(p,r) || !o->mapping()) return 0;
    r->force_attempted=1;
    p->write(b+0x28u,8);
    c790_rt_read_latch(p,r);
    l=&r->latch[1];
    if(!c790_rt_latch_quiet(o,r,l) ||
       !(c790_rt_latch_prior(l,f)||c790_rt_latch_address(l,c))) return 0;
    p->write(b+0x3cu,c->addr_hi);
    p->write(b+0x2cu,c->addr_lo);
    c790_rt_read_latch(p,r);
    l=&r->latch[2];
    if(!c790_rt_latch_quiet(o,r,l) ||
       !(c790_rt_latch_prior(l,f)||c790_rt_latch_address(l,c))) return 0;
    p->write(b+0x2cu,c->addr_lo);
    p->delay(2);
    c790_rt_read_latch(p,r);
    l=&r->latch[3];
    if(!c790_rt_latch_quiet(o,r,l) || !c790_rt_latch_address(l,c))
        return 0;
    p->write(b+0x28u,0);
    if(p->read(b+0x28u)!=0) return 0;
    p->write(b+0x24u,1);
    p->write(b+0x40u,(c->height<<16)|c->width);
    p->write(b+0x44u,0);
    p->write(b+0x34u,c->length>>4);
    p->write(b+0x30u,c->stride>>4);
    p->write(b+0x3cu,c->addr_hi);
    p->write(b+0x2cu,c->addr_lo);
    p->delay(2);
    c790_rt_read_latch(p,r);
    l=&r->latch[4];
    return !l->ctrl && c790_rt_latch_fields(l,c) &&
        c790_rt_latch_address(l,c) && c790_rt_latch_quiet(o,r,l);
}
static inline struct c790_rt_report c790_rt_run(const struct c790_rt_ops *o,
                                      const struct c790_frame_report *f)
{
    struct c790_rt_report r={.result=C790_RT_GATE};
    const struct c790_phy_ops *p=o->phy;
    struct c790_capture c={.base=f->base,.length=C790_FRAME_SLOT_LEN};
    const uint32_t b=C790_CSI;
    if(!c790_frame_export_ok(f) ||
       !c790_capture_geometry(&c,f->width,f->height,f->vi) ||
       !o->mapping()) return r;
    struct c790_rx_snapshot s=c790_read_clocks(p->read);
    if(!c790_sys_active(s.sys)||!c790_clock_active(s.mipi) ||
       p->read(0xf3120004u)!=1 ||
       p->read(0xf3114000u)!=0x3132302au ||
       p->read(0xf3114004u)!=0 || !(p->read(0xf3114008u)&1u) ||
       p->read(0xf3114040u)!=1 || p->read(0xf3114044u)!=1)
        return r;
    r.result=C790_RT_IDLE;
    r.initial_ctrl=p->read(b+0x28u);
    r.initial_lo=p->read(b+0x2cu);r.initial_hi=p->read(b+0x3cu);
    r.initial_debug=p->read(b+0x38u);
    r.initial_samples=1;
    c790_rt_sample_initial(p,&r.initial[0]);
    if(r.initial[0].ctrl!=r.initial_ctrl)
        r.initial[0].failures|=C790_RT_BAD_CTRL_CHANGE;
    if(!o->mapping()) r.initial[0].failures|=C790_RT_BAD_MAPPING;
    if(r.initial[0].failures) return r;
    if(!c790_capture_geometry(&c,r.initial[0].bridge[6],
          r.initial[0].bridge[7],r.initial[0].bridge[5])) {
        r.initial[0].failures|=C790_RT_BAD_GEOMETRY;
        return r;
    }
    r.width=c.width;r.height=c.height;r.stride=c.stride;
    r.vi=r.initial[0].bridge[5];
    p->delay(2);
    r.initial_samples=2;
    c790_rt_sample_initial(p,&r.initial[1]);
    for(unsigned i=5;i<=7;++i)
        if((r.initial[1].valid_bridge&(1u<<i)) &&
           r.initial[1].bridge[i]!=r.initial[0].bridge[i])
            r.initial[1].failures|=1u<<(i+4u);
    if(r.initial[1].ctrl!=r.initial_ctrl)
        r.initial[1].failures|=C790_RT_BAD_CTRL_CHANGE;
    if(!o->mapping()) r.initial[1].failures|=C790_RT_BAD_MAPPING;
    if(r.initial[1].failures) return r;
    /* Only configure with CSI DMA disabled. No zero/ambiguous idle
     * latch readback may reach the arm stage under the shared aperture. */
    r.result=C790_RT_LATCH;r.touched=1;
    p->write(b+0x28u,0);
    if(p->read(b+0x28u)!=0) goto finish;
    p->write(b,C790_CH_MASK);
    p->write(b+0x24u,1);
    p->write(b+0x40u,(c.height<<16)|c.width);
    p->write(b+0x44u,0);
    p->write(b+0x34u,c.length>>4);
    p->write(b+0x30u,c.stride>>4);
    p->write(b+0x3cu,c.addr_hi);
    p->write(b+0x2cu,c.addr_lo);
    p->delay(2);
    c790_rt_read_latch(p,&r);
    const struct c790_rt_latch *l=&r.latch[0];
    r.idle_ctrl=l->ctrl;r.idle_lo=l->lo;r.idle_hi=l->hi;
    if(l->ctrl || !c790_rt_latch_fields(l,&c)) goto finish;
    if(c790_rt_discard_amount(l) ||
       (l->status&C790_RT_HIST_DISCARD)) {
        if(!c790_rt_clear_discard(o,f,&r,&c)) goto finish;
    }
    if(!c790_rt_latch_quiet(o,&r,l)) goto finish;
    if(!c790_rt_latch_address(l,&c)) {
        if(!c790_rt_force_latch(o,f,&r,&c)) goto finish;
        l=&r.latch[4];
        r.idle_ctrl=l->ctrl;r.idle_lo=l->lo;r.idle_hi=l->hi;
    }
    r.result=C790_RT_MEMORY;
    if(!c790_rt_no_discards(p) || !o->prepare_memory() || !o->mapping() ||
       !c790_rt_quiet(p) || !c790_rt_no_discards(p) ||
       p->read(b+0x28u)!=0 || p->read(b+0x2cu)!=c.addr_lo ||
       p->read(b+0x3cu)!=c.addr_hi ||
       p->read(b+0x34u)!=(c.length>>4) ||
       p->read(b+0x30u)!=(c.stride>>4) ||
       p->read(b+0x40u)!=((c.height<<16)|c.width)) goto finish;
    r.result=C790_RT_GEOMETRY;r.geometry_check=1;
    if(!c790_rt_geometry_matches(p,&r) || !o->mapping() ||
       !c790_rt_no_discards(p)) goto finish;
    r.result=C790_RT_ARM;r.armed=1;
    p->write(b+0x28u,C790_CH_ACTIVE);
    p->write(b+0x2cu,c.addr_lo);
    r.active_ctrl=p->read(b+0x28u);
    r.active_lo=p->read(b+0x2cu);r.active_hi=p->read(b+0x3cu);
    if(r.active_ctrl!=C790_CH_ACTIVE ||
       r.active_lo!=c.addr_lo || r.active_hi!=c.addr_hi ||
       p->read(b+0x34u)!=(c.length>>4) ||
       p->read(b+0x30u)!=(c.stride>>4) ||
       p->read(b+0x40u)!=((c.height<<16)|c.width) ||
       !c790_rt_quiet(p) || !o->mapping()) goto finish;
    r.result=C790_RT_GEOMETRY;r.geometry_check=2;
    if(!c790_rt_geometry_matches(p,&r) || !o->mapping() ||
       !c790_rt_no_discards(p)) goto finish;
    r.debug_before=p->read(b+0x38u);
    r.result=C790_RT_STREAM;
    if(!c790_phy_bridge_set(p,0x0238,4,1) ||
       !c790_phy_bridge_set(p,0x857f,1,0xc0) ||
       !c790_phy_bridge_set(p,0x0004,2,0x0e27)) goto finish;
    r.result=C790_RT_ACK;
    for(r.polls=1;r.polls<=30;++r.polls) {
        p->delay(1);
        r.status=p->read(b);
        if((r.status&C790_ERRORS)||!o->mapping()) goto finish;
        if(r.status&C790_FE_ACK) break;
    }
    if(r.polls>30) goto finish;
    r.result=C790_RT_EVIDENCE;
    r.debug_after=p->read(b+0x38u);
    r.lines=(r.debug_after-r.debug_before)&0xffffu;
    r.end_lo=p->read(b+0x2cu);r.end_hi=p->read(b+0x3cu);
    if((((r.debug_after>>16)-(r.debug_before>>16))&0xffffu)!=1 ||
       !r.lines || r.lines>c.height ||
       p->read(b+0x28u)!=C790_CH_ACTIVE || !c790_rt_channels(p))
        goto finish;
    const uint64_t end=(0x1000000000ULL+c.base+C790_CAP_OFF+
                       (uint64_t)r.lines*c.stride-16u)>>4;
    if(r.end_lo!=(uint32_t)end || r.end_hi!=(uint32_t)(end>>32))
        goto finish;
    r.result=C790_RT_PASS;
finish:
    /* Always stop any attempted arm, even if bridge mute fails.
     * No global BME fallback is allowed while USB/PIO are live. */
    r.muted=r.armed?c790_phy_mute(p):c790_rt_quiet(p);
    c.touched=r.touched;c.armed=r.armed;
    r.stopped=c790_capture_finish(p,&c);
    r.stop_ctrl=c.ctrl_after;
    if(!r.muted || !r.stopped || !c790_rt_quiet(p) ||
       !o->mapping()) r.result=C790_RT_STOP;
    if(r.result==C790_RT_PASS) {
        r.geometry_check=3;
        if(!c790_rt_geometry_matches(p,&r) || !o->mapping())
            r.result=C790_RT_GEOMETRY;
    }
    return r;
}
#endif
