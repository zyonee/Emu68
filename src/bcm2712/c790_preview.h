/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only CPU presentation of a stopped, validated BGR888 memory capture.
 */
#ifndef C790_PREVIEW_H
#define C790_PREVIEW_H
#include <stdint.h>
#include "../../scripts/unicam/amiga/c790_frame_report.h"

enum { C790_PREVIEW_PASS, C790_PREVIEW_NOT_READY, C790_PREVIEW_LAYOUT,
       C790_PREVIEW_SOURCE, C790_PREVIEW_READBACK };
struct c790_preview_report {
    uint32_t version,result,src_hash,dst_hash,width,height,pitch,bytes;
    uint32_t x,y,draw_w,draw_h;
};
/* Aligned Normal-memory accesses only. The splash and capture aliases
 * are Normal Non-Cacheable, not device registers. Keep byte order exact
 * on both the big-endian target and little-endian host. */
typedef uint64_t c790_preview_u64 __attribute__((__may_alias__));
typedef uint16_t c790_preview_u16 __attribute__((__may_alias__));
static inline uint64_t c790_preview_le64(uint64_t v)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return __builtin_bswap64(v);
#else
    return v;
#endif
}
static inline uint16_t c790_preview_le16(uint16_t v)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return __builtin_bswap16(v);
#else
    return v;
#endif
}
static inline uint32_t c790_preview_hash_byte(uint32_t hash,uint8_t v)
{
    return (hash^v)*16777619u;
}
static inline uint32_t c790_preview_hash(const volatile uint8_t *p,
                                         uint32_t width,uint32_t height,uint32_t stride)
{
    uint32_t hash=2166136261u;
    for(uint32_t y=0;y<height;++y) {
        const volatile uint8_t *row=p+y*stride;
        uint32_t x=0;
        /* Never widen an unaligned access or cross the visible row. */
        while(x<width && ((uintptr_t)(row+x)&7u))
            hash=c790_preview_hash_byte(hash,row[x++]);
        for(;width-x>=8u;x+=8u) {
            uint64_t v=c790_preview_le64(*(const volatile c790_preview_u64 *)(row+x));
            for(unsigned b=0;b<8;++b) {
                hash=c790_preview_hash_byte(hash,(uint8_t)v);
                v>>=8;
            }
        }
        for(;x<width;++x) hash=c790_preview_hash_byte(hash,row[x]);
    }
    return hash;
}
static inline uint16_t c790_preview_bgr888_to_rgb565(const volatile uint8_t *p)
{
    /* C790 RGB888 wire format is stored B,G,R in the tested CSI DMA path. */
    return (uint16_t)(((uint16_t)(p[2]>>3)<<11) |
                      ((uint16_t)(p[1]>>2)<<5) | (p[0]>>3));
}
/* Validate all bounds before reading source or touching destination.
 * The caller separately verifies the mailbox allocation and physical
 * non-overlap. For a live boot snapshot the caller must block BME
 * and establish CPU ownership of a completed slot before copying it;
 * otherwise capture must be stopped and PCIe restored. */
