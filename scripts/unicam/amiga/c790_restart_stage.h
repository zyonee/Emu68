/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Disabled-only descriptor rehearsal. Never enables DMA or the bridge TX.
 */
#ifndef C790_RESTART_STAGE_H
#define C790_RESTART_STAGE_H
#include "c790_restart_audit.h"

enum { C790_STAGE_PASS, C790_STAGE_GATE, C790_STAGE_PROGRAM,
       C790_STAGE_READBACK, C790_STAGE_RESTORE, C790_STAGE_MEMORY };
enum { C790_STAGE_UNKNOWN, C790_STAGE_EXACT, C790_STAGE_RETAINED };
struct c790_stage_report {
    unsigned result,writes,kind[2],samples[2],memory;
    struct c790_rt_latch latch[2][2];
};
static inline int c790_stage_history(const struct c790_rt_latch *a,
                                      const struct c790_rt_latch *b)
{
    if(a->ctrl || b->ctrl || a->status!=b->status || a->debug!=b->debug) return 0;
    for(unsigned i=0;i<4;++i) if(a->discard[i]!=b->discard[i]) return 0;
    return 1;
}
static inline int c790_stage_gate(const struct c790_rt_ops *o,
    const struct c790_rt_report *g,const struct c790_rt_latch *prior)
{
    const struct c790_phy_ops *p=o->phy;
    struct c790_rt_latch l;
    if(!o->mapping() || !c790_rt_quiet(p) ||
       !c790_rt_geometry_matches(p,g)) return 0;
    c790_rt_snapshot(p,&l);
    return c790_stage_history(prior,&l) && o->mapping();
}
/* ADDR0 is written last. No CTRL, status, discard, IRQ, PCIe,
 * capture memory, bridge or PHY configuration writes are permitted.
 * Do not attempt rollback if the next safety gate fails. */
static inline int c790_stage_program(const struct c790_rt_ops *o,
    const struct c790_rt_report *g,const struct c790_rt_latch *prior,
    const struct c790_capture *c,struct c790_stage_report *r)
{
    const uint32_t regs[]={0x40,0x34,0x30,0x3c,0x2c};
    const uint32_t vals[]={(c->height<<16)|c->width,c->length>>4,
        c->stride>>4,c->addr_hi,c->addr_lo};
    for(unsigned i=0;i<5;++i) {
        if(!c790_stage_gate(o,g,prior)) return 0;
        o->phy->write(C790_CSI+regs[i],vals[i]);
        ++r->writes;
    }
    return 1;
}
static inline int c790_stage_readback(const struct c790_rt_ops *o,
    const struct c790_rt_report *g,const struct c790_rt_latch *prior,
    const struct c790_capture *c,struct c790_stage_report *r,unsigned phase)
{
    for(unsigned i=0;i<2;++i) {
        struct c790_rt_latch *l=&r->latch[phase][i];
        o->phy->delay(2);
        if(!c790_stage_gate(o,g,prior)) return 0;
        c790_rt_snapshot(o->phy,l);
        r->samples[phase]=i+1;
        if(!c790_stage_history(prior,l) || !c790_rt_latch_fields(l,c)) return 0;
        unsigned kind=c790_rt_latch_address(l,c)?C790_STAGE_EXACT:
            (l->hi==prior->hi && l->lo==prior->lo)?C790_STAGE_RETAINED:0;
        if(!kind || (i && !c790_rt_same_latch(&r->latch[phase][0],l))) return 0;
        r->kind[phase]=kind;
    }
    return 1;
}
/* Use only the original boot-qualified reservation and two fixed slots.
 * Previous terminal is acceptable as an observation, never as a base.
 * The restore programs the known slot1 BASE, not its terminal address. */
static inline struct c790_stage_report c790_stage_run(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,
    int (*memory_ok)(void))
{
    struct c790_stage_report r={.result=C790_STAGE_GATE};
    struct c790_capture c={.base=f->base,.length=C790_FRAME_SLOT_LEN},old=c;
    struct c790_rt_latch live;
    if(!c790_frame_export_ok(f) || !c790_audit_latch(f,e,prior) || prior->ctrl ||
       !c790_capture_geometry(&c,g->width,g->height,g->vi) ||
       !c790_capture_geometry(&old,f->width,f->height,f->vi)) return r;
    uint64_t addr=(0x1000000000ULL+f->base+C790_FRAME_SLOT2_OFF)>>4;
    old.addr_lo=(uint32_t)addr;old.addr_hi=(uint32_t)(addr>>32);
    if(C790_FRAME_SLOT2_OFF+old.length>C790_DMA_SIZE ||
       !c790_stage_gate(o,g,prior)) return r;
    c790_rt_snapshot(o->phy,&live);
    if(!c790_rt_same_latch(prior,&live)) return r;
    r.result=C790_STAGE_PROGRAM;
    if(!c790_stage_program(o,g,prior,&c,&r)) return r;
    r.result=C790_STAGE_READBACK;
    if(!c790_stage_readback(o,g,prior,&c,&r,0)) return r;
    r.result=C790_STAGE_RESTORE;
    if(!c790_stage_program(o,g,prior,&old,&r) ||
       !c790_stage_readback(o,g,prior,&old,&r,1)) return r;
    r.result=C790_STAGE_MEMORY;
    if(!c790_stage_gate(o,g,prior) || !memory_ok()) return r;
    c790_rt_snapshot(o->phy,&live);
    if(!c790_rt_same_latch(&live,&r.latch[1][1]) ||
       !c790_stage_gate(o,g,prior)) return r;
    r.memory=1;r.result=C790_STAGE_PASS;
    return r;
}
#endif
