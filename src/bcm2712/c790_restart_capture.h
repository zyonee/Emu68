/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * One isolated frame after a verified muted warm restart. No guest
 * execution, no shared-aperture DMA or additional descriptor.
 */
#ifndef C790_RESTART_CAPTURE_H
#define C790_RESTART_CAPTURE_H

enum { C790_RC_PASS,C790_RC_NOT_RUN,C790_RC_ALLOC,C790_RC_GATE,
       C790_RC_MEMORY,C790_RC_MASTER,C790_RC_STREAM,C790_RC_ACK,
       C790_RC_EVIDENCE,C790_RC_FATAL };
struct c790_restart_capture_report {
    uint32_t version,result,backup,prepared,bme_attempted,ack,muted,stopped;
    uint32_t polls,status,debug_before,debug_after,end_lo,end_hi,lines;
    uint32_t rows,changed,hash,tail,slot1_hash,guards,restored,command;
    uint32_t final_debug,master_kind;
};
/* Both address cases are allowed only while the independently tested
 * narrow aperture contains exactly the bounded capture slots and guards.
 * The actual destination must be proven by fresh writes, not readback. */
static inline int c790_restart_capture(const struct c790_phy_ops *p,
    struct c790_frame_context *ctx,struct c790_capture *cap,
    const struct c790_frame_report *f,struct c790_restart_report *r,
    struct c790_restart_capture_report *q,uint32_t *backup)
{
    const struct c790_frame_mem *m=ctx->mem;
    const struct c790_iso_ops *iso=ctx->iso;
    const uint32_t b=C790_CSI;
    struct c790_rt_report timing={.width=f->width,.height=f->height,.vi=f->vi};
    struct c790_frame_report s={.height=f->height,.stride=f->stride};
    struct c790_rt_latch latch={0};
    unsigned verified=0;
    q->result=C790_RC_GATE;
    if(!c790_frame_window(ctx,0)) goto fatal;
    if(!backup || !m->ticks || !m->frequency ||
       !c790_rt_quiet(p) || !c790_rt_geometry_matches(p,&timing))
        goto stop;
    const uint32_t freq=m->frequency();
    if(freq<10u) goto stop;
    m->barrier();
    c790_frame_scan(m,&s);
    if(s.guards || s.first_tail_changed || s.second_tail_changed ||
       s.first_hash!=f->run_slot0_hash || s.hash!=f->hash ||
       s.first_changed!=f->run_slot0_changed || s.changed!=f->changed ||
       !c790_frame_window(ctx,0)) goto fatal;
    q->result=C790_RC_MEMORY;
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4) {
        uint32_t v=m->read(C790_CAP_OFF+i);
        backup[i/4]=v;
        hash=c790_frame_hash_word(hash,v);
    }
    if(hash!=f->run_slot0_hash || !c790_frame_window(ctx,0)) goto fatal;
    q->backup=1;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
        m->write(C790_CAP_OFF+i,C790_CAP_FILL);
    m->barrier();
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
        if(m->read(C790_CAP_OFF+i)!=C790_CAP_FILL) goto stop;
    q->prepared=1;
    q->result=C790_RC_GATE;
    c790_rt_snapshot(p,&latch);
    if(!c790_rt_same_latch(&latch,&r->active) ||
       !c790_rt_quiet(p) || !c790_rt_geometry_matches(p,&timing) ||
       !c790_frame_window(ctx,0)) goto stop;

    q->result=C790_RC_MASTER;
    q->bme_attempted=1;
    iso->set_command(ctx->cmd|4u);
    if(!c790_frame_window(ctx,1)) goto stop;
    c790_rt_snapshot(p,&latch);
    q->master_kind=c790_restart_kind(&latch,cap,f);
    if(latch.ctrl!=C790_CH_ACTIVE || !q->master_kind ||
       !c790_rt_latch_fields(&latch,cap) ||
       !c790_restart_stable(&r->active,&latch) ||
       !c790_rt_quiet(p) || !c790_rt_geometry_matches(p,&timing) ||
       !c790_frame_window(ctx,1)) goto stop;
    q->debug_before=latch.debug;
    q->result=C790_RC_STREAM;
    if(!c790_phy_bridge_set(p,0x0238,4,1) ||
       !c790_phy_bridge_set(p,0x857f,1,0xc0) ||
       !c790_phy_bridge_set(p,0x0004,2,0x0e27)) goto stop;
    q->result=C790_RC_ACK;
    const uint64_t start=m->ticks();
    for(q->polls=1;q->polls<=20000u;++q->polls) {
        if(m->ticks()-start>=freq/10u || !c790_frame_mapping(ctx,1))
            goto stop;
        q->status=p->read(b);
        if(q->status&C790_ERRORS) goto stop;
        if(q->status&C790_FE_ACK) {
            q->ack=1;
            break;
        }
        iso->delay(5);
    }
    if(!q->ack || !c790_run_idle(ctx)) goto stop;
    q->result=C790_RC_EVIDENCE;
    q->debug_after=p->read(b+0x38u);
    q->end_lo=p->read(b+0x2cu);q->end_hi=p->read(b+0x3cu);
    q->lines=(q->debug_after-q->debug_before)&0xffffu;
    if((((q->debug_after>>16)-(q->debug_before>>16))&0xffffu)!=1 ||
       !q->lines || q->lines>cap->height ||
       p->read(b+0x28u)!=C790_CH_ACTIVE || !c790_rt_channels(p)) goto stop;
    const uint64_t end=(0x1000000000ULL+cap->base+C790_CAP_OFF+
                       (uint64_t)q->lines*cap->stride-16u)>>4;
    if(q->end_lo!=(uint32_t)end || q->end_hi!=(uint32_t)(end>>32))
        goto stop;
    verified=1;