static inline int c790_preview_blit_pixels(const volatile uint8_t *src,
    uint32_t sw,uint32_t sh,uint32_t stride,uint32_t length,uint32_t expected,
    volatile uint8_t *dst,
    struct c790_preview_report *r)
{
    r->result=C790_PREVIEW_LAYOUT;
    if(!src || !dst || !sw || sw>800u || !sh || sh>601u || stride<3u*sw ||
       r->width<320u || r->width>1920u || r->height<240u || r->height>1080u ||
       r->pitch<2u*r->width || r->pitch>8192u || (r->pitch&1u) ||
       (uint64_t)r->pitch*r->height>r->bytes ||
       (uint64_t)stride*sh>length) return 0;
    uintptr_t s=(uintptr_t)src,d=(uintptr_t)dst;
    if(s>UINTPTR_MAX-length || d>UINTPTR_MAX-r->bytes ||
       (s<d+r->bytes && d<s+length)) return 0;
    r->result=C790_PREVIEW_SOURCE;
    r->src_hash=c790_preview_hash(src,length,1,length);
    if(r->src_hash!=expected) return 0;
    uint32_t w=r->width,h=r->height;
    if(w*sh>h*sw) w=h*sw/sh;
    else h=w*sh/sw;
    r->draw_w=w;r->draw_h=h;
    r->x=(r->width-w)/2u;r->y=(r->height-h)/2u;
    uint32_t hash=2166136261u;
    uint16_t row[1920];
    uint16_t converted[800];
    uint32_t last_sy=UINT32_MAX;
    unsigned row_kind=0; /* 0 uninitialized; 1 black; 2 image */
    for(uint32_t y=0;y<r->height;++y) {
        if(y>=r->y && y-r->y<h) {
            const uint32_t sy=(y-r->y)*sh/h;
            if(row_kind!=2u || sy!=last_sy) {
                const volatile uint8_t *srow=src+sy*stride;
                for(uint32_t sx=0;sx<sw;++sx)
                    converted[sx]=c790_preview_bgr888_to_rgb565(srow+3u*sx);
                for(uint32_t x=0;x<r->x;++x) row[x]=0;
                /* Exact nearest-neighbour mapping, computed once per
                 * source row; avoid per-output-pixel division. */
                uint32_t sx=0,rem=0;
                for(uint32_t x=0;x<w;++x) {
                    row[r->x+x]=converted[sx];
                    rem+=sw;
                    while(rem>=w) {rem-=w;++sx;}
                }
                for(uint32_t x=r->x+w;x<r->width;++x) row[x]=0;
                last_sy=sy;row_kind=2;
            }
        } else if(row_kind!=1u) {
            for(uint32_t x=0;x<r->width;++x) row[x]=0;
            row_kind=1;
        }
        volatile uint8_t *drow=dst+y*r->pitch;
        uint32_t x=0;
        /* Hash logical little-endian pixel bytes even on the BE CPU.
         * Use naturally aligned 64-bit stores when available, otherwise
         * exact 16-bit or byte stores. Never touch pitch padding. */
        for(;x<r->width;) {
            volatile uint8_t *d=drow+2u*x;
            if(!((uintptr_t)d&7u) && r->width-x>=4u) {
                uint64_t v=(uint64_t)row[x] | ((uint64_t)row[x+1]<<16) |
                    ((uint64_t)row[x+2]<<32) | ((uint64_t)row[x+3]<<48);
                *(volatile c790_preview_u64 *)d=c790_preview_le64(v);
                for(unsigned b=0;b<8;++b) {
                    hash=c790_preview_hash_byte(hash,(uint8_t)v);
                    v>>=8;
                }
                x+=4u;
            } else {
                uint16_t v=row[x++];
                if(!((uintptr_t)d&1u))
                    *(volatile c790_preview_u16 *)d=c790_preview_le16(v);
                else {d[0]=(uint8_t)v;d[1]=(uint8_t)(v>>8);}
                hash=c790_preview_hash_byte(hash,(uint8_t)v);
                hash=c790_preview_hash_byte(hash,(uint8_t)(v>>8));
            }
        }
    }
    r->dst_hash=hash;
    r->result=C790_PREVIEW_READBACK;
    return 1;
}
static inline int c790_preview_blit(const volatile uint8_t *src,
    const struct c790_frame_report *f,volatile uint8_t *dst,
    struct c790_preview_report *r)
{
    r->result=C790_PREVIEW_LAYOUT;
    if(!f || !c790_frame_export_ok(f)) return 0;
    return c790_preview_blit_pixels(src,f->width,f->height,f->stride,
                                    f->length,f->hash,dst,r);
}
static inline int c790_preview_verify(const volatile uint8_t *dst,
                                       struct c790_preview_report *r)
{
    if(r->result!=C790_PREVIEW_READBACK ||
       c790_preview_hash(dst,2u*r->width,r->height,r->pitch)!=r->dst_hash)
        return 0;
    r->result=C790_PREVIEW_PASS;
    return 1;
}
#endif
