/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only one-shot CSI capture inside the same-boot tested aperture.
 */
#ifndef C790_BOOT_FRAME_H
#define C790_BOOT_FRAME_H
#include "c790_boot_latch.h"
#include "c790_dma_path_test.h"

#include "../../scripts/unicam/amiga/c790_frame_report.h"

/* Six 40-frame blocks, including an undelayed recovery block.
 * Diagnostic only; separate from the existing frame report ABI. */
#define C790_SWEEP_GROUPS 6u
#define C790_SWEEP_BLOCK 40u
struct c790_rearm_bin {
    uint32_t delay_us,count,gap_sum_us,gap_min_us,gap_max_us;
    uint32_t rearm_min_us,rearm_max_us,rearm_sum_us,fast;
};
struct c790_rearm_sweep {
    uint32_t version,complete;
    struct c790_rearm_bin bin[C790_SWEEP_GROUPS];
};
static inline unsigned c790_sweep_delay(unsigned group)
{
    static const unsigned delay[C790_SWEEP_GROUPS]={0,25,50,100,200,0};
    return group<C790_SWEEP_GROUPS?delay[group]:0;
}
static inline void c790_sweep_record(struct c790_rearm_bin *b,unsigned gap,unsigned rearm)
{
    if(!b->count || gap<b->gap_min_us) b->gap_min_us=gap;
    if(gap>b->gap_max_us) b->gap_max_us=gap;
    if(!b->count || rearm<b->rearm_min_us) b->rearm_min_us=rearm;
    if(rearm>b->rearm_max_us) b->rearm_max_us=rearm;
    b->gap_sum_us+=gap;b->rearm_sum_us+=rearm;
    b->fast+=gap<=25000u;
    ++b->count;
}
struct c790_fs_reject {
    uint32_t poll,status,previous_debug,debug,lo,hi,valid;
};
struct c790_frame_mem {
    uint32_t (*read)(unsigned);
    void (*write)(unsigned,uint32_t);
    void (*barrier)(void);
    uint64_t (*ticks)(void);
    uint32_t (*frequency)(void);
    int (*snapshot)(unsigned slot,const struct c790_frame_report *r);
    unsigned snapshot_period;
    int (*present)(void); /* CPU-owned snapshot only; never accesses DMA slots */
    unsigned concurrent_copy; /* isolated boot trial, completed disjoint slot only */
    unsigned endurance; /* explicit 240-frame trial, requires pipeline */
    struct c790_rearm_sweep *sweep; /* optional isolated timing experiment */
    unsigned native_early; /* 1 capture only, 2 private snapshots, 3 sustained full-rate */
    void (*native_note)(const char *,const struct c790_frame_report *,
                        const struct c790_fs_reject *);
};
static inline unsigned c790_boot_version(unsigned native,unsigned endurance)
{
    if(native==3) return 11u;
    if(native==2) return 10u;
    if(native==1) return 8u;
    return endurance?7u:6u;
}
struct c790_frame_context {
    const struct c790_iso_ops *iso;
    struct c790_iso_window window;
    uint16_t cmd;
    struct c790_capture capture;
    unsigned bme_armed;
    struct c790_frame_report *report;
    const struct c790_frame_mem *mem;
    struct c790_fs_reject reject;
};
static inline int c790_frame_mapping(struct c790_frame_context *c,unsigned master)
{
    struct c790_iso_window w=c->window;
    return (c->cmd&6u)==2u && w.lo==0x3b000007u && w.hi==0x10u &&
        w.rlo==0x3b000001u && !w.rhi && (w.misc>>27)==7u &&
        c->iso->command()==(c->cmd|(master?4u:0u)) &&
        c790_iso_equal(c790_iso_read(c->iso),w);
}
static inline int c790_frame_window(struct c790_frame_context *c,unsigned master)
{
    return c790_frame_mapping(c,master) && c->iso->quiet();
}
static inline int c790_frame_prepare(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    struct c790_capture q={0};
    if(!c790_frame_window(c,0) || !c790_capture_quiet(o,&q)) return 0;
    o->delay(1);
    if(!c790_capture_quiet(o,&q) ||
       !c790_capture_prepare_ex(o,&c->capture,1) ||
       !c790_frame_window(c,0)) return 0;
    /* Check physical quiescence again even for exact address readback. */
    if(!c790_capture_quiet(o,&q) || o->read(C790_CSI+0x20u) ||
       o->read(0xf312002cu)) return 0;
    for(unsigned i=1;i<4;++i)
        if(o->read(C790_CSI+0x28u+0x40u*i)&1u) return 0;
    c->iso->set_command(c->cmd|4u);
    c->bme_armed=1; /* attempted, finish must disable even on mismatch */
    return c790_frame_window(c,1);
}
/* U7A's ADDR readback after the second latch was the last 16-byte
 * block of the *first* frame. Normal-mode ADDR may expose the active
 * write pointer while the new descriptor waits for frame start.
 * Allow only exact base, the already-qualified zero case, or the
 * exact completed-first-frame end pointer observed both before and
 * after the new latch. This is eligibility to wait, not proof of
 * acceptance: a fresh ACK plus writes in slot 2 remain mandatory. */
