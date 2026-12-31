/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Isolated muted restart observation. The default experiment neither
 * enables BME, unmutes the bridge, nor writes capture memory. U10C adds
 * a separately gated boot-only capture after the same verified arm.
 */
#ifndef C790_BOOT_RESTART_H
#define C790_BOOT_RESTART_H
#include "c790_boot_frame.h"
#include "../../scripts/unicam/amiga/c790_runtime_capture.h"

enum { C790_RESTART_PASS, C790_RESTART_NOT_RUN, C790_RESTART_GATE,
       C790_RESTART_IDLE, C790_RESTART_ACTIVE, C790_RESTART_FATAL };
struct c790_restart_report {
    uint32_t version,result,attempted,armed,stopped,command;
    uint32_t expected_lo,expected_hi,idle_kind,active_kind;
    uint32_t slot0_hash,slot1_hash,guards;
    struct c790_rt_latch initial,idle,active,final;
};
static inline unsigned c790_restart_kind(const struct c790_rt_latch *l,
    const struct c790_capture *c,const struct c790_frame_report *f)
{
    if(c790_rt_latch_address(l,c)) return 1;
    if(c790_rt_latch_prior(l,f)) return 2;
    return 0;
}
static inline int c790_restart_stable(const struct c790_rt_latch *a,
                                      const struct c790_rt_latch *b)
{
    if(a->debug!=b->debug || a->status!=b->status) return 0;
    for(unsigned i=0;i<4;++i)
        if(a->discard[i]!=b->discard[i]) return 0;
    return 1;
}
#include "c790_restart_capture.h"
static inline int c790_boot_restart_mode(const struct c790_iso_ops *iso,
    const struct c790_phy_ops *p,const struct c790_frame_mem *m,
    const struct c790_frame_report *f,struct c790_restart_report *r,
    struct c790_restart_capture_report *q,uint32_t *backup,
    struct c790_restart_pair_report *pair)
{
    struct c790_frame_context ctx={.iso=iso,.window=c790_iso_read(iso),
        .cmd=0x142u,.mem=m};
    struct c790_capture cap={.base=f->base,.length=C790_FRAME_SLOT_LEN};
    struct c790_rt_report timing={.width=f->width,.height=f->height,.vi=f->vi};
    const uint32_t b=C790_CSI;
    r->result=C790_RESTART_GATE;
    r->command=iso->command();
    if(!c790_frame_window(&ctx,0)) goto fatal;
    if(f->version!=7 || !c790_frame_export_ok(f) ||
       !c790_capture_geometry(&cap,f->width,f->height,f->vi)) return 1;
    r->expected_lo=cap.addr_lo;r->expected_hi=cap.addr_hi;
    c790_rt_snapshot(p,&r->initial);
    struct c790_rt_latch repeat={0};
    p->delay(2);
    c790_rt_snapshot(p,&repeat);
    if(!c790_frame_window(&ctx,0) || !c790_rt_quiet(p) ||
       (repeat.ctrl&1u)) goto fatal;
    if(!c790_rt_same_latch(&repeat,&r->initial) ||
       (repeat.ctrl!=0 && repeat.ctrl!=8u) ||
       !c790_rt_latch_prior(&repeat,f) || repeat.debug!=f->run_last_debug ||
       (repeat.status&~(C790_CH_MASK|C790_RT_HIST_DISCARD)) ||
       ((repeat.discard[0]|repeat.discard[3])&C790_RT_DISCARD_AMOUNT) ||
       !c790_rt_geometry_matches(p,&timing)) return 1;
    if(!c790_frame_window(&ctx,0)) goto fatal;
    r->result=C790_RESTART_IDLE;r->attempted=cap.touched=1;
    p->write(b+0x28u,0);
    if(p->read(b+0x28u)!=0) goto finish;
    /* Acknowledge only existing channel events. Do not clear the
     * historical discard counts: require that they remain unchanged. */
    p->write(b,repeat.status&C790_CH_MASK);
    repeat.status&=~C790_CH_MASK;
    p->write(b+0x24u,1);
    p->write(b+0x40u,(cap.height<<16)|cap.width);
    p->write(b+0x44u,0);
    p->write(b+0x34u,cap.length>>4);
    p->write(b+0x30u,cap.stride>>4);
    p->write(b+0x3cu,cap.addr_hi);
    p->write(b+0x2cu,cap.addr_lo);
    p->delay(2);
    c790_rt_snapshot(p,&r->idle);
    r->idle_kind=c790_restart_kind(&r->idle,&cap,f);
    if(r->idle.ctrl || !r->idle_kind ||
       !c790_rt_latch_fields(&r->idle,&cap) ||
       !c790_restart_stable(&repeat,&r->idle) || !c790_rt_quiet(p) ||
       !c790_rt_geometry_matches(p,&timing) || !c790_frame_window(&ctx,0))
        goto finish;
    r->result=C790_RESTART_ACTIVE;
    r->armed=cap.armed=1;
    p->write(b+0x28u,C790_CH_ACTIVE);
    p->write(b+0x2cu,cap.addr_lo);
    p->delay(2);
    c790_rt_snapshot(p,&r->active);
    r->active_kind=c790_restart_kind(&r->active,&cap,f);
    if(r->active.ctrl==C790_CH_ACTIVE && r->active_kind &&
       c790_rt_latch_fields(&r->active,&cap) &&
       c790_restart_stable(&repeat,&r->active) && c790_rt_quiet(p) &&
       c790_rt_geometry_matches(p,&timing) && c790_frame_window(&ctx,0))
        r->result=C790_RESTART_PASS; /* observation, NOT a DMA qualification */
    if(r->result==C790_RESTART_PASS && q && backup) {
        if(c790_restart_capture(p,&ctx,&cap,f,r,q,backup,pair)) return 1;
        goto fatal;
    }
finish:
    /* BME remains off, even during failed cleanup. */
    r->stopped=c790_capture_finish(p,&cap);
    c790_rt_snapshot(p,&r->final);
    if(!r->stopped || !c790_rt_quiet(p) ||
       r->final.debug!=f->run_last_debug || !c790_frame_window(&ctx,0))
        goto fatal;
    m->barrier();
    struct c790_frame_report scan={.height=f->height,.stride=f->stride};
    c790_frame_scan(m,&scan);
    r->slot0_hash=scan.first_hash;r->slot1_hash=scan.hash;r->guards=scan.guards;
    if(scan.guards || scan.first_tail_changed || scan.second_tail_changed ||
       scan.first_hash!=f->run_slot0_hash || scan.hash!=f->hash ||
       scan.first_changed!=f->run_slot0_changed || scan.changed!=f->changed ||
       !c790_frame_window(&ctx,0)) goto fatal;
    r->command=iso->command();
    return 1;
fatal:
    iso->set_command(0x142u);
    r->command=iso->command();
    r->result=C790_RESTART_FATAL;
    return 0;
}
static inline int c790_boot_restart_ex(const struct c790_iso_ops *iso,
    const struct c790_phy_ops *p,const struct c790_frame_mem *m,
    const struct c790_frame_report *f,struct c790_restart_report *r,
    struct c790_restart_capture_report *q,uint32_t *backup)
{
    return c790_boot_restart_mode(iso,p,m,f,r,q,backup,0);
}
static inline int c790_boot_restart(const struct c790_iso_ops *iso,
    const struct c790_phy_ops *p,const struct c790_frame_mem *m,
    const struct c790_frame_report *f,struct c790_restart_report *r)
{
    return c790_boot_restart_ex(iso,p,m,f,r,0,0);
}
#endif
