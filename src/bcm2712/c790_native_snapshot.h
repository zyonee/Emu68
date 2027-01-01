/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Two private full-size BGR snapshots. Verify against the stopped scan. */
#ifndef C790_NATIVE_SNAPSHOT_H
#define C790_NATIVE_SNAPSHOT_H
#include "c790_live_preview.h"
struct c790_private_report {
    uint32_t version,result,count,max_us,hash[2],verified;
};
static inline int c790_private_verify(const uint8_t *data,
    const struct c790_frame_report *f,struct c790_private_report *p)
{
    if(!data || f->version!=10 || f->result!=C790_FRAME_PASS ||
       !f->muted || !f->stopped || f->guards || f->first_tail_changed ||
       f->second_tail_changed || !c790_run_export_ok(f) ||
       f->length!=C790_FRAME_SLOT_LEN || p->count!=f->run_completed ||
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
