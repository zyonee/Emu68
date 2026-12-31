/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Opt-in one-frame experiment after validated same-boot isolated restart.
 * Shared aperture is NOT hardware isolation; never change PCIe or BME.
 */
#ifndef C790_RESTART_LIVE_H
#define C790_RESTART_LIVE_H
#include "c790_restart_stage.h"

enum { C790_LIVE_PASS,C790_LIVE_GATE,C790_LIVE_CLEAR,C790_LIVE_STAGE,
       C790_LIVE_MEMORY,C790_LIVE_ARM,C790_LIVE_STREAM,C790_LIVE_ACK,
       C790_LIVE_EVIDENCE,C790_LIVE_STOP };
struct c790_live_report {
    unsigned result,prepared,arm_attempt,kind,armed_kind,polls,lines,stopped,muted;
    struct c790_rt_latch cleared,idle,active,complete,final;
};
static inline unsigned c790_live_kind(const struct c790_rt_latch *l,
    const struct c790_capture *c,const struct c790_restart_evidence *e)
{
    return c790_rt_latch_address(l,c)?1u:l->lo==e->lo && l->hi==e->hi?2u:0u;
}
/* Treat the retained pointer conservatively as a possible write start.
 * Both complete descriptor ranges (and the old slot1 base) must be
 * inside this reservation. Never program the observed terminal itself. */