static inline unsigned c790_frame_second_address(
    const struct c790_capture *cap,const struct c790_frame_report *r)
{
    if(cap->programmed[5]==cap->addr_lo && cap->active_hi==cap->addr_hi)
        return 1;
    if(cap->zero_idle && !cap->programmed[5] && !cap->active_hi)
        return 2;
    const unsigned lines=r->first_debug&0xffffu;
    if((r->first_debug>>16)!=1u || !lines || lines>cap->height ||
       !cap->stride || (cap->stride&15u) ||
       lines>cap->length/cap->stride) return 0;
    const uint64_t end=(0x1000000000ULL+cap->base+C790_CAP_OFF+
                       (uint64_t)lines*cap->stride-16u)>>4;
    if(r->first_end_lo!=(uint32_t)end ||
       r->first_end_hi!=(uint32_t)(end>>32) ||
       cap->programmed[5]!=r->first_end_lo ||
       cap->active_hi!=r->first_end_hi) return 0;
    return 3;
}
static inline int c790_frame_observe(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    /* The TC358743 can begin with a partial frame. Keep the stream
     * running and submit exactly one new, disjoint descriptor after
     * the first FE_ACK. No AUTO_ARM, no guest execution or wider aperture. */
    struct c790_capture *cap=&c->capture;
    struct c790_frame_report *r=c->report;
    if(!c790_capture_observe(o,cap)) return 0;
    r->first_status=cap->status; r->first_debug=cap->debug;
    r->first_id=cap->frame_id; r->first_ack=cap->ack;
    if(cap->length!=C790_FRAME_SLOT_LEN ||
       C790_CAP_OFF+C790_FRAME_SLOT_LEN>=C790_FRAME_SLOT2_OFF ||
       C790_FRAME_SLOT2_OFF+C790_FRAME_SLOT_LEN>=0x00400000u ||
       (cap->status&C790_ERRORS) || !c790_frame_window(c,1) ||
       o->read(C790_CSI+0x28u)!=C790_CH_ACTIVE ||
       o->read(C790_CSI+0x20u) || o->read(0xf312002cu)) return 0;
    for(unsigned i=1;i<4;++i)
        if(o->read(C790_CSI+0x28u+0x40u*i)&1u) return 0;
    r->first_end_lo=o->read(C790_CSI+0x2cu);
    r->first_end_hi=o->read(C790_CSI+0x3cu);
    /* Clear the sampled channel events before latching the next buffer. */
    o->write(C790_CSI,cap->status&C790_CH_MASK);
    if(o->read(C790_CSI)&(C790_FE_ACK|C790_ERRORS)) return 0;
    r->second_attempted=1;
    cap->ack=0; cap->status=0; cap->polls=0;
    const uint64_t address=(0x1000000000ULL+cap->base+C790_FRAME_SLOT2_OFF)>>4;
    cap->addr_lo=(uint32_t)address;
    cap->addr_hi=(uint32_t)(address>>32);
    o->write(C790_CSI+0x34u,cap->length>>4);
    o->write(C790_CSI+0x30u,cap->stride>>4);
    o->write(C790_CSI+0x3cu,cap->addr_hi);
    o->write(C790_CSI+0x2cu,cap->addr_lo);
    cap->programmed[5]=o->read(C790_CSI+0x2cu);
    cap->active_hi=o->read(C790_CSI+0x3cu);
    cap->active_ctrl=o->read(C790_CSI+0x28u);
    r->second_length_read=o->read(C790_CSI+0x34u);
    r->second_stride_read=o->read(C790_CSI+0x30u);
    r->second_address_kind=c790_frame_second_address(cap,r);
    if(cap->active_ctrl!=C790_CH_ACTIVE ||
       r->second_length_read!=(cap->length>>4) ||
       r->second_stride_read!=(cap->stride>>4) ||
       !r->second_address_kind) return 0;
    r->second_armed=1;
    return c790_capture_observe(o,cap);
}
static inline int c790_frame_finish(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    int stopped=c790_capture_finish(o,&c->capture);
    c->iso->set_command(c->cmd);
    for(unsigned i=0;i<100;++i) {
        if(c->iso->quiet()) break;
        c->iso->delay(10);
    }
    c->iso->delay(1000);
    return stopped && c790_frame_window(c,0);
}
static inline void c790_frame_scan(const struct c790_frame_mem *m,
                                   struct c790_frame_report *r)
{
    r->hash=r->first_hash=2166136261u;
    unsigned first_row_changed=0,second_row_changed=0;
    const unsigned geometry=r->height*r->stride;
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4) {
        const uint32_t word=m->read(i);
        const unsigned changed=word!=C790_CAP_FILL;
        if(i>=C790_CAP_OFF && i<C790_CAP_OFF+C790_FRAME_SLOT_LEN) {
            unsigned off=i-C790_CAP_OFF;
            r->first_changed+=changed;
            r->first_hash=c790_frame_hash_word(r->first_hash,word);
            if(r->stride && off<geometry) {
                first_row_changed|=changed;
                if((off+4)%r->stride==0) {
                    r->first_rows+=first_row_changed;
                    first_row_changed=0;
                }
            } else r->first_tail_changed+=changed;
        } else if(i>=C790_FRAME_SLOT2_OFF &&
                  i<C790_FRAME_SLOT2_OFF+C790_FRAME_SLOT_LEN) {
            unsigned off=i-C790_FRAME_SLOT2_OFF;
            r->changed+=changed;
            r->hash=c790_frame_hash_word(r->hash,word);
            if(r->stride && off<geometry) {
                second_row_changed|=changed;
                if((off+4)%r->stride==0) {
                    r->second_rows+=second_row_changed;
                    second_row_changed=0;
                }
            } else r->second_tail_changed+=changed;
        } else r->guards+=changed;
    }
}
/* DEBUG increments the upper half once and accumulates the number
 * of DMA lines in the lower half (U7A.1: 0x10241 -> 0x20482).
 * This check intentionally refuses any new/unexpected counter behaviour. */
static inline unsigned c790_burst_lines(uint32_t before,uint32_t after,
                                         unsigned height)
{
    if((after>>16)!=(before>>16)+1u ||
       (after&0xffffu)<(before&0xffffu)) return 0;
    unsigned lines=(after&0xffffu)-(before&0xffffu);
    return lines && lines<=height?lines:0;
}
/* Independent modulo-16-bit deltas: one frame and exactly the
 * configured line count. Counter carry into the upper half is NOT
 * accepted. The explicit endurance trial qualifies real wrap behaviour. */
