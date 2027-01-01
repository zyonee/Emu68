/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Two private full-size BGR snapshots. Verify against the stopped scan. */
#ifndef C790_NATIVE_SNAPSHOT_H
#define C790_NATIVE_SNAPSHOT_H
#include "c790_sequence.h"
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
#endif
