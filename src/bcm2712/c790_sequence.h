/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only CPU snapshot sequence; not live display or runtime DMA.
 */
#ifndef C790_SEQUENCE_H
#define C790_SEQUENCE_H
#include "c790_preview.h"
#include "../../scripts/unicam/amiga/c790_capture.h"
#define C790_SEQ_COUNT (C790_RUN_FRAMES/5u)
#define C790_SEQ_CAP (400u*301u*3u)
enum { C790_SEQ_PASS, C790_SEQ_NOT_READY, C790_SEQ_ALLOC,
       C790_SEQ_CAPTURE, C790_SEQ_DISPLAY };
struct c790_sequence_report {
    uint32_t version,result,captured,shown,width,height,distinct;
    uint32_t max_copy_us,max_blit_us,first_hash,last_hash;
};
static inline int c790_sequence_copy(const volatile uint8_t *src,
    const struct c790_frame_report *f,uint8_t *dst,uint32_t *hash)
{
    if(!src || !dst || !hash || !f || f->length!=C790_FRAME_SLOT_LEN ||
       !((f->width==720u && (f->height==576u||f->height==577u)) ||
         (f->width==800u && (f->height==600u||f->height==601u))) ||
       f->stride!=((f->width*3u+15u)&~15u) ||
       (uint64_t)f->stride*f->height>f->length) return 0;
    unsigned w=f->width/2u,h=(f->height+1u)/2u;
    /* The unused slot tail must retain the original fill pattern. */
    for(unsigned i=f->stride*f->height;i<f->length;++i)
        if(src[i]!=(uint8_t)(C790_CAP_FILL>>(8u*(i&3u)))) return 0;
    uint32_t v=2166136261u;
    for(unsigned y=0;y<h;++y)
        for(unsigned x=0;x<w;++x)
            for(unsigned b=0;b<3;++b) {
                uint8_t pixel=src[2u*y*f->stride+6u*x+b];
                *dst++=pixel;
                v=(v^pixel)*16777619u;
            }
    *hash=v;
    return 1;
}
#endif