static inline unsigned c790_wrapped_lines(uint32_t before,uint32_t after,
                                          unsigned height)
{
    if(!height || height>601u ||
       (((after>>16)-(before>>16))&0xffffu)!=1u) return 0;
    unsigned lines=((after&0xffffu)-(before&0xffffu))&0xffffu;
    return lines==height?lines:0;
}
static inline void c790_burst_entry_set(struct c790_burst_entry *e,
    uint32_t status,uint32_t debug,uint32_t id,
    const struct c790_frame_report *s,unsigned slot)
{
    e->status=status;e->debug=debug;e->id=id;
    e->rows=slot?s->second_rows:s->first_rows;
    e->changed=slot?s->changed:s->first_changed;
    e->hash=slot?s->hash:s->first_hash;
    e->tail=slot?s->second_tail_changed:s->first_tail_changed;
}
static inline int c790_burst_same(const struct c790_burst_entry *e,
    const struct c790_frame_report *s,unsigned slot)
{
    return e->rows==(slot?s->second_rows:s->first_rows) &&
        e->changed==(slot?s->changed:s->first_changed) &&
        e->hash==(slot?s->hash:s->first_hash) &&
        e->tail==(slot?s->second_tail_changed:s->first_tail_changed);
}
static inline int c790_burst_entry_ok(const struct c790_frame_report *r,unsigned n)
{
    const struct c790_burst_entry *e=&r->burst[n];
    const unsigned lines=c790_burst_lines(n?r->burst[n-1].debug:0,e->debug,r->height);
    return (e->status&C790_FE_ACK) && !(e->status&C790_ERRORS) &&
        lines && e->rows==lines && (!n || lines==r->height) &&
        e->changed && !e->tail;
}
static inline int c790_burst_scan(struct c790_frame_context *c,
                                  struct c790_frame_report *s)
{
    struct c790_frame_report *r=c->report;
    if(!c790_frame_window(c,0)) return 0;
    s->height=r->height;s->stride=r->stride;
    c->mem->barrier();
    c790_frame_scan(c->mem,s);
    if(s->guards || s->first_tail_changed || s->second_tail_changed) {
        r->burst_fault=1;return 0;
    }
    return c790_frame_window(c,0);
}
static inline int c790_burst_quiesce(struct c790_frame_context *c)
{
    if(!c790_frame_window(c,1)) return 0;
    c->iso->set_command(c->cmd);
    for(unsigned i=0;i<100;++i) {
        if(c->iso->quiet()) break;
        c->iso->delay(10);
    }
    c->iso->delay(1000);
    return c790_frame_window(c,0);
}
/* Reuse only the other slot after a fresh FE_ACK, after BME is off,
 * after both buffers were independently measured. No AUTO_ARM. */
static inline int c790_burst_queue(const struct c790_phy_ops *o,
    struct c790_frame_context *c,unsigned n)
{
    struct c790_frame_report *r=c->report;
    struct c790_capture *cap=&c->capture;
    if(n<2 || n>=C790_BURST_FRAMES || r->burst_count!=n ||
       !c790_frame_window(c,0) || !(cap->status&C790_FE_ACK) ||
       o->read(C790_CSI+0x28u)!=C790_CH_ACTIVE ||
       o->read(C790_CSI+0x20u) || o->read(0xf312002cu)) return 0;
    for(unsigned i=1;i<4;++i)
        if(o->read(C790_CSI+0x28u+0x40u*i)&1u) return 0;
    const unsigned slot=(n&1)?C790_FRAME_SLOT2_OFF:C790_CAP_OFF;
    const unsigned prevslot=(n&1)?C790_CAP_OFF:C790_FRAME_SLOT2_OFF;
    const uint64_t prior=(0x1000000000ULL+cap->base+prevslot+
        (uint64_t)r->burst[n-1].rows*cap->stride-16u)>>4;
    if(o->read(C790_CSI+0x2cu)!=(uint32_t)prior ||
       o->read(C790_CSI+0x3cu)!=(uint32_t)(prior>>32)) return 0;
    /* The existing descriptor has ended. With BME blocked, clear only
     * the destination slot; the opposite slot is retained untouched. */
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
        c->mem->write(slot+i,C790_CAP_FILL);
    c->mem->barrier();
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
        if(c->mem->read(slot+i)!=C790_CAP_FILL) {r->burst_fault=1;return 0;}
    if(!c790_frame_window(c,0)) return 0;
    o->write(C790_CSI,cap->status&C790_CH_MASK);
    if(o->read(C790_CSI)&(C790_FE_ACK|C790_ERRORS)) return 0;
    c->iso->set_command(c->cmd|4u);
    if(!c790_frame_window(c,1) || (o->read(C790_CSI)&(C790_FE_ACK|C790_ERRORS)) ||
       o->read(C790_CSI+0x2cu)!=(uint32_t)prior ||
       o->read(C790_CSI+0x3cu)!=(uint32_t)(prior>>32)) return 0;
    const uint64_t addr=(0x1000000000ULL+cap->base+slot)>>4;
    cap->addr_lo=(uint32_t)addr;cap->addr_hi=(uint32_t)(addr>>32);
    cap->ack=0;cap->status=0;cap->polls=0;
    r->burst_attempt=n+1;
    o->write(C790_CSI+0x34u,cap->length>>4);
    o->write(C790_CSI+0x30u,cap->stride>>4);
    o->write(C790_CSI+0x3cu,cap->addr_hi);
    o->write(C790_CSI+0x2cu,cap->addr_lo);
    uint32_t lo=o->read(C790_CSI+0x2cu),hi=o->read(C790_CSI+0x3cu);
    if(o->read(C790_CSI+0x28u)!=C790_CH_ACTIVE ||
       o->read(C790_CSI+0x34u)!=(cap->length>>4) ||
       o->read(C790_CSI+0x30u)!=(cap->stride>>4) ||
       !((lo==cap->addr_lo && hi==cap->addr_hi) ||
         (lo==(uint32_t)prior && hi==(uint32_t)(prior>>32)))) return 0;
    return c790_capture_observe(o,cap);
}
static inline int c790_burst_observe(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    struct c790_frame_report *r=c->report;
    struct c790_capture *cap=&c->capture;
    r->burst_stage=1;
    if(!c790_frame_observe(o,arg)) return 0;
    r->burst_attempt=2;
    if(!c790_burst_quiesce(c)) return 0;
    struct c790_frame_report s={0};
    if(!c790_burst_scan(c,&s)) return 0;
    c790_burst_entry_set(&r->burst[0],r->first_status,r->first_debug,r->first_id,&s,0);
    c790_burst_entry_set(&r->burst[1],cap->status,cap->debug,cap->frame_id,&s,1);
    r->first_rows=s.first_rows;r->first_changed=s.first_changed;r->first_hash=s.first_hash;
    if(!c790_burst_entry_ok(r,0)||!c790_burst_entry_ok(r,1)) return 0;
    r->burst_count=2;r->burst_stage=2;
    for(unsigned n=2;n<C790_BURST_FRAMES;++n) {
        if(!c790_burst_queue(o,c,n) || !c790_burst_quiesce(c)) return 0;
        s=(struct c790_frame_report){0};
        if(!c790_burst_scan(c,&s)) return 0;
        if(!c790_burst_same(&r->burst[n-1],&s,(n-1)&1)) {
            r->burst_fault=1;return 0;
        }
        c790_burst_entry_set(&r->burst[n],cap->status,cap->debug,cap->frame_id,&s,n&1);
        if(!c790_burst_entry_ok(r,n)) return 0;
        r->burst_count=n+1;r->burst_stage=n+1;
    }
    return 1;
}
/* U7C: after hardware-proven four-frame preflight, clear both slots
 * once with BME blocked. Keep BME enabled throughout the timed run.
 * No RAM reads/writes or new descriptor before the preceding FE_ACK. */
