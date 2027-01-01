/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Opt-in bounded frame experiment after validated same-boot isolated restart.
 * Shared aperture is NOT hardware isolation; never change PCIe or BME.
 */
#ifndef C790_RESTART_LIVE_H
#define C790_RESTART_LIVE_H
#include "c790_restart_stage.h"

enum { C790_LIVE_PASS,C790_LIVE_GATE,C790_LIVE_CLEAR,C790_LIVE_STAGE,
       C790_LIVE_MEMORY,C790_LIVE_ARM,C790_LIVE_STREAM,C790_LIVE_ACK,
       C790_LIVE_EVIDENCE,C790_LIVE_STOP,C790_LIVE_QUEUE,
       C790_LIVE_SECOND_ACK,C790_LIVE_SECOND_EVIDENCE,C790_LIVE_COPY, C790_LIVE_DRAIN,C790_LIVE_DRAW,C790_LIVE_HANDOFF,
       C790_LIVE_EARLY_FS,C790_LIVE_EARLY_QUEUE,C790_LIVE_EARLY_CLEAR };
#define C790_LIVE_RUN_FRAMES 8u
#define C790_LIVE_LONG_FRAMES 120u
#define C790_LIVE_TRACE (C790_LIVE_RUN_FRAMES-1u)
static inline unsigned c790_live_count(unsigned mode)
{
    return mode==11?C790_LIVE_SUSTAINED_FRAMES:(mode==3 || mode==4 || mode==5 || mode==7 || mode==8 || mode==9 || mode==10)?C790_LIVE_LONG_FRAMES:mode==2?C790_LIVE_RUN_FRAMES:(mode==1 || mode==6)?2u:mode==0?1u:0u;
}
struct c790_live_step {
    unsigned index,slot,kind,polls,lines;
    struct c790_rt_latch complete;
};
struct c790_live_report {
    unsigned result,prepared,arm_attempt,kind,armed_kind,polls,lines,stopped,muted;
    unsigned queued,second_kind,second_polls,second_lines,frames;
    unsigned slot_frames[2],exact,retained,poll_sum,poll_max,line_wraps;
    unsigned copy_attempted,copy_ok,copy_samples;
    struct c790_rt_latch copy_before,copy_after;
    unsigned drain_attempts,drained,drain_slots[2],draw_attempts,drawn;
    struct c790_rt_latch drain_before,drain_after,draw_after;
    unsigned overlap_attempts,overlap_done,overlap_pending,overlap_ack_during;
    struct c790_rt_latch overlap_before,overlap_after;
    unsigned handoff_attempts,handoff_done,handoff_pending,handoff_completed;
    unsigned handoff_ack_during,handoff_poll_sum,handoff_poll_max;
    struct c790_rt_latch handoff_before,handoff_after;
    unsigned early_polls,early_attempt,early_clears,early_poll_sum,early_poll_max;
    unsigned ack_samples,ack_unstable;
    struct c790_rt_latch early_before,early_after;
    struct c790_live_step run[C790_LIVE_TRACE];
    struct c790_rt_latch cleared,idle,active,complete,final,second;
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
/* Poll immediately in bounded bursts before yielding a DOS tick. */
static inline int c790_live_wait(const struct c790_rt_ops *o,unsigned *polls)
{
    const struct c790_phy_ops *p=o->phy;
    for(*polls=1;*polls<=10;++*polls) {
        if(!o->mapping()) return 0;
        for(unsigned j=0;j<256;++j) {
            uint32_t status=p->read(C790_CSI);
            if(status&C790_ERRORS) return 0;
            if(status&C790_FE_ACK) return o->mapping();
        }
        p->delay(1);
    }
    return 0;
}
/* Opt-in short sleeps, separate from the bridge/settling delays.
 * First step starts the deadline, later steps sleep and check it.
 * A fixed iteration cap is independent of the timer implementation. */
struct c790_live_poller {
    int (*step)(void *context,unsigned poll);
    int (*finish)(void *context);
    void *context;
    unsigned limit; /* zero retains the 200-burst policy */
    int (*queued)(void *context); /* optional timing after requeue write */
    int (*observed)(void *context); /* before post-ACK mapping check */
    unsigned low_only; /* 1: low-only; 2: compact capture-only rearm */
    int (*sample)(void *context,const struct c790_rt_latch *last,
                  uint64_t addr,unsigned height,unsigned stride,
                  uint32_t debug,uint64_t pointer);
};
#define C790_LIVE_POLL_LIMIT 200u
#define C790_LIVE_QUICK_LIMIT 800u
#define C790_LIVE_SPIN_LIMIT 20000u
static inline unsigned c790_live_poll_limit(const struct c790_live_poller *p)
{
    return p && p->limit?p->limit:C790_LIVE_POLL_LIMIT;
}
static inline int c790_live_poll_valid(const struct c790_live_poller *p)
{
    const unsigned limit=c790_live_poll_limit(p);
    return limit<=C790_LIVE_QUICK_LIMIT || limit==C790_LIVE_SPIN_LIMIT;
}
static inline int c790_live_wait_policy(const struct c790_rt_ops *o,
    unsigned *polls,const struct c790_live_poller *policy,
    const struct c790_rt_latch *last,uint64_t addr,unsigned height,unsigned stride)
{
    if(!policy) return c790_live_wait(o,polls);
    if(!policy->step || !policy->finish || !c790_live_poll_valid(policy)) return 0;
    for(*polls=1;*polls<=c790_live_poll_limit(policy);++*polls) {
        if(!policy->step(policy->context,*polls) || !o->mapping()) return 0;
        for(unsigned j=0;j<16;++j) {
            uint32_t status=o->phy->read(C790_CSI);
            if(status&C790_ERRORS) return 0;
            if(status&C790_FE_ACK)
                return (!policy->observed || policy->observed(policy->context)) &&
                       o->mapping() && policy->finish(policy->context);
            /* Passive observation only. The address and debug registers
             * are asynchronous; do not treat them as ownership proof. */
            if(!j && policy->sample && last) {
                uint32_t debug=o->phy->read(C790_CSI+0x38u);
                uint32_t lo=o->phy->read(C790_CSI+0x2cu);
                uint32_t hi=o->phy->read(C790_CSI+0x3cu);
                if(!policy->sample(policy->context,last,addr,height,stride,
                    debug,((uint64_t)hi<<32)|lo)) return 0;
            }
        }
    }
    return 0;
}
/* Sustained stream: preserve the narrow terminal observation immediately
 * after seeing ACK, before the relatively expensive mapping and clock
 * callbacks. Never infer a missed terminal from next-slot progress.
 * The two DEBUG samples must agree, ACK/FE must remain asserted, and
 * the ordinary exact address/counter/descriptor gates still apply.
 * Return 2 for incoherent evidence (not a timeout).
 */
static inline int c790_live_wait_edge(const struct c790_rt_ops *o,
    unsigned *polls,const struct c790_live_poller *policy,
    struct c790_rt_latch *done,struct c790_live_report *r)
{
    const struct c790_phy_ops *p=o->phy;
    const uint32_t b=C790_CSI;
    if(!policy || !policy->step || !policy->finish ||
       !c790_live_poll_valid(policy)) return 0;
    for(*polls=1;*polls<=c790_live_poll_limit(policy);++*polls) {
        if(!policy->step(policy->context,*polls) || !o->mapping()) return 0;
        for(unsigned j=0;j<16;++j) {
            const uint32_t status=p->read(b);
            if(status&C790_ERRORS) return 0;
            if(!(status&C790_FE_ACK)) continue;
            const uint32_t debug=p->read(b+0x38u);
            const uint32_t lo=p->read(b+0x2cu),hi=p->read(b+0x3cu);
            const uint32_t debug2=p->read(b+0x38u);
            const uint32_t status2=p->read(b);
            ++r->ack_samples;
            c790_rt_snapshot(p,done);
            const uint32_t status3=done->status;
            done->debug=debug;done->lo=lo;done->hi=hi;done->status=status;
            const uint32_t required=C790_FE_ACK|0x10u;
            if(debug!=debug2 || (status&required)!=required ||
               (status2&required)!=required || (status3&required)!=required ||
               ((status|status2|status3)&C790_ERRORS)) {
                ++r->ack_unstable;
                return 2;
            }
            return o->mapping() && policy->finish(policy->context)?1:0;
        }
    }
    return 0;
}
/* Only a new-slot pointer witnessed before fresh FE_ACK permits reading
 * the completed old slot. A retained old terminal is not ownership proof.
 * The final descriptor is never followed by another queue. */
typedef int (*c790_live_copy_fn)(void *context);
static inline int c790_live_wait_copy(const struct c790_rt_ops *o,
    const struct c790_capture *c,uint64_t old,uint64_t addr,
    const struct c790_rt_latch *last,struct c790_live_report *r,
    unsigned *polls,c790_live_copy_fn copy,void *context)
{
    const struct c790_phy_ops *p=o->phy;
    const uint64_t limit=addr+(uint64_t)c->height*(c->stride>>4)-1u;
    for(*polls=1;*polls<=10;++*polls) {
        if(!o->mapping()) return 0;
        for(unsigned j=0;j<256;++j) {
            uint32_t status=p->read(C790_CSI);
            if(status&C790_ERRORS) return 0;
            if(status&C790_FE_ACK) return o->mapping();
            if(r->copy_attempted || (j&15u)) continue;
            struct c790_rt_latch l;
            c790_rt_snapshot(p,&l);
            r->copy_before=l;++r->copy_samples;
            uint64_t seen=((uint64_t)l.hi<<32)|l.lo;
            if(l.ctrl!=C790_CH_ACTIVE || (l.status&C790_ERRORS) ||
               !c790_rt_latch_fields(&l,c) || !c790_rt_channels(p) ||
               !o->mapping()) return 0;
            if(l.status&C790_FE_ACK) return 1;
            if(seen==old) continue;
            if(seen<addr || seen>limit ||
               (l.debug>>16)!=(last->debug>>16) ||
               ((l.debug-last->debug)&0xffffu)>c->height) return 0;
            /* Recheck ACK immediately before the single CPU-only copy. */
            status=p->read(C790_CSI);
            if(status&C790_ERRORS) return 0;
            if(status&C790_FE_ACK) return o->mapping();
            r->copy_attempted=1;
            int copied=copy(context);
            c790_rt_snapshot(p,&r->copy_after);
            l=r->copy_after;seen=((uint64_t)l.hi<<32)|l.lo;
            if(!copied || l.ctrl!=C790_CH_ACTIVE ||
               (l.status&C790_ERRORS) || !c790_rt_latch_fields(&l,c) ||
               seen<addr || seen>limit || !c790_rt_channels(p) ||
               !o->mapping()) return 0;
            r->copy_ok=1;
            if(l.status&C790_FE_ACK) return 1;
        }
        p->delay(1);
    }
    return 0;
}
/* FE_ACK with the exact terminal proves a completed single-shot
 * descriptor. No next descriptor may be queued until the CPU consumer
 * returns and the same completed channel state has been revalidated.
 * Unmatched/inactive discard counts may increase while waiting. */
typedef int (*c790_live_drain_fn)(void *context,unsigned frame,unsigned slot);
static inline int c790_live_drain_gate(const struct c790_rt_ops *o,
    const struct c790_capture *c,const struct c790_rt_latch *l,
    const struct c790_rt_latch *last)
{
    return l->ctrl==C790_CH_ACTIVE && (l->status&C790_FE_ACK) &&
        !(l->status&C790_ERRORS) &&
        (l->status&C790_CH_MASK)==(last->status&C790_CH_MASK) &&
        l->debug==last->debug && l->lo==last->lo && l->hi==last->hi &&
        c790_rt_latch_fields(l,c) && c790_rt_channels(o->phy) && o->mapping();
}
static inline int c790_live_drain(const struct c790_rt_ops *o,
    const struct c790_capture *c,const struct c790_rt_latch *last,
    struct c790_live_report *r,unsigned count,c790_live_drain_fn drain,c790_live_drain_fn draw,void *context)
{
    const unsigned frame=r->frames, slot=(frame-1u)&1u;
    if(frame<2 || frame>count || (count>C790_LIVE_LONG_FRAMES &&
       (count!=C790_LIVE_SUSTAINED_FRAMES || frame!=count)) || r->drained!=frame-2u)
        return 0;
    c790_rt_snapshot(o->phy,&r->drain_before);
    if(!c790_live_drain_gate(o,c,&r->drain_before,last)) return 0;
    ++r->drain_attempts;
    const int copied=drain(context,frame,slot);
    c790_rt_snapshot(o->phy,&r->drain_after);
    if(!copied || !c790_live_drain_gate(o,c,&r->drain_after,last)) return 0;
    ++r->drained;++r->drain_slots[slot];
    if(draw) {
        /* Only private CPU memory is presented. Revalidate before
         * returning permission to submit another descriptor. */
        r->result=C790_LIVE_DRAW;
        ++r->draw_attempts;
        const int painted=draw(context,frame,slot);
        c790_rt_snapshot(o->phy,&r->draw_after);
        if(!painted || !c790_live_drain_gate(o,c,&r->draw_after,last)) return 0;
        ++r->drawn;
    }
    return 1;
}
/* A queued single-shot may still expose the previous terminal pointer.
 * During the draw callback only private CPU memory is accessed, never
 * either DMA slot. Completion is independently proved by the usual
 * exact terminal, ACK and counter checks after the callback. */
static inline int c790_live_draw_pending_gate(const struct c790_rt_ops *o,
    const struct c790_capture *c,const struct c790_rt_latch *l,
    uint64_t old,uint64_t addr)
{
    const uint64_t seen=((uint64_t)l->hi<<32)|l->lo;
    const uint64_t limit=addr+(uint64_t)c->height*(c->stride>>4)-1u;
    return l->ctrl==C790_CH_ACTIVE && !(l->status&C790_ERRORS) &&
        c790_rt_latch_fields(l,c) && c790_rt_channels(o->phy) && o->mapping() &&
        (seen==old || (seen>=addr && seen<=limit));
}
static inline int c790_live_draw_pending(const struct c790_rt_ops *o,
    const struct c790_capture *c,struct c790_live_report *r,
    uint64_t old,uint64_t addr,c790_live_drain_fn draw,void *context)
{
    const unsigned frame=r->frames;
    if(frame<2 || frame>=C790_LIVE_LONG_FRAMES ||
       r->drained!=frame-1u || r->drawn!=frame-2u) return 0;
    c790_rt_snapshot(o->phy,&r->overlap_before);
    if(!c790_live_draw_pending_gate(o,c,&r->overlap_before,old,addr)) return 0;
    const int pending=!(r->overlap_before.status&C790_FE_ACK);
    ++r->overlap_attempts;++r->draw_attempts;
    r->overlap_pending+=pending;
    const int painted=draw(context,frame,(frame-1u)&1u);
    c790_rt_snapshot(o->phy,&r->overlap_after);
    r->draw_after=r->overlap_after;
    if(!painted || !c790_live_draw_pending_gate(o,c,&r->overlap_after,old,addr) ||
       (!pending && !(r->overlap_after.status&C790_FE_ACK))) return 0;
    r->overlap_ack_during+=pending && !!(r->overlap_after.status&C790_FE_ACK);
    ++r->overlap_done;++r->drawn;
    return 1;
}
/* Detect a disjoint live destination with the same conservative
 * ownership rule as the earlier final-slot copy experiment. An exact
 * fresh full-frame completion also proves that the new slot was used.
 * Return -1 on invalid state, 0 for retained old terminal, 1 for
 * new-slot proof, 2 for fully validated new-slot ACK. */
static inline int c790_live_handoff_state(const struct c790_rt_ops *o,
    const struct c790_capture *c,const struct c790_rt_latch *l,
    const struct c790_rt_latch *last,uint64_t old,uint64_t addr)
{
    const uint64_t seen=((uint64_t)l->hi<<32)|l->lo;
    const uint64_t limit=addr+(uint64_t)c->height*(c->stride>>4)-1u;
    if(!c790_live_draw_pending_gate(o,c,l,old,addr)) return -1;
    if(l->status&C790_FE_ACK)
        return seen==limit && c790_audit_delta(last->debug,l->debug,c->height)?2:-1;
    if((l->debug>>16)!=(last->debug>>16) ||
       ((l->debug-last->debug)&0xffffu)>c->height) return -1;
    return seen==old?0:1;
}
/* Once ownership is witnessed, never accept a retained or regressing
 * address, decreasing line progress or disappearing completed ACK. */
static inline int c790_live_handoff_progress(const struct c790_rt_ops *o,
    const struct c790_capture *c,const struct c790_rt_latch *before,
    const struct c790_rt_latch *after,const struct c790_rt_latch *last,
    uint64_t old,uint64_t addr)
{
    const int a=c790_live_handoff_state(o,c,before,last,old,addr);
    const int b=c790_live_handoff_state(o,c,after,last,old,addr);
    const uint64_t before_addr=((uint64_t)before->hi<<32)|before->lo;
    const uint64_t after_addr=((uint64_t)after->hi<<32)|after->lo;
    return a>=1 && b>=a && after_addr>=before_addr &&
        ((after->debug-last->debug)&0xffffu)>=((before->debug-last->debug)&0xffffu);
}
/* Prior frame was already fully validated. Queue only the other slot,
 * then wait for proof before touching the old slot. No third descriptor
 * can be latched while the CPU is copying or drawing. */
static inline int c790_live_handoff(const struct c790_rt_ops *o,
    const struct c790_capture *c,const struct c790_rt_latch *last,
    struct c790_live_report *r,uint64_t old,uint64_t addr,
    c790_live_drain_fn drain,void *context,const struct c790_live_poller *policy)
{
    const unsigned frame=r->frames,slot=(frame-1u)&1u;
    unsigned polls;
    int state=0;
    const uint64_t base=0x1000000000ULL+c->base;
    const uint64_t old_base=(base+(slot?C790_FRAME_SLOT2_OFF:C790_CAP_OFF))>>4;
    const uint64_t new_base=(base+(slot?C790_CAP_OFF:C790_FRAME_SLOT2_OFF))>>4;
    if(frame<2 || frame>=C790_LIVE_LONG_FRAMES || r->drained!=frame-2u ||
       addr!=new_base || old!=old_base+(uint64_t)c->height*(c->stride>>4)-1u ||
       old!=(((uint64_t)last->hi<<32)|last->lo) ||
       (old_base<new_base?new_base-old_base:old_base-new_base)<(c->length>>4))
        return 0;
    ++r->handoff_attempts;
    for(polls=1;polls<=C790_LIVE_POLL_LIMIT;++polls) {
        if(!policy->step(policy->context,polls)) return 0;
        c790_rt_snapshot(o->phy,&r->handoff_before);
        state=c790_live_handoff_state(o,c,&r->handoff_before,last,old,addr);
        if(state<0) return 0;
        if(state) break;
    }
    if(!state || !policy->finish(policy->context)) return 0;
    r->handoff_poll_sum+=polls;
    if(polls>r->handoff_poll_max) r->handoff_poll_max=polls;
    /* Fresh proof after the timing callback, immediately before copy. */
    c790_rt_snapshot(o->phy,&r->handoff_before);
    int before=c790_live_handoff_state(o,c,&r->handoff_before,last,old,addr);
    if(before<state) return 0;
    ++r->drain_attempts;
    r->handoff_pending+=before==1;
    r->handoff_completed+=before==2;
    const int copied=drain(context,frame,slot);
    c790_rt_snapshot(o->phy,&r->handoff_after);
    if(!copied || !c790_live_handoff_progress(o,c,&r->handoff_before,
       &r->handoff_after,last,old,addr)) return 0;
    r->handoff_ack_during+=before==1 && !!(r->handoff_after.status&C790_FE_ACK);
    ++r->handoff_done;++r->drained;++r->drain_slots[slot];
    return 1;
}
static inline struct c790_live_report c790_live_run_mode_handoff(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,unsigned pair,
    c790_live_copy_fn copy,c790_live_drain_fn drain,c790_live_drain_fn draw,void *context,
    const struct c790_live_poller *policy,const struct c790_live_poller *handoff)
{
    struct c790_live_report r={.result=C790_LIVE_GATE};
    struct c790_capture c={.base=f->base,.length=C790_FRAME_SLOT_LEN};
    struct c790_rt_latch l;
    const struct c790_rt_latch *last=&r.complete;
    const unsigned count=c790_live_count(pair);
    const int early=pair==6,stream=pair>=7 && pair<=11,streamcopy=pair>=8 && pair<=11,streamrgb=pair>=9 && pair<=11;
    const int compact=policy && policy->low_only==2;
    const struct c790_phy_ops *p=o->phy;
    const uint32_t b=C790_CSI;
    const uint64_t terminal=((uint64_t)e->hi<<32)|e->lo;
    if(!count || (policy && policy->low_only>2) ||
       (compact && policy->sample) || ((pair==5 || early || stream) && (!policy || copy || (!!draw!=streamrgb) || handoff || (!!drain!=streamcopy))) ||
       ((early || stream) && (policy->queued || policy->observed || policy->low_only || policy->sample)) ||
       (policy && ((policy->low_only && (pair!=5 || !policy->observed || !policy->queued)) || (policy->sample && !policy->low_only))) || (handoff && (!policy || !handoff->step || !handoff->finish || handoff->limit || handoff->queued || handoff->observed || handoff->low_only || handoff->sample)) || (policy && ((pair!=4 && pair!=5 && !early && !stream) || !policy->step || !policy->finish || !c790_live_poll_valid(policy))) || (copy && pair!=2) || (drain && pair!=2 && !streamcopy && !((pair==3 || pair==4) && draw)) || (pair==4 && (!drain || !draw)) || (copy && drain) || (draw && !drain) || !c790_frame_export_ok(f) || !c790_audit_latch(f,e,prior) ||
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
    if(stream) {
        /* One descriptor active, at most one following descriptor pending.
         * Alternate only after fresh FS AND in-slot pointer progress. The
         * previous slot is reusable only after its exact ACK proof. */
        const uint32_t fs=1u,fe=0x10u,ack=C790_FE_ACK;
        uint32_t previous_debug=e->debug;
        uint64_t previous_end=terminal;
        const uint64_t base[2]={
            (0x1000000000ULL+c.base+C790_CAP_OFF)>>4,
            (0x1000000000ULL+c.base+C790_FRAME_SLOT2_OFF)>>4};
        if(base[1]-base[0]<(c.length>>4)) goto stop;
        for(unsigned i=0;i<count;++i) {
            const unsigned slot=i&1u;
            const uint64_t addr=base[slot],next=base[slot^1u];
            const uint64_t limit=addr+(uint64_t)c.height*(c.stride>>4)-1u;
            if(i+1u<count || (streamcopy && i>=2)) {
                r.result=C790_LIVE_EARLY_FS;
                for(r.early_polls=1;r.early_polls<=c790_live_poll_limit(policy);++r.early_polls) {
                    if(!policy->step(policy->context,r.early_polls) || !o->mapping()) goto stop;
                    c790_rt_snapshot(p,&r.early_before);
                    l=r.early_before;
                    const uint64_t seen=((uint64_t)l.hi<<32)|l.lo;
                    if(l.ctrl!=C790_CH_ACTIVE || l.status&(C790_ERRORS|ack|fe) ||
                       !c790_rt_latch_fields(&l,&c) || !c790_rt_channels(p) ||
                       ((l.debug-previous_debug)&0xffffu)>c.height ||
                       (((l.debug>>16)-(previous_debug>>16))&0xffffu)>1u) goto stop;
                    if(seen!=previous_end && (seen<addr || seen>limit)) goto stop;
                    if((l.status&fs) && seen>addr && seen<limit && seen!=previous_end) break;
                }
                if(r.early_polls>c790_live_poll_limit(policy)) goto stop;
                r.early_poll_sum+=r.early_polls;
                if(r.early_polls>r.early_poll_max) r.early_poll_max=r.early_polls;
                if(streamcopy && i>=2) {
                    /* The old slot is fully completed, and no descriptor
                     * referring to it is pending. Copy only before reuse. */
                    r.result=C790_LIVE_HANDOFF;
                    if(r.queued!=i || r.frames!=i || r.drained!=i-2u ||
                       previous_end!=next+(uint64_t)c.height*(c.stride>>4)-1u ||
                       !c790_live_range(f,next,c.length)) goto stop;
                    c790_rt_snapshot(p,&r.handoff_before);
                    const struct c790_rt_latch *before=&r.handoff_before;
                    const uint64_t bp=((uint64_t)before->hi<<32)|before->lo;
                    if(bp<=addr || bp>=limit ||
                       !(before->status&fs) || before->status&(ack|fe|C790_ERRORS) ||
                       ((before->debug-previous_debug)&0xffffu)>c.height ||
                       (((before->debug>>16)-(previous_debug>>16))&0xffffu)>1u ||
                       !c790_live_draw_pending_gate(o,&c,before,previous_end,addr)) goto stop;
                    ++r.handoff_attempts;++r.drain_attempts;++r.handoff_pending;
                    const int copied=drain(context,i,slot^1u);
                    c790_rt_snapshot(p,&r.handoff_after);
                    const struct c790_rt_latch *after=&r.handoff_after;
                    const uint64_t ap=((uint64_t)after->hi<<32)|after->lo;
                    if(after->status&ack) ++r.handoff_ack_during;
                    /* If the frame finishes during copy, do not queue
                     * late or retry. Stop; neither slot is reused. */
                    if(!copied || ap<bp || ap>=limit ||
                       !(after->status&fs) || after->status&(ack|fe|C790_ERRORS) ||
                       ((after->debug-previous_debug)&0xffffu)>c.height ||
                       ((after->debug-previous_debug)&0xffffu)<((before->debug-previous_debug)&0xffffu) ||
                       (((after->debug>>16)-(previous_debug>>16))&0xffffu)>1u ||
                       !c790_live_draw_pending_gate(o,&c,after,previous_end,addr)) goto stop;
                    ++r.handoff_done;++r.drained;++r.drain_slots[slot^1u];
                    r.early_before=*after;
                }
            }
            if(i+1u<count) {
                r.result=C790_LIVE_EARLY_QUEUE;
                if(!o->mapping() || !c790_live_range(f,next,c.length) ||
                   r.queued!=i || r.frames!=i) goto stop;
                ++r.early_attempt;
                p->write(b+0x34u,c.length>>4);
                p->write(b+0x30u,c.stride>>4);
                p->write(b+0x3cu,(uint32_t)(next>>32));
                r.early_before.status=p->read(b);
                if(!(r.early_before.status&fs) ||
                   r.early_before.status&(C790_ERRORS|ack|fe)) goto stop;
                p->write(b+0x2cu,(uint32_t)next);
                c.addr_lo=(uint32_t)next;c.addr_hi=(uint32_t)(next>>32);
                ++r.queued;
                r.run[i%C790_LIVE_TRACE]=(struct c790_live_step){.index=i+2u,.slot=slot^1u};
                c790_rt_snapshot(p,&r.early_after);
                const uint64_t seen=((uint64_t)r.early_after.hi<<32)|r.early_after.lo;
                if((seen<addr || seen>limit) &&
                   (seen<next || seen>next+(uint64_t)c.height*(c.stride>>4)-1u)) goto stop;
                if(r.early_after.ctrl!=C790_CH_ACTIVE ||
                   r.early_after.status&(C790_ERRORS|ack|fe) ||
                   !c790_rt_latch_fields(&r.early_after,&c) ||
                   !c790_rt_channels(p) || !o->mapping()) goto stop;
                /* Retire only this frame's FS while FE/ACK are still
                 * absent. A fresh FS must be observed before reuse. */
                r.result=C790_LIVE_EARLY_CLEAR;
                const uint32_t status=p->read(b);
                if(!(status&fs) || status&(C790_ERRORS|ack|fe)) goto stop;
                p->write(b,fs);
                if(p->read(b)&(fs|C790_ERRORS|ack|fe)) goto stop;
                ++r.early_clears;
            }
            if(streamrgb && i>=2) {
                /* The next descriptor is already queued (except on the
                 * last active frame). Conversion/presentation uses private pixels
                 * only. Completion may occur, but must remain observable. */
                r.result=C790_LIVE_DRAW;
                if(r.drained!=i-1u || r.drawn!=i-2u) goto stop;
                c790_rt_snapshot(p,&r.overlap_before);
                const struct c790_rt_latch *before=&r.overlap_before;
                const uint64_t bp=((uint64_t)before->hi<<32)|before->lo;
                if(bp<addr || bp>limit ||
                   !c790_live_draw_pending_gate(o,&c,before,previous_end,addr) ||
                   ((before->debug-previous_debug)&0xffffu)>c.height ||
                   (((before->debug>>16)-(previous_debug>>16))&0xffffu)>1u ||
                   ((before->status&ack) && (bp!=limit || !(before->status&fe) ||
                     !c790_audit_delta(previous_debug,before->debug,c.height)))) goto stop;
                ++r.overlap_attempts;++r.draw_attempts;
                const int pending=!(before->status&ack);
                r.overlap_pending+=pending;
                const int converted=draw(context,i,slot^1u);
                c790_rt_snapshot(p,&r.overlap_after);
                const struct c790_rt_latch *after=&r.overlap_after;
                const uint64_t ap=((uint64_t)after->hi<<32)|after->lo;
                if(!converted || ap<bp || ap>limit ||
                   !c790_live_draw_pending_gate(o,&c,after,previous_end,addr) ||
                   ((after->debug-previous_debug)&0xffffu)>c.height ||
                   ((after->debug-previous_debug)&0xffffu)<((before->debug-previous_debug)&0xffffu) ||
                   (((after->debug>>16)-(previous_debug>>16))&0xffffu)>1u ||
                   (!pending && !(after->status&ack)) ||
                   ((after->status&ack) && (ap!=limit || !(after->status&fe) ||
                     !c790_audit_delta(previous_debug,after->debug,c.height)))) goto stop;
                r.overlap_ack_during+=pending && !!(after->status&ack);
                ++r.overlap_done;++r.drawn;
            }
            struct c790_live_step *step=i?&r.run[(i-1u)%C790_LIVE_TRACE]:0;
            unsigned *polls=i?&step->polls:&r.polls;
            struct c790_rt_latch *done=i?&step->complete:&r.complete;
            r.result=i?C790_LIVE_SECOND_ACK:C790_LIVE_ACK;
            const int edge=pair==11?c790_live_wait_edge(o,polls,policy,done,&r):
                c790_live_wait_policy(o,polls,policy,0,0,0,0);
            if(!edge) goto stop;
            r.result=i?C790_LIVE_SECOND_EVIDENCE:C790_LIVE_EVIDENCE;
            if(pair!=11) c790_rt_snapshot(p,done);
            const unsigned lines=(done->debug-previous_debug)&0xffffu;
            if(i) step->lines=lines; else r.lines=lines;
            if(i==1) {
                r.second=*done;r.second_lines=lines;r.second_polls=*polls;
            }
            if(edge!=1 || !(done->status&ack) || !(done->status&fe) || done->status&C790_ERRORS ||
               done->ctrl!=C790_CH_ACTIVE || !c790_rt_latch_fields(done,&c) ||
               !c790_rt_channels(p) || !o->mapping() ||
               !lines || lines>c.height || (i && lines!=c.height) ||
               !c790_audit_delta(previous_debug,done->debug,lines) ||
               (((uint64_t)done->hi<<32)|done->lo)!=addr+(uint64_t)lines*(c.stride>>4)-1u)
                goto stop;
            if((done->debug&0xffffu)<(previous_debug&0xffffu)) ++r.line_wraps;
            ++r.frames;++r.slot_frames[slot];
            r.poll_sum+=*polls;
            if(*polls>r.poll_max) r.poll_max=*polls;
            previous_debug=done->debug;
            previous_end=((uint64_t)done->hi<<32)|done->lo;
            last=done;
            if(i+1u==count) break;
            r.result=C790_LIVE_EARLY_CLEAR;
            /* Leave a possible next FS intact; ACK and FE must clear. */
            if(!o->mapping()) goto stop;
            const uint32_t status=p->read(b);
            if((status&(ack|fe))!=(ack|fe) || status&C790_ERRORS) goto stop;
            p->write(b,ack|fe);
            c790_rt_snapshot(p,&l);
            if(l.status&(ack|fe) || !c790_live_draw_pending_gate(o,&c,&l,previous_end,next))
                goto stop;
            struct c790_live_step *following=&r.run[i%C790_LIVE_TRACE];
            following->kind=(((uint64_t)l.hi<<32)|l.lo)==previous_end?2u:1u;
            if(!i) r.second_kind=following->kind;
            if(following->kind==1) ++r.exact; else ++r.retained;
        }
        if(streamcopy) {
            /* Final ACK, no following descriptor: idle completed slot. */
            r.result=C790_LIVE_DRAIN;
            if(!c790_live_drain(o,&c,last,&r,count,drain,streamrgb?draw:0,context)) goto stop;
        }
        r.result=C790_LIVE_PASS;
        goto stop;
    }
    if(early) {
        /* RP1 CSI2: ADDR0 latches the double-buffered descriptor.
         * Queue exactly once, only while slot0 is in flight, not at ACK.
         * No CPU reads of either DMA slot while the channel is active. */
        const uint64_t first=((uint64_t)c.addr_hi<<32)|c.addr_lo;
        const uint64_t next=(0x1000000000ULL+c.base+C790_FRAME_SLOT2_OFF)>>4;
        const uint64_t limit=first+(uint64_t)c.height*(c.stride>>4)-1u;
        r.result=C790_LIVE_EARLY_FS;
        for(r.early_polls=1;r.early_polls<=c790_live_poll_limit(policy);++r.early_polls) {
            if(!policy->step(policy->context,r.early_polls) || !o->mapping()) goto stop;
            c790_rt_snapshot(p,&r.early_before);
            l=r.early_before;
            const uint64_t seen=((uint64_t)l.hi<<32)|l.lo;
            if(l.ctrl!=C790_CH_ACTIVE || l.status&(C790_ERRORS|C790_FE_ACK|0x10u) ||
               !c790_rt_latch_fields(&l,&c) || !c790_rt_channels(p) ||
               ((l.debug-e->debug)&0xffffu)>c.height ||
               (((l.debug>>16)-(e->debug>>16))&0xffffu)>1u) goto stop;
            if(seen!=terminal && (seen<first || seen>limit)) goto stop;
            if(!(l.status&1u) || seen==terminal || seen==first || seen==limit) continue;
            r.result=C790_LIVE_EARLY_QUEUE;
            if(!o->mapping() || !c790_live_range(f,next,c.length) ||
               next-first<(c.length>>4)) goto stop;
            r.early_attempt=1;
            p->write(b+0x34u,c.length>>4);
            p->write(b+0x30u,c.stride>>4);
            p->write(b+0x3cu,(uint32_t)(next>>32));
            /* Recheck the frame boundary immediately before the trigger.
             * Static writes above are identical to the already active fields. */
            r.early_before.status=p->read(b);
            if(!(r.early_before.status&1u) ||
               r.early_before.status&(C790_ERRORS|C790_FE_ACK|0x10u)) goto stop;
            p->write(b+0x2cu,(uint32_t)next);
            c.addr_lo=(uint32_t)next;c.addr_hi=(uint32_t)(next>>32);
            r.queued=1;
            r.run[0]=(struct c790_live_step){.index=2,.slot=1};
            c790_rt_snapshot(p,&r.early_after);
            const uint64_t after=((uint64_t)r.early_after.hi<<32)|r.early_after.lo;
            if((after<first || after>limit) &&
               (after<next || after>next+(uint64_t)c.height*(c.stride>>4)-1u)) goto stop;
            if(r.early_after.ctrl!=C790_CH_ACTIVE ||
               r.early_after.status&C790_ERRORS ||
               !c790_rt_latch_fields(&r.early_after,&c) ||
               !c790_rt_channels(p) || !o->mapping()) goto stop;
            break;
        }
        if(!r.queued) goto stop;
    }
    r.result=C790_LIVE_ACK;
    if(pair) {
        if(!c790_live_wait_policy(o,&r.polls,policy,0,0,0,0)) goto stop;
    } else for(r.polls=1;r.polls<=10;++r.polls) {
        p->delay(1);
        uint32_t status=p->read(b);
        if((status&C790_ERRORS) || !o->mapping()) goto stop;
        if(status&C790_FE_ACK) break;
    }
    if(r.polls>(policy?c790_live_poll_limit(policy):10u)) goto stop;
    r.result=C790_LIVE_EVIDENCE;
    c790_rt_snapshot(p,&r.complete);
    r.lines=(r.complete.debug-e->debug)&0xffffu;
    if(!(r.complete.status&C790_FE_ACK) || (r.complete.status&C790_ERRORS) ||
       r.complete.ctrl!=C790_CH_ACTIVE || !c790_rt_channels(p) ||
       ((compact || early) && !c790_rt_latch_fields(&r.complete,&c)) ||
       !r.lines || r.lines>c.height ||
       !c790_audit_delta(e->debug,r.complete.debug,r.lines)) goto stop;
    uint64_t end=(0x1000000000ULL+c.base+C790_CAP_OFF+
                 (uint64_t)r.lines*c.stride-16u)>>4;
    if((((uint64_t)r.complete.hi<<32)|r.complete.lo)!=end) goto stop;
    r.frames=1;r.slot_frames[0]=1;r.poll_sum=r.poll_max=r.polls;
    if(early) {
        const uint64_t addr=(0x1000000000ULL+c.base+C790_FRAME_SLOT2_OFF)>>4;
        const uint64_t limit=addr+(uint64_t)c.height*(c.stride>>4)-1u;
        struct c790_live_step *step=&r.run[0];
        r.result=C790_LIVE_EARLY_QUEUE;
        /* Clear the first completion only; do not clear a possible next FS.
         * Never write another address, even if the second frame is late. */
        if(!o->mapping()) goto stop;
        const uint32_t status=p->read(b);
        if(!(status&C790_FE_ACK) || status&C790_ERRORS) goto stop;
        p->write(b,r.complete.status&(C790_FE_ACK|0x10u));
        c790_rt_snapshot(p,&l);
        if(l.status&C790_FE_ACK || !c790_live_draw_pending_gate(o,&c,&l,end,addr)) goto stop;
        r.second_kind=step->kind=(((uint64_t)l.hi<<32)|l.lo)==end?2u:1u;
        r.result=C790_LIVE_SECOND_ACK;
        if(!c790_live_wait_policy(o,&step->polls,policy,last,addr,c.height,c.stride)) {
            r.second_polls=step->polls;goto stop;
        }
        r.result=C790_LIVE_SECOND_EVIDENCE;
        c790_rt_snapshot(p,&r.second);
        step->complete=r.second;
        r.second_lines=step->lines=(r.second.debug-last->debug)&0xffffu;
        r.second_polls=step->polls;
        if(!(r.second.status&C790_FE_ACK) ||
           !c790_live_draw_pending_gate(o,&c,&r.second,end,addr) ||
           r.second_lines!=c.height ||
           !c790_audit_delta(last->debug,r.second.debug,c.height) ||
           (((uint64_t)r.second.hi<<32)|r.second.lo)!=limit) goto stop;
        r.frames=2;r.slot_frames[1]=1;
        r.exact=step->kind==1;r.retained=step->kind==2;
        r.line_wraps=(r.second.debug&0xffffu)<(last->debug&0xffffu);
        r.poll_sum+=step->polls;
        if(step->polls>r.poll_max) r.poll_max=step->polls;
        last=&r.second;
    }
    for(unsigned i=1;!early && i<count;++i) {
        /* Reuse only the two known slot bases. A fresh completion
         * and exact terminal are required before each next queue.
         * No AUTO_ARM or reuse of the final completed slot. */
        const unsigned slot=i&1u;
        const unsigned off=slot?C790_FRAME_SLOT2_OFF:C790_CAP_OFF;
        const uint64_t addr=(0x1000000000ULL+c.base+off)>>4;
        /* Skip the initial partial frame. All later frames have already
         * passed exact full-height completion proof. */
        if(drain && i>=2 && !handoff) {
            r.result=C790_LIVE_DRAIN;
            if(!c790_live_drain(o,&c,last,&r,count,drain,pair==4?0:draw,context)) goto stop;
        }
        r.result=C790_LIVE_QUEUE;
        if(!c790_live_range(f,end,c.length) ||
           !c790_live_range(f,addr,c.length)) goto stop;
        if(compact) {
            /* Capture-only: the immediately preceding wait checked the
             * complete mapping after ACK, and the completed descriptor
             * was fully validated. No consumer/callback intervenes here.
             * Reuse that evidence, but freshly read ACK and errors before
             * W1C. The full post-clear descriptor/channel/mapping check
             * below remains mandatory before ANY new address write. */
            l=*last;
            l.status=p->read(b);
            if((l.status&C790_CH_MASK)!=(last->status&C790_CH_MASK) ||
               !(l.status&C790_FE_ACK) || (l.status&C790_ERRORS)) goto stop;
        } else {
            if(!o->mapping()) goto stop;
            c790_rt_snapshot(p,&l);
            if(l.ctrl!=C790_CH_ACTIVE || !(l.status&C790_FE_ACK) ||
               (l.status&C790_ERRORS) || l.debug!=last->debug ||
               l.lo!=last->lo || l.hi!=last->hi ||
               !c790_rt_latch_fields(&l,&c) || !c790_rt_channels(p)) goto stop;
        }
        p->write(b,l.status&C790_CH_MASK);
        c790_rt_snapshot(p,&l);
        if(l.ctrl!=C790_CH_ACTIVE || (l.status&(C790_FE_ACK|C790_ERRORS)) ||
           l.debug!=last->debug || l.lo!=last->lo || l.hi!=last->hi ||
           !c790_rt_latch_fields(&l,&c) || !c790_rt_channels(p) ||
           !o->mapping()) goto stop;
        c.addr_lo=(uint32_t)addr;c.addr_hi=(uint32_t)(addr>>32);
        struct c790_live_step *step=&r.run[(i-1u)%C790_LIVE_TRACE];
        *step=(struct c790_live_step){.index=i+1u,.slot=slot};
        ++r.queued;
        /* The complete pre/post-clear snapshots already prove length,
         * stride and old high address. All two-slot destinations share
         * that high address. Preserve all mapping/readback checks. */
        if(policy && policy->low_only) {
            if(l.hi!=c.addr_hi) goto stop;
        } else {
            p->write(b+0x34u,c.length>>4);
            p->write(b+0x30u,c.stride>>4);
            p->write(b+0x3cu,c.addr_hi);
        }
        p->write(b+0x2cu,c.addr_lo);
        if(policy && policy->queued && !policy->queued(policy->context)) goto stop;
        c790_rt_snapshot(p,&l);
        const uint64_t seen=((uint64_t)l.hi<<32)|l.lo;
        step->kind=seen==addr?1u:seen==end?2u:0u;
        if(i==1) r.second_kind=step->kind;
        if(l.ctrl!=C790_CH_ACTIVE || !step->kind ||
           !c790_rt_latch_fields(&l,&c) || !c790_rt_channels(p) ||
           (l.status&C790_ERRORS) || !o->mapping()) goto stop;
        if(pair==4 && i>=2) {
            if(handoff) {
                r.result=C790_LIVE_HANDOFF;
                if(!c790_live_handoff(o,&c,last,&r,end,addr,drain,context,handoff))
                    goto stop;
            }
            r.result=C790_LIVE_DRAW;
            if(!c790_live_draw_pending(o,&c,&r,end,addr,draw,context)) goto stop;
            if(handoff &&
               (!c790_live_handoff_progress(o,&c,&r.handoff_after,&r.overlap_before,last,end,addr) ||
                !c790_live_handoff_progress(o,&c,&r.overlap_before,&r.overlap_after,last,end,addr)))
                goto stop;
        }
        r.result=C790_LIVE_SECOND_ACK;
        int waited;
        if(copy && i==count-1u) {
            r.result=C790_LIVE_COPY;
            waited=c790_live_wait_copy(o,&c,end,addr,last,&r,&step->polls,copy,context);
        } else waited=c790_live_wait_policy(o,&step->polls,policy,last,addr,c.height,c.stride);
        if(!waited) {
            if(i==1) r.second_polls=step->polls;
            goto stop;
        }
        r.result=C790_LIVE_SECOND_EVIDENCE;
        c790_rt_snapshot(p,&step->complete);
        const struct c790_rt_latch *done=&step->complete;
        step->lines=(done->debug-last->debug)&0xffffu;
        if(i==1) {
            r.second=*done;r.second_lines=step->lines;r.second_polls=step->polls;
        }
        end=addr+(uint64_t)c.height*(c.stride>>4)-1u;
        if(!(done->status&C790_FE_ACK) || (done->status&C790_ERRORS) ||
           done->ctrl!=C790_CH_ACTIVE || !c790_rt_channels(p) ||
           !c790_rt_latch_fields(done,&c) || step->lines!=c.height ||
           !c790_audit_delta(last->debug,done->debug,c.height) ||
           (((uint64_t)done->hi<<32)|done->lo)!=end) goto stop;
        if((done->debug&0xffffu)<(last->debug&0xffffu)) ++r.line_wraps;
        ++r.slot_frames[slot];
        if(step->kind==1) ++r.exact; else ++r.retained;
        r.poll_sum+=step->polls;
        if(step->polls>r.poll_max) r.poll_max=step->polls;
        last=done;
        ++r.frames;
    }
    if(drain) {
        r.result=C790_LIVE_DRAIN;
        if(!c790_live_drain(o,&c,last,&r,count,drain,draw,context)) goto stop;
    }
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
       r.final.debug!=last->debug ||
       r.final.lo!=last->lo || r.final.hi!=last->hi ||
       !c790_rt_geometry_matches(p,g))) r.result=C790_LIVE_EVIDENCE;
    return r;
}
static inline struct c790_live_report c790_live_run_mode_poll(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,unsigned pair,
    c790_live_copy_fn copy,c790_live_drain_fn drain,c790_live_drain_fn draw,void *context,
    const struct c790_live_poller *policy)
{
    return c790_live_run_mode_handoff(o,f,e,prior,g,pair,copy,drain,draw,context,policy,0);
}
static inline struct c790_live_report c790_live_run_mode_draw(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,unsigned pair,
    c790_live_copy_fn copy,c790_live_drain_fn drain,c790_live_drain_fn draw,void *context)
{
    return c790_live_run_mode_poll(o,f,e,prior,g,pair,copy,drain,draw,context,0);
}
static inline struct c790_live_report c790_live_run_mode_consume(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,unsigned pair,
    c790_live_copy_fn copy,c790_live_drain_fn drain,void *context)
{
    return c790_live_run_mode_draw(o,f,e,prior,g,pair,copy,drain,0,context);
}
static inline struct c790_live_report c790_live_run_mode_copy(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,unsigned pair,
    c790_live_copy_fn copy,void *context)
{
    return c790_live_run_mode_consume(o,f,e,prior,g,pair,copy,0,context);
}
static inline struct c790_live_report c790_live_run_mode(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,unsigned pair)
{
    return c790_live_run_mode_copy(o,f,e,prior,g,pair,0,0);
}
static inline struct c790_live_report c790_live_run(const struct c790_rt_ops *o,
    const struct c790_frame_report *f,const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g)
{
    return c790_live_run_mode(o,f,e,prior,g,0);
}
#endif
