/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Two private full-size BGR snapshots. Verify against the stopped scan. */
#ifndef C790_NATIVE_SNAPSHOT_H
#define C790_NATIVE_SNAPSHOT_H
#include "c790_live_preview.h"
struct c790_private_report {
    uint32_t version,result,count,max_us,hash[2],verified;
};
static inline int c790_private_check(const uint8_t *data,
    const struct c790_frame_report *f,struct c790_private_report *p,unsigned draws)
{
    if(!data || f->version!=10 || f->result!=C790_FRAME_PASS ||
       !f->muted || !f->stopped || f->guards || f->first_tail_changed ||
       f->second_tail_changed || !c790_run_export_ok(f) ||
       f->length!=C790_FRAME_SLOT_LEN || draws>f->run_completed ||
       p->count!=f->run_completed-draws ||
       !p->max_us || p->verified || f->stride!=f->width*3u ||
       (f->width!=720 && f->width!=800)) return 0;
    unsigned bytes=f->stride*f->height;
    if(!bytes || bytes>C790_FULL_CAP || (bytes&3u)) return 0;
    for(unsigned n=0;n<2;++n) {
        uint32_t hash=2166136261u;
        const uint8_t *s=data+n*C790_FULL_CAP;
        for(unsigned j=0;j<bytes;++j) hash=(hash^s[j])*16777619u;
        if(hash!=p->hash[n]) return 0;
        for(unsigned j=bytes;j<f->length;j+=4)
            hash=c790_frame_hash_word(hash,C790_CAP_FILL);
        if(hash!=(n?f->hash:f->run_slot0_hash)) return 0;
        ++p->verified;
    }
    return 1;
}
static inline int c790_private_verify(const uint8_t *data,
    const struct c790_frame_report *f,struct c790_private_report *p)
{
    return c790_private_check(data,f,p,0);
}

/* Odd completions copy slot 0. Even completions validate the slot 1
 * tail and draw the previous private image. Copy both final slots for
 * comparison against the stopped scan. No framebuffer reads in flight. */
struct c790_half_report {
    uint32_t version,result,drawn,max_draw_us,changes,last_hash,width,height;
};
static inline int c790_half_step(const volatile uint8_t *src,
    const struct c790_frame_report *f,uint8_t *data,struct c790_private_report *p,
    volatile uint8_t *dst,struct c790_preview_report screen,
    uint64_t (*ticks)(void),uint32_t freq,void (*barrier)(void),
    struct c790_half_report *h)
{
    const unsigned i=f->run_completed;
    if(!i || i>C790_NATIVE_MEDIUM_FRAMES || !data || !dst || !freq ||
       p->count!=(i>>1) || h->drawn!=(i-1u)/2u) return 0;
    uint64_t start=ticks();
    if((i&1u) || i==C790_NATIVE_MEDIUM_FRAMES) {
        unsigned n=!(i&1u);
        if(!c790_snapshot_copy(src,f,data+n*C790_FULL_CAP,&p->hash[n],1)) return 0;
        barrier();
        uint32_t us=c790_run_us(ticks()-start,freq);
        if(!us) return 0;
        if(us>p->max_us) p->max_us=us;
        ++p->count;
    } else {
        if(!c790_snapshot_tail(src,f) ||
           !c790_live_draw(data,f->width,f->height,p->hash[0],dst,&screen)) return 0;
        barrier();
        uint32_t us=c790_run_us(ticks()-start,freq);
        if(!us) return 0;
        if(us>h->max_draw_us) h->max_draw_us=us;
        if(h->drawn && h->last_hash!=screen.dst_hash) ++h->changes;
        h->last_hash=screen.dst_hash;
        ++h->drawn;
    }
    return 1;
}
static inline int c790_half_verify(const uint8_t *data,
    const struct c790_frame_report *f,struct c790_private_report *p,
    const struct c790_half_report *h)
{
    return h->drawn==C790_NATIVE_MEDIUM_FRAMES/2u-1u && h->max_draw_us &&
        f->run_completed==C790_NATIVE_MEDIUM_FRAMES &&
        c790_private_check(data,f,p,h->drawn);
}
/* Only called after isolation restoration and stopped-slot verification. */
struct c790_view_report {
    uint32_t version,result,drawn,verified,max_draw_us,max_verify_us,width,height;
};
static inline int c790_view_pair(const uint8_t *data,
    const struct c790_frame_report *f,const struct c790_private_report *copy,
    volatile uint8_t *dst,struct c790_preview_report screen,
    uint64_t (*ticks)(void),uint32_t freq,void (*barrier)(void),
    struct c790_view_report *v)
{
    *v=(struct c790_view_report){.version=1,.result=1,
        .width=screen.width,.height=screen.height};
    if(!data || !freq || copy->result || copy->verified!=2 ||
       copy->count!=C790_NATIVE_MEDIUM_FRAMES || !f->stopped || !f->muted ||
       f->result!=C790_FRAME_PASS || f->guards) return 0;
    for(unsigned n=0;n<2;++n) {
        v->result=2;
        uint64_t start=ticks();
        if(!c790_live_draw(data+n*C790_FULL_CAP,f->width,f->height,
                           copy->hash[n],dst,&screen)) return 0;
        barrier();
        uint64_t drawn=ticks();
        ++v->drawn;
        v->result=3;
        if(!c790_preview_verify(dst,&screen)) return 0;
        uint64_t end=ticks();
        ++v->verified;
        v->result=4;
        if(drawn<=start || end<=drawn) return 0;
        uint32_t draw=c790_run_us(drawn-start,freq);
        uint32_t verify=c790_run_us(end-drawn,freq);
        if(!draw || !verify) return 0;
        if(draw>v->max_draw_us) v->max_draw_us=draw;
        if(verify>v->max_verify_us) v->max_verify_us=verify;
    }
    v->result=0;
    return 1;
}
#endif