static inline uint64_t c790_run_end(const struct c790_capture *cap,unsigned slot)
{
    return (0x1000000000ULL+cap->base+slot+
        (uint64_t)cap->height*cap->stride-16u)>>4;
}
static inline int c790_run_pointer(const struct c790_phy_ops *o,uint64_t p)
{
    return o->read(C790_CSI+0x2cu)==(uint32_t)p &&
        o->read(C790_CSI+0x3cu)==(uint32_t)(p>>32);
}
static inline int c790_run_idle(struct c790_frame_context *c)
{
    for(unsigned i=0;i<200;++i) {
        if(c->iso->quiet()) return c790_frame_window(c,1);
        c->iso->delay(10);
    }
    return 0;
}
static inline uint32_t c790_run_us(uint64_t delta,uint32_t freq)
{
    if(!freq || delta>(uint64_t)freq*10u) return 0;
    return (uint32_t)((delta*1000000u)/freq);
}
/* Shorten polling delay without weakening any ownership checks.
 * Both elapsed timer and poll count bound the wait. */
static inline int c790_run_wait(const struct c790_phy_ops *o,
                                struct c790_frame_context *c,
                                uint32_t freq,uint64_t *ack_tick)
{
    struct c790_capture *cap=&c->capture;
    const uint64_t start=c->mem->ticks();
    const uint64_t limit=(uint64_t)freq/10u;
    if(!limit) return 0;
    for(cap->polls=1;cap->polls<=20000;++cap->polls) {
        if(c->mem->ticks()-start>=limit) return 0;
        cap->status=o->read(C790_CSI);
        if(cap->status&C790_ERRORS) return 0;
        if(cap->status&C790_FE_ACK) {
            *ack_tick=c->mem->ticks();
            cap->ack=1;
            if(!c790_run_idle(c)) return 0;
            cap->debug=o->read(C790_CSI+0x38u);
            cap->frame_id=o->read(C790_CSI+0x48u);
            return 1;
        }
        c->iso->delay(5);
    }
    return 0;
}
/* Fixed timing bins are observations, not a source refresh detector. */
static inline void c790_run_record_gap(struct c790_frame_report *r,uint32_t gap)
{
    if(!r->run_min_gap_us || gap<r->run_min_gap_us) r->run_min_gap_us=gap;
    if(gap>r->run_max_gap_us) r->run_max_gap_us=gap;
    if(gap<=25000u) ++r->run_gap_le25;
    else if(gap<=50000u) ++r->run_gap_le50;
    else ++r->run_gap_over50;
    r->run_gap_sum_us+=gap;
}
/* No guest, display, CPU slot access or shared aperture during this
 * experiment. The existing isolation owner controls BME and teardown.
 * The next slot is queued only after the current slot starts and the
 * earlier use of that next slot has an exact terminal ACK. */
