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
#define C790_FULL_CAP (800u*601u*3u)
enum { C790_SEQ_PASS, C790_SEQ_NOT_READY, C790_SEQ_ALLOC,
       C790_SEQ_CAPTURE, C790_SEQ_DISPLAY };
struct c790_sequence_report {
    uint32_t version,result,captured,shown,width,height,distinct;
    uint32_t max_copy_us,max_blit_us,first_hash,last_hash;
};
static inline int c790_snapshot_tail(const volatile uint8_t *src,
    const struct c790_frame_report *f)
{
    if(!src || !f || f->length!=C790_FRAME_SLOT_LEN ||
       !((f->width==720u && (f->height==576u||f->height==577u)) ||
         (f->width==800u && (f->height==600u||f->height==601u))) ||
       f->stride!=((f->width*3u+15u)&~15u) ||
       (uint64_t)f->stride*f->height>f->length) return 0;
    /* The unused slot tail must retain the original fill pattern.
     * Aligned Normal-memory reads, in the same endian-independent order
     * as the byte path. Never read beyond the slot or across a row. */
    unsigned i=f->stride*f->height;
    if(!((uintptr_t)(src+i)&7u)) {
        const uint64_t fill=((uint64_t)C790_CAP_FILL<<32)|C790_CAP_FILL;
        for(;f->length-i>=8u;i+=8)
            if(c790_preview_le64(*(const volatile c790_preview_u64 *)(src+i))!=fill)
                return 0;
    }
    for(;i<f->length;++i)
        if(src[i]!=(uint8_t)(C790_CAP_FILL>>(8u*(i&3u)))) return 0;
    return 1;
}
static inline int c790_snapshot_copy(const volatile uint8_t *src,
    const struct c790_frame_report *f,uint8_t *dst,uint32_t *hash,unsigned full)
{
    if(!dst || !hash || !c790_snapshot_tail(src,f)) return 0;
    unsigned w=f->width/2u,h=(f->height+1u)/2u;
    uint32_t v=2166136261u;
    if(full) {
        /* Both qualified widths have no row padding. Copy full BGR888
         * into CPU-owned storage; do not copy the guard tail. */
        const unsigned bytes=f->stride*f->height;
        unsigned j=0;
        if(!(((uintptr_t)src|(uintptr_t)dst)&7u)) {
            for(;bytes-j>=8u;j+=8u) {
                uint64_t raw=*(const volatile c790_preview_u64 *)(src+j);
                *(c790_preview_u64 *)(dst+j)=raw;
                uint64_t word=c790_preview_le64(raw);
                for(unsigned k=0;k<8;++k) {
                    v=(v^(uint8_t)word)*16777619u;
                    word>>=8;
                }
            }
        }
        for(;j<bytes;++j) {
            uint8_t pixel=src[j];
            dst[j]=pixel;
            v=(v^pixel)*16777619u;
        }
        *hash=v;
        return 1;
    }
    for(unsigned y=0;y<h;++y) {
        const volatile uint8_t *row=src+2u*y*f->stride;
        unsigned x=0;
        if(!((uintptr_t)row&7u)) {
            for(;w-x>=4u;x+=4) {
                const volatile c790_preview_u64 *p=
                    (const volatile c790_preview_u64 *)(row+6u*x);
                uint64_t a=c790_preview_le64(p[0]);
                uint64_t b=c790_preview_le64(p[1]);
                uint64_t c=c790_preview_le64(p[2]);
                uint32_t pixels[4]={(uint32_t)a,
                    (uint32_t)((a>>48)|(b<<16)),(uint32_t)(b>>32),
                    (uint32_t)(c>>16)};
                for(unsigned n=0;n<4;++n)
                    for(unsigned k=0;k<3;++k) {
                        uint8_t pixel=(uint8_t)(pixels[n]>>(8u*k));
                        *dst++=pixel;
                        v=(v^pixel)*16777619u;
                    }
            }
        }
        for(;x<w;++x)
            for(unsigned k=0;k<3;++k) {
                uint8_t pixel=row[6u*x+k];
                *dst++=pixel;
                v=(v^pixel)*16777619u;
            }
    }
    *hash=v;
    return 1;
}
static inline int c790_sequence_copy(const volatile uint8_t *src,
    const struct c790_frame_report *f,uint8_t *dst,uint32_t *hash)
{
    return c790_snapshot_copy(src,f,dst,hash,0);
}
/* Validate the two final snapshots against stopped, immutable slots.
 * Caller must establish capture stop and the original restoration gates. */
static inline int c790_snapshot_verify_pair(const volatile uint8_t *slot0,
    const volatile uint8_t *slot1,const struct c790_frame_report *f,
    uint8_t *scratch,const uint32_t expected[2],unsigned full)
{
    uint32_t hash;
    return expected && c790_snapshot_copy(slot0,f,scratch,&hash,full) &&
        hash==expected[0] && c790_snapshot_copy(slot1,f,scratch,&hash,full) &&
        hash==expected[1];
}
static inline int c790_sequence_verify_pair(const volatile uint8_t *slot0,
    const volatile uint8_t *slot1,const struct c790_frame_report *f,
    uint8_t *scratch,const uint32_t expected[2])
{
    return c790_snapshot_verify_pair(slot0,slot1,f,scratch,expected,0);
}
#endif
