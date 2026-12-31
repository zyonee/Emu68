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
struct c790_rt_report {
    unsigned result, touched, armed, stopped, muted, polls, lines;
    unsigned initial_samples, geometry_check;
    uint32_t width,height,stride,vi;
    struct c790_rt_initial initial[2];
    uint32_t initial_ctrl,initial_lo,initial_hi;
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
    r.idle_ctrl=p->read(b+0x28u);
    r.idle_lo=p->read(b+0x2cu);r.idle_hi=p->read(b+0x3cu);
    if(r.idle_ctrl || r.idle_lo!=c.addr_lo || r.idle_hi!=c.addr_hi ||
       p->read(b+0x34u)!=(c.length>>4) ||
       p->read(b+0x30u)!=(c.stride>>4) ||
       p->read(b+0x40u)!=((c.height<<16)|c.width) ||
       (p->read(b)&(C790_FE_ACK|C790_ERRORS)) ||
       !c790_rt_quiet(p) || !o->mapping()) goto finish;
    r.result=C790_RT_MEMORY;
    if(!o->prepare_memory() || !o->mapping() || !c790_rt_quiet(p) ||
       p->read(b+0x28u)!=0 || p->read(b+0x2cu)!=c.addr_lo ||
       p->read(b+0x3cu)!=c.addr_hi ||
       p->read(b+0x34u)!=(c.length>>4) ||
       p->read(b+0x30u)!=(c.stride>>4) ||
       p->read(b+0x40u)!=((c.height<<16)|c.width)) goto finish;
    r.result=C790_RT_GEOMETRY;r.geometry_check=1;
    if(!c790_rt_geometry_matches(p,&r) || !o->mapping()) goto finish;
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
    if(!c790_rt_geometry_matches(p,&r) || !o->mapping()) goto finish;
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