static inline int c790_native_fields(const struct c790_phy_ops *o,
                                     const struct c790_capture *cap)
{
    const uint32_t b=C790_CSI;
    if(o->read(b+0x28u)!=C790_CH_ACTIVE ||
       o->read(b+0x34u)!=(cap->length>>4) ||
       o->read(b+0x30u)!=(cap->stride>>4) ||
       o->read(b+0x40u)!=((cap->height<<16)|cap->width) ||
       o->read(b+0x20u) || o->read(0xf312002cu)) return 0;
    for(unsigned i=1;i<4;++i)
        if(o->read(b+0x28u+0x40u*i)&1u) return 0;
    return 1;
}
static inline uint64_t c790_native_pointer(const struct c790_phy_ops *o)
{
    const uint32_t lo=o->read(C790_CSI+0x2cu),hi=o->read(C790_CSI+0x3cu);
    return ((uint64_t)hi<<32)|lo;
}
static inline int c790_native_deadline(const struct c790_frame_mem *m,
    uint32_t freq,uint64_t start,uint64_t phase)
{
    const uint64_t now=m->ticks();
    return now-start<(uint64_t)freq*60u && now-phase<freq/10u;
}
static inline int c790_native_queue(const struct c790_phy_ops *o,
    struct c790_capture *cap,uint64_t addr,int early)
{
    const uint32_t b=C790_CSI;
    o->write(b+0x34u,cap->length>>4);
    o->write(b+0x30u,cap->stride>>4);
    o->write(b+0x3cu,(uint32_t)(addr>>32));
    const uint32_t status=o->read(b);
    if(status&(C790_FE_ACK|0x10u|C790_ERRORS) || (early && !(status&1u))) return 0;
    cap->addr_lo=(uint32_t)addr;cap->addr_hi=(uint32_t)(addr>>32);
    o->write(b+0x2cu,cap->addr_lo);
    return 1;
}
static inline int c790_native_early_run(const struct c790_phy_ops *o,
    struct c790_frame_context *c,uint32_t freq)
{
    struct c790_frame_report *r=c->report;
    struct c790_capture *cap=&c->capture;
    const struct c790_frame_mem *m=c->mem;
    const uint32_t b=C790_CSI,fs=1u,fe=0x10u,ack=C790_FE_ACK;
    const unsigned target=c790_run_target(r->version);
    if(m->native_early>3 || (r->version==11)!=(m->native_early==3)) return 0;
    if(m->native_early>=2 && ((m->native_early==2 && r->version!=10) ||
       !m->snapshot || !m->barrier || m->snapshot_period!=1)) return 0;
    if(r->version!=8u && r->version!=9u && r->version!=10u && r->version!=11u) return 0;
    const uint64_t base[2]={(0x1000000000ULL+cap->base+C790_CAP_OFF)>>4,
        (0x1000000000ULL+cap->base+C790_FRAME_SLOT2_OFF)>>4};
    const uint64_t span=(uint64_t)cap->height*(cap->stride>>4);
    uint64_t previous_end=base[1]+span-1u;
    uint32_t previous_debug=cap->debug;
    r->run_first_debug=r->run_last_debug=previous_debug;
    r->run_fault=2;
    if(freq<10u || !r->run_prepared || !span || span>(cap->length>>4) ||
       base[1]-base[0]<(cap->length>>4) || (base[0]>>32)!=(base[1]>>32))
        return 0;
    r->run_fault=21;
    if(!c790_frame_window(c,0) || !(cap->status&ack) ||
       !c790_native_fields(o,cap)) return 0;
    r->run_fault=22;
    if(c790_native_pointer(o)!=previous_end ||
       o->read(b+0x38u)!=previous_debug) return 0;
    r->run_fault=23;
    const uint32_t old=o->read(b);
    if(!(old&ack) || (old&C790_ERRORS)) return 0;
    o->write(b,old&C790_CH_MASK);
    if(o->read(b)&(fs|ack|fe|C790_ERRORS)) return 0;
    r->run_fault=24;
    c->iso->set_command(c->cmd|4u);
    if(!c790_frame_window(c,1) || c790_native_pointer(o)!=previous_end ||
       !c790_native_fields(o,cap) || o->read(b)&(ack|fe|C790_ERRORS)) return 0;
    const uint64_t start=m->ticks();
    uint64_t prev=start;
    r->run_attempt=1;
    r->run_fault=25;
    if(!c790_native_queue(o,cap,base[0],0)) return 0;
    for(unsigned i=0;i<target;++i) {
        const uint64_t addr=base[i&1u],next=base[(i&1u)^1u],end=addr+span-1u;
        uint64_t phase=m->ticks();
        cap->ack=0;
        if(i+1u<target) {
            /* Keep exactly the reads that made the decision. No extra
             * MMIO or logging on the frame-start path. valid: 0 none,
             * 1 STATUS only, 2 STATUS + address and DEBUG. */
            unsigned polls;
            for(polls=0;polls<20000u;++polls) {
                if(!c790_native_deadline(m,freq,start,phase)) {
                    r->run_fault=110;
                    c->reject=(struct c790_fs_reject){polls,0,previous_debug,0,0,0,0};
                    return 0;
                }
                const uint32_t status=o->read(b);
                if(status&(ack|fe|C790_ERRORS)) {
                    r->run_fault=(status&C790_ERRORS)?111u:112u;
                    c->reject=(struct c790_fs_reject){polls+1u,status,previous_debug,0,0,0,1};
                    return 0;
                }
                if(status&fs) {
                    const uint64_t seen=c790_native_pointer(o);
                    const uint32_t debug=o->read(b+0x38u);
                    unsigned fault=0;
                    if(((debug-previous_debug)&0xffffu)>cap->height) fault=113;
                    else if((((debug>>16)-(previous_debug>>16))&0xffffu)>1u) fault=114;
                    else if(seen!=previous_end && (seen<addr || seen>end)) fault=115;
                    if(fault) {
                        r->run_fault=fault;
                        c->reject=(struct c790_fs_reject){polls+1u,status,previous_debug,
                            debug,(uint32_t)seen,(uint32_t)(seen>>32),2};
                        return 0;
                    }
                    if(seen>addr && seen<end && seen!=previous_end) break;
                }
                c->iso->delay(5);
            }
            if(polls==20000u) {
                r->run_fault=116;
                c->reject=(struct c790_fs_reject){polls,0,previous_debug,0,0,0,0};
                return 0;
            }
            r->run_fault=12; /* queue boundary */
            if(r->run_attempt!=i+1u || r->run_completed!=i ||
               !c790_frame_mapping(c,1) || !c790_native_fields(o,cap)) return 0;
            const uint32_t status=o->read(b);
            if(!(status&fs) || status&(ack|fe|C790_ERRORS)) return 0;
            if(!c790_native_queue(o,cap,next,1)) return 0;
            ++r->run_attempt;
            const uint64_t seen=c790_native_pointer(o);
            if(seen<addr || seen>end || !c790_native_fields(o,cap)) return 0;
            if((o->read(b)&(fs|ack|fe|C790_ERRORS))!=fs) return 0;
            o->write(b,fs);
            if(o->read(b)&(fs|ack|fe|C790_ERRORS)) return 0;
        }
        r->run_fault=5;
        phase=m->ticks();
        for(cap->polls=1;cap->polls<=20000u;++cap->polls) {
            if(!c790_native_deadline(m,freq,start,phase)) return 0;
            cap->status=o->read(b);
            if(cap->status&C790_ERRORS) return 0;
            if(cap->status&ack) break;
            c->iso->delay(5);
        }
        if(!(cap->status&ack)) return 0;
        /* Read the narrow completion evidence before other MMIO. */
        const uint32_t debug=o->read(b+0x38u);
        const uint64_t seen=c790_native_pointer(o);
        const uint32_t debug2=o->read(b+0x38u),status2=o->read(b);
        const uint64_t now=m->ticks();
        r->run_fault=6;
        r->run_last_debug=debug;
        r->run_last_lo=(uint32_t)seen;r->run_last_hi=(uint32_t)(seen>>32);
        if(debug!=debug2 || (cap->status&(ack|fe))!=(ack|fe) ||
           (status2&(ack|fe|C790_ERRORS))!=(ack|fe) ||
           c790_wrapped_lines(previous_debug,debug,cap->height)!=cap->height ||
           seen!=end || !c790_native_fields(o,cap) ||
           !c790_frame_mapping(c,1)) return 0;
        cap->ack=1;cap->debug=debug;cap->frame_id=o->read(b+0x48u);
        const uint32_t gap=c790_run_us(now-prev,freq);
        r->run_fault=7;
        if(!gap || now-start>=(uint64_t)freq*60u) return 0;
        r->run_elapsed_us=(uint32_t)(((now-start)*1000000u)/freq);
        if(i) c790_run_record_gap(r,gap); else r->run_first_ack_us=gap;
        prev=now;previous_debug=debug;previous_end=seen;
        ++r->run_completed;
        if(i+1u==target) break;
        r->run_fault=13; /* retire only completed ACK/FE, preserve fresh FS */
        if((o->read(b)&(ack|fe|C790_ERRORS))!=(ack|fe)) return 0;
        o->write(b,ack|fe);
        if(o->read(b)&(ack|fe|C790_ERRORS)) return 0;
        const uint64_t after=c790_native_pointer(o);
        if(after!=end && (after<next || after>=next+span)) return 0;
        /* Only the opposite slot is armed. No descriptor for this
         * completed slot can be submitted until the copy returns. */
        if(m->native_early>=2) {
            r->run_fault=120;
            if(r->run_attempt!=r->run_completed+1 || !c790_frame_mapping(c,1))
                return 0;
            m->barrier();
            if(!m->snapshot((i&1u)?C790_FRAME_SLOT2_OFF:C790_CAP_OFF,r)) return 0;
            r->run_fault=121;
            if(!c790_frame_mapping(c,1) || o->read(b)&(ack|fe|C790_ERRORS) ||
               !c790_native_deadline(m,freq,start,now)) return 0;
        }
    }
    r->run_fault=8;
    if(!c790_run_idle(c) || !c790_run_pointer(o,previous_end) ||
       o->read(b+0x38u)!=previous_debug || !c790_burst_quiesce(c)) return 0;
    if(m->native_early>=2) {
        r->run_fault=122;
        m->barrier();
        if(!m->snapshot(C790_FRAME_SLOT2_OFF,r) || !c790_frame_window(c,0)) return 0;
    }
    r->run_fault=0;
    return 1;
}
static inline int c790_run_capture(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    struct c790_frame_report *r=c->report;
    struct c790_capture *cap=&c->capture;
    if(c->mem->snapshot && c->mem->snapshot_period!=1u &&
       c->mem->snapshot_period!=5u) return 0;
    if(c->mem->present && (!c->mem->snapshot || c->mem->snapshot_period!=1u)) return 0;
    if(c->mem->concurrent_copy && (!c->mem->present || !c->mem->snapshot ||
                                   c->mem->snapshot_period!=1u)) return 0;
    if(c->mem->endurance && !c->mem->concurrent_copy) return 0;
    if(c->mem->native_early && (c->mem->native_early>3 ||
       (c->mem->native_early>=2 ? (!c->mem->snapshot || c->mem->snapshot_period!=1)
                                : !!c->mem->snapshot) || c->mem->present ||
       c->mem->concurrent_copy || c->mem->endurance || c->mem->sweep)) return 0;
    r->version=c790_boot_version(c->mem->native_early,c->mem->endurance);
    const unsigned target=c790_run_target(r->version);
    struct c790_rearm_sweep *sweep=c->mem->sweep;
    if(sweep) {
        if(!c->mem->endurance || !c->mem->concurrent_copy ||
           target!=C790_SWEEP_GROUPS*C790_SWEEP_BLOCK) return 0;
        *sweep=(struct c790_rearm_sweep){.version=1};
        for(unsigned i=0;i<C790_SWEEP_GROUPS;++i)
            sweep->bin[i].delay_us=c790_sweep_delay(i);
    }
    if(!c790_burst_observe(o,arg)) return 0;
    if(c->mem->native_early && c->mem->native_note)
        c->mem->native_note("burst passed; preparing slots",r,0);
    r->run_fault=1; /* blocked preparation */
    if(!c->mem->ticks || !c->mem->frequency || !c790_frame_window(c,0) ||
       !c790_run_pointer(o,c790_run_end(cap,C790_FRAME_SLOT2_OFF))) return 0;
    const uint32_t freq=c->mem->frequency();
    if(!freq) return 0;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4) {
        c->mem->write(C790_CAP_OFF+i,C790_CAP_FILL);
        c->mem->write(C790_FRAME_SLOT2_OFF+i,C790_CAP_FILL);
    }
    c->mem->barrier();
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
        if(c->mem->read(C790_CAP_OFF+i)!=C790_CAP_FILL ||
           c->mem->read(C790_FRAME_SLOT2_OFF+i)!=C790_CAP_FILL) {
            r->burst_fault=1;return 0;
        }
    if(!c790_frame_window(c,0)) return 0;
    r->run_prepared=1;
    if(c->mem->native_early) {
        if(c->mem->native_note) c->mem->native_note("native stream starting",r,0);
        const int ok=c790_native_early_run(o,c,freq);
        if(!ok) c->iso->set_command(c->cmd);
        /* Snapshot only after mastering is blocked and mapping is known.
         * These are failure-site diagnostics, never qualification evidence. */
        if(!ok && c790_frame_mapping(c,0)) {
            r->status=o->read(C790_CSI);
            r->run_last_debug=o->read(C790_CSI+0x38u);
            const uint64_t pointer=c790_native_pointer(o);
            r->run_last_lo=(uint32_t)pointer;
            r->run_last_hi=(uint32_t)(pointer>>32);
        }
        if(c->mem->native_note && c->iso->command()==c->cmd)
            c->mem->native_note(ok?"native stream passed":"native stream rejected",r,
                r->run_fault>=110 && r->run_fault<=116?&c->reject:0);
        return ok;
    }
    uint32_t before=cap->debug;
    r->run_first_debug=before;r->run_last_debug=before;
    uint64_t start=c->mem->ticks(),prev=start;
    unsigned master=0,pending=0;
    for(unsigned n=0;n<target;++n) {
        const unsigned slot=(n&1)?C790_FRAME_SLOT2_OFF:C790_CAP_OFF;
        const unsigned old=(n&1)?C790_CAP_OFF:C790_FRAME_SLOT2_OFF;
        uint64_t prior=c790_run_end(cap,old);
        /* Deliberately delay AFTER prior completion, BEFORE all next
         * ownership/mapping validation and descriptor programming. */
        const unsigned group=n/C790_SWEEP_BLOCK;
        const unsigned delay=sweep && n?c790_sweep_delay(group):0;
        if(delay) c->iso->delay(delay);
        uint32_t rearm_us=0;
        r->run_fault=2; /* ownership or prior terminal pointer */
        if(!(master?c790_run_idle(c):c790_frame_window(c,0)) || !(cap->status&C790_FE_ACK) ||
           o->read(C790_CSI+0x28u)!=C790_CH_ACTIVE ||
           o->read(C790_CSI+0x20u) || o->read(0xf312002cu) ||
           !c790_run_pointer(o,prior)) return 0;
        for(unsigned i=1;i<4;++i)
            if(o->read(C790_CSI+0x28u+0x40u*i)&1u) return 0;
        r->run_fault=3; /* stale ACK/error */
        o->write(C790_CSI,cap->status&C790_CH_MASK);
        if(o->read(C790_CSI)&(C790_FE_ACK|C790_ERRORS)) return 0;
        if(!master) {
            c->iso->set_command(c->cmd|4u);
            master=1;
            if(!c790_frame_window(c,1) || !c790_run_pointer(o,prior) ||
               (o->read(C790_CSI)&(C790_FE_ACK|C790_ERRORS))) return 0;
        }
        const uint64_t addr=(0x1000000000ULL+cap->base+slot)>>4;
        cap->addr_lo=(uint32_t)addr;cap->addr_hi=(uint32_t)(addr>>32);
        cap->ack=0;cap->status=0;cap->polls=0;
        r->run_attempt=n+1;
        r->run_fault=4; /* descriptor readback */
        o->write(C790_CSI+0x34u,cap->length>>4);
        o->write(C790_CSI+0x30u,cap->stride>>4);
        o->write(C790_CSI+0x3cu,cap->addr_hi);
        o->write(C790_CSI+0x2cu,cap->addr_lo);
        if(n) {
            const uint64_t delta=c->mem->ticks()-prev;
            const uint32_t us=c790_run_us(delta,freq);
            if(delta>(uint64_t)freq*10u) return 0;
            if(us>r->run_max_rearm_us) r->run_max_rearm_us=us;
            rearm_us=us;
        }
        uint32_t lo=o->read(C790_CSI+0x2cu),hi=o->read(C790_CSI+0x3cu);
        if(o->read(C790_CSI+0x28u)!=C790_CH_ACTIVE ||
           o->read(C790_CSI+0x34u)!=(cap->length>>4) ||
           o->read(C790_CSI+0x30u)!=(cap->stride>>4) ||
           !((lo==cap->addr_lo && hi==cap->addr_hi) ||
             (lo==(uint32_t)prior && hi==(uint32_t)(prior>>32)))) return 0;
        /* U8E: the snapshot is now CPU-owned and outside the isolated
         * aperture. Render only after the next descriptor is latched.
         * Mapping (not bus-idle) must remain exact during this work. */
        int shown=1;
        if(pending) {
            if(!c790_frame_mapping(c,1)) return 0;
            /* The previous terminal pointer and fresh FE_ACK were
             * validated before latching this other, disjoint slot.
             * Never write either slot or rearm it while CPU reads it.
             * The exact narrowed mapping remains in force. */
            if(c->mem->concurrent_copy) {
                c->mem->barrier();
                shown=c->mem->snapshot(old,r);
            }
            if(shown) shown=c->mem->present();
            pending=0;
            if(!c790_frame_mapping(c,1)) return 0;
        }
        r->run_fault=5; /* fresh completion timeout/error */
        uint64_t now=0;
        if(!c790_run_wait(o,c,freq,&now)) return 0;
        r->run_last_debug=cap->debug;
        r->run_last_lo=o->read(C790_CSI+0x2cu);
        r->run_last_hi=o->read(C790_CSI+0x3cu);
        r->run_fault=6; /* exact counter and terminal pointer */
        if((c->mem->endurance?c790_wrapped_lines(before,cap->debug,cap->height):
             c790_burst_lines(before,cap->debug,cap->height))!=cap->height ||
           !c790_run_pointer(o,c790_run_end(cap,slot))) return 0;
        before=cap->debug;
        const uint32_t gap=c790_run_us(now-prev,freq);
        r->run_elapsed_us=c790_run_us(now-start,freq);
        r->run_fault=7;
        if(!gap || !r->run_elapsed_us) return 0;
        if(n) {
            c790_run_record_gap(r,gap);
            if(sweep) c790_sweep_record(&sweep->bin[group],gap,rearm_us);
        }
        else r->run_first_ack_us=gap;
        prev=now;
        r->run_completed=n+1;
        /* Finish the in-flight capture before handling a draw failure. */
        if(!shown) {
            r->run_fault=10;
            (void)c790_burst_quiesce(c);
            return 0;
        }
        /* Stop BME before accessing a DMA slot. The optional presentation
         * callback is deferred until the next validated descriptor. */
        if(c->mem->snapshot && (n+1u)%c->mem->snapshot_period==0) {
            if(c->mem->concurrent_copy && n+1u<target) {
                pending=1;
                continue;
            }
            r->run_fault=9;
            if(!c790_burst_quiesce(c)) return 0;
            master=0;
            if(!c790_frame_window(c,0) || !c790_run_pointer(o,c790_run_end(cap,slot)))
                return 0;
            c->mem->barrier();
            if(!c->mem->snapshot(slot,r) || !c790_frame_window(c,0) ||
               !c790_run_pointer(o,c790_run_end(cap,slot))) return 0;
            pending=c->mem->present!=0;
        }
    }
    if(pending) {
        r->run_fault=10;
        if(!c790_frame_window(c,0) || !c->mem->present() ||
           !c790_frame_window(c,0) ||
           !c790_run_pointer(o,c790_run_end(cap,C790_FRAME_SLOT2_OFF))) return 0;
    }
    r->run_fault=8;
    if(master && !c790_burst_quiesce(c)) return 0;
    r->run_fault=0;
    if(sweep) sweep->complete=1;
    return 1;
}
static inline int c790_frame_timing(const struct c790_phy_ops *p,
    uint32_t *link,uint32_t *vi,uint32_t *w,uint32_t *h)
{
    return p->bread(0x8520,1,link) && p->bread(0x8522,1,vi) &&
        p->bread(0x8582,2,w) && p->bread(0x8588,2,h) &&
        (*link&0x87u)==0x87u;
}
/* Caller must have verified the exact DT, positive controls and negative
 * sentinel during this boot, and must not restore BAR2 after return 0. */