stop:
    /* Block new host transactions first, even on timeout or mute failure.
     * Always stop the receiver before inspecting any capture RAM. */
    iso->set_command(ctx->cmd);
    q->muted=c790_phy_mute(p);
    q->stopped=r->stopped=c790_capture_finish(p,cap);
    for(unsigned i=0;i<100 && !iso->quiet();++i) iso->delay(10);
    iso->delay(1000);
    c790_rt_snapshot(p,&r->final);
    q->final_debug=r->final.debug;
    q->command=iso->command();
    if(!q->muted || !q->stopped || !c790_rt_quiet(p) ||
       !c790_frame_window(ctx,0)) goto fatal;

    m->barrier();
    s=(struct c790_frame_report){.height=f->height,.stride=f->stride};
    c790_frame_scan(m,&s);
    q->rows=s.first_rows;q->changed=s.first_changed;q->hash=s.first_hash;
    q->slot1_hash=s.hash;q->guards=s.guards;q->tail=s.first_tail_changed;
    if(s.guards || s.second_tail_changed ||
       s.hash!=f->hash || s.changed!=f->changed) goto fatal;
    if(q->bme_attempted) {
        if(verified) {
            /* The first frame after unmute can be partial. Require every
             * reported row and no writes after its exact terminal line. */
            for(unsigned i=q->lines*cap->stride;i<f->height*f->stride;i+=4)
                if(m->read(C790_CAP_OFF+i)!=C790_CAP_FILL) ++q->tail;
            if(q->rows!=q->lines || !q->changed || q->tail ||
               (r->final.status&C790_ERRORS) ||
               q->final_debug!=q->debug_after) goto fatal;
            q->result=C790_RC_PASS;
        } else if(q->changed || q->final_debug!=f->run_last_debug ||
                  q->ack) goto fatal; /* uncertain DMA, retain isolation */
    } else if(q->final_debug!=f->run_last_debug) goto fatal;

    if(!c790_frame_window(ctx,0)) goto fatal;
    if(q->backup) {
        /* Restore the original slot, preserving U9B's report and final
         * CPU-owned preview verification. Never mask a guard breach. */
        for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
            m->write(C790_CAP_OFF+i,backup[i/4]);
        m->barrier();
        for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
            if(m->read(C790_CAP_OFF+i)!=backup[i/4]) goto fatal;
        q->restored=1;
    }
    s=(struct c790_frame_report){.height=f->height,.stride=f->stride};
    c790_frame_scan(m,&s);
    r->slot0_hash=s.first_hash;r->slot1_hash=s.hash;r->guards=s.guards;
    if(s.guards || s.first_tail_changed || s.second_tail_changed ||
       s.first_hash!=f->run_slot0_hash || s.hash!=f->hash ||
       s.first_changed!=f->run_slot0_changed || s.changed!=f->changed ||
       !c790_frame_window(ctx,0)) goto fatal;
    r->command=q->command=iso->command();
    if(q->result==C790_RC_PASS && !c790_rt_geometry_matches(p,&timing))
        q->result=C790_RC_EVIDENCE;
    if(!c790_frame_window(ctx,0)) goto fatal;
    return 1;
fatal:
    iso->set_command(ctx->cmd);
    if(!q->stopped) {
        q->muted=c790_phy_mute(p);
        q->stopped=r->stopped=c790_capture_finish(p,cap);
        c790_rt_snapshot(p,&r->final);
        q->final_debug=r->final.debug;
    }
    q->command=iso->command();
    q->result=C790_RC_FATAL;
    return 0;
}
#endif