static inline int c790_live_range(const struct c790_frame_report *f,
                                  uint64_t units,unsigned length)
{
    const uint64_t start=0x1000000000ULL+f->base;
    if(units>UINT64_MAX/16u || !length || length>C790_FRAME_SLOT_LEN) return 0;
    uint64_t addr=units*16u;
    return addr>=start && addr-start<=C790_DMA_SIZE-length;
}
static inline int c790_live_quiet(const struct c790_rt_ops *o,
    const struct c790_rt_report *g,const struct c790_rt_latch *l,
    const struct c790_restart_evidence *e,const struct c790_capture *c,
    uint32_t ctrl)
{
    return l->ctrl==ctrl && !l->status && !c790_rt_discard_amount(l) &&
        l->debug==e->debug && c790_rt_latch_fields(l,c) &&
        c790_live_kind(l,c,e) && c790_rt_quiet(o->phy) &&
        c790_rt_geometry_matches(o->phy,g) && o->mapping();
}
static inline struct c790_live_report c790_live_run(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g)
{
    struct c790_live_report r={.result=C790_LIVE_GATE};
    struct c790_capture c={.base=f->base,.length=C790_FRAME_SLOT_LEN};
    struct c790_rt_latch l;
    const struct c790_phy_ops *p=o->phy;
    const uint32_t b=C790_CSI;
    const uint64_t terminal=((uint64_t)e->hi<<32)|e->lo;
    if(!c790_frame_export_ok(f) || !c790_audit_latch(f,e,prior) ||
       prior->ctrl || e->second_lines!=f->height ||
       terminal!=c790_audit_end(f,C790_FRAME_SLOT2_OFF,f->height) ||
       !c790_capture_geometry(&c,g->width,g->height,g->vi) ||
       !c790_live_range(f,terminal,c.length) ||
       !c790_live_range(f,((uint64_t)c.addr_hi<<32)|c.addr_lo,c.length) ||
       !c790_live_range(f,(0x1000000000ULL+f->base+C790_FRAME_SLOT2_OFF)>>4,c.length) ||
       !c790_stage_gate(o,g,prior)) return r;
    c790_rt_snapshot(p,&l);
    if(!c790_rt_same_latch(prior,&l)) return r;
    /* Clear only the validated historical channel and discard events,
     * and only counters whose nonzero counts match their status flags. */
    if((!!(prior->discard[1]&C790_RT_DISCARD_AMOUNT)!=!!(prior->status&0x01000000u)) ||
       (!!(prior->discard[2]&C790_RT_DISCARD_AMOUNT)!=!!(prior->status&0x00800000u)))
        return r;
    r.result=C790_LIVE_CLEAR;
    p->write(b,prior->status);
    if(prior->status&0x01000000u) p->write(b+0x0cu,0);
    if(prior->status&0x00800000u) p->write(b+0x10u,0);
    p->delay(2);
    c790_rt_snapshot(p,&r.cleared);
    l=r.cleared;
    if(l.ctrl || l.status || c790_rt_discard_amount(&l) ||
       l.debug!=e->debug || l.lo!=e->lo || l.hi!=e->hi ||
       l.length!=prior->length || l.stride!=prior->stride || l.size!=prior->size ||
       !c790_stage_gate(o,g,&r.cleared)) return r;
    p->delay(2);
    c790_rt_snapshot(p,&l);
    if(!c790_rt_same_latch(&l,&r.cleared)) return r;
    r.result=C790_LIVE_STAGE;
    struct c790_stage_report stage={0};
    /* No change to receiver global control; verify the boot EOP/format
     * registers before using the already qualified channel. */
    if(p->read(b+0x24u)!=1 || p->read(b+0x44u)!=0 ||
       !c790_stage_program(o,g,&r.cleared,&c,&stage) ||
       !c790_stage_readback(o,g,&r.cleared,&c,&stage,0)) return r;
    r.idle=stage.latch[0][1];r.kind=stage.kind[0];
    r.result=C790_LIVE_MEMORY;
    if(!c790_live_quiet(o,g,&r.idle,e,&c,0) || !o->prepare_memory()) return r;
    r.prepared=1;
    c790_rt_snapshot(p,&l);
    if(!c790_rt_same_latch(&l,&r.idle) || !c790_live_quiet(o,g,&l,e,&c,0)) return r;
    /* Explicitly qualified stale readback is accepted ONLY here. The
     * transmitter remains off until the exact active state is checked. */
    r.result=C790_LIVE_ARM;
    r.arm_attempt=1;
    p->write(b+0x28u,C790_CH_ACTIVE);
    p->write(b+0x2cu,c.addr_lo);
    c790_rt_snapshot(p,&r.active);
    r.armed_kind=c790_live_kind(&r.active,&c,e);
    if(!c790_live_quiet(o,g,&r.active,e,&c,C790_CH_ACTIVE)) goto stop;
    c790_rt_snapshot(p,&l);
    if(!c790_rt_same_latch(&l,&r.active)) goto stop;
    r.result=C790_LIVE_STREAM;
    if(!c790_phy_bridge_set(p,0x0238,4,1) ||
       !c790_phy_bridge_set(p,0x857f,1,0xc0) ||
       !c790_phy_bridge_set(p,0x0004,2,0x0e27)) goto stop;
    r.result=C790_LIVE_ACK;
    for(r.polls=1;r.polls<=10;++r.polls) {
        p->delay(1);
        uint32_t status=p->read(b);
        if((status&C790_ERRORS) || !o->mapping()) goto stop;
        if(status&C790_FE_ACK) break;
    }
    if(r.polls>10) goto stop;
    r.result=C790_LIVE_EVIDENCE;
    c790_rt_snapshot(p,&r.complete);
    r.lines=(r.complete.debug-e->debug)&0xffffu;
    if(!(r.complete.status&C790_FE_ACK) || (r.complete.status&C790_ERRORS) ||
       r.complete.ctrl!=C790_CH_ACTIVE || !c790_rt_channels(p) ||
       !r.lines || r.lines>c.height ||
       !c790_audit_delta(e->debug,r.complete.debug,r.lines)) goto stop;
    uint64_t end=(0x1000000000ULL+c.base+C790_CAP_OFF+
                 (uint64_t)r.lines*c.stride-16u)>>4;
    if((((uint64_t)r.complete.hi<<32)|r.complete.lo)!=end) goto stop;
    r.result=C790_LIVE_PASS;
stop:
    /* Stop DMA first, then mute the bridge. No BME fallback is safe
     * with active USB/PIO. Stop must run even on a failed arm. */
    c.touched=c.armed=1;
    r.stopped=c790_capture_finish(p,&c);
    r.muted=c790_phy_mute(p);
    c790_rt_snapshot(p,&r.final);
    if(!r.stopped || !r.muted || (r.final.ctrl!=0 && r.final.ctrl!=8) ||
       !c790_rt_quiet(p) || !o->mapping()) r.result=C790_LIVE_STOP;
    if(!r.result && ((r.final.status&C790_ERRORS) ||
       r.final.debug!=r.complete.debug ||
       r.final.lo!=r.complete.lo || r.final.hi!=r.complete.hi ||
       !c790_rt_geometry_matches(p,g))) r.result=C790_LIVE_EVIDENCE;
    return r;
}
#endif