static inline int c790_boot_frame(const struct c790_iso_ops *iso,
    const struct c790_bridge_ops *b,const struct c790_phy_ops *p,
    const struct c790_frame_mem *m,struct c790_frame_report *r)
{
    struct c790_frame_context c={.iso=iso,.window=c790_iso_read(iso),
                                 .cmd=iso->command(),.report=r,.mem=m};
    r->version=c790_boot_version(m->native_early,m->endurance); r->base=0x3b000000u; r->length=C790_FRAME_SLOT_LEN;
    c.capture.length=C790_FRAME_SLOT_LEN;
    c.capture.base=r->base;
    if(!c790_frame_window(&c,0)) goto fatal;
    struct c790_init_report init=c790_bridge_init(b);
    r->init_result=init.result; r->result=C790_FRAME_INIT;
    if(init.result!=C790_INIT_OK) {
        if(init.bridge_changed && !c790_phy_mute(p)) goto fatal;
        goto done;
    }
    r->result=C790_FRAME_TIMING;
    if(!c790_frame_timing(p,&r->link,&r->vi,&r->width,&r->height))
        goto mute;
    p->delay(2);
    if(!c790_frame_timing(p,&r->link_after,&r->vi_after,
                          &r->width_after,&r->height_after) ||
       r->vi!=r->vi_after || r->width!=r->width_after ||
       r->height!=r->height_after ||
       !c790_capture_geometry(&c.capture,r->width,r->height,r->vi))
        goto mute;
    r->stride=c.capture.stride;
    if(!c790_frame_window(&c,0)) goto fatal;
    r->result=C790_FRAME_MEMORY;
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4) m->write(i,C790_CAP_FILL);
    m->barrier();
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4)
        if(m->read(i)!=C790_CAP_FILL) goto mute;
    const struct c790_phy_hooks hooks={&c,c790_frame_prepare,
                                         c790_run_capture,c790_frame_finish};
    struct c790_phy_report phy=c790_phy_run_ex(p,&hooks);
    r->phy_result=phy.result; r->muted=phy.muted;
    r->zero_address=c.capture.zero_idle && !c.capture.programmed[5] &&
        !c.capture.active_hi;
    r->bme_armed=c.bme_armed; r->stopped=c.capture.stopped;
    r->status=c.capture.status; r->debug=c.capture.debug;
    r->frame_id=c.capture.frame_id; r->polls=c.capture.polls; r->ack=c.capture.ack;
    r->active_lo=c.capture.programmed[5]; r->active_hi=c.capture.active_hi;
    r->active_ctrl=c.capture.active_ctrl;
    if(phy.result==8 || phy.result==11 ||
       (c.capture.touched && !c.capture.stopped) ||
       (c.bme_armed && !phy.muted)) goto fatal;
    if(phy.phy_touched) {
        if(!phy.muted || p->read(C790_CSI+0x20u) || p->read(0xf312002cu))
            goto fatal;
        for(unsigned i=0;i<4;++i)
            if(p->read(C790_CSI+0x28u+0x40u*i)&1u) goto fatal;
        r->rx_after=p->read(0xf3114048u);
        r->stop_after=p->read(0xf311404cu);
        if(r->rx_after!=0x10000u || r->stop_after!=0x10001u) goto fatal;
    }
    if(!c790_frame_window(&c,0)) goto fatal;
    r->result=C790_FRAME_PHY;
    if(!phy.muted) goto mute;
    if(!c.bme_armed) goto done;
    m->barrier();
    struct c790_frame_report final={.height=r->height,.stride=r->stride};
    c790_frame_scan(m,&final);
    r->guards=final.guards;r->first_tail_changed=final.first_tail_changed;
    r->second_tail_changed=final.second_tail_changed;
    r->changed=final.changed;r->hash=final.hash;r->second_rows=final.second_rows;
    if(!r->burst_count) {
        r->first_rows=final.first_rows;r->first_changed=final.first_changed;
        r->first_hash=final.first_hash;
    }
    if(r->guards || r->first_tail_changed || r->second_tail_changed || r->burst_fault ||
       (!r->burst_count && ((final.first_changed && (!r->first_ack || (r->first_status&C790_ERRORS))) ||
       (final.changed && (!r->ack || (r->status&C790_ERRORS))))) ||
       (r->burst_attempt>r->burst_count && r->burst_attempt>=3 &&
        ((r->burst_attempt&1)?final.first_changed:final.changed) &&
        (!r->ack || (r->status&C790_ERRORS)))) goto fatal;
    if(r->run_attempt>r->run_completed && r->run_attempt &&
       ((r->run_attempt&1)?final.first_changed:final.changed) &&
       (!r->ack || (r->status&C790_ERRORS))) goto fatal;
    if(r->run_prepared) {
        r->run_slot0_rows=final.first_rows;
        r->run_slot0_changed=final.first_changed;
        r->run_slot0_hash=final.first_hash;
    }
    if(r->burst_count==4 && !r->run_prepared &&
       (!c790_burst_same(&r->burst[2],&final,0) ||
        !c790_burst_same(&r->burst[3],&final,1))) goto fatal;
    r->result=C790_FRAME_EVIDENCE;
    if(!c790_frame_timing(p,&r->link_after,&r->vi_after,
                          &r->width_after,&r->height_after)) goto done;
    if(!phy.result && c.capture.ack && !(r->status&C790_ERRORS) &&
       r->second_armed && r->changed && c790_burst_export_ok(r) && c790_run_export_ok(r) &&
       (r->second_address_kind!=3 || r->first_rows==(r->first_debug&0xffffu)) &&
       r->width_after==r->width &&
       r->height_after==r->height && r->vi_after==r->vi)
        r->result=C790_FRAME_PASS;
    goto done;
mute:
    if(!c790_phy_mute(p)) goto fatal;
    r->muted=1;
done:
    r->command_after=iso->command();
    if(!c790_frame_window(&c,0)) goto fatal;
    return 1;
fatal:
    iso->set_command(c.cmd);
    r->command_after=iso->command();
    r->result=C790_FRAME_FATAL;
    return 0;
}
#endif
