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
static inline uint32_t c790_preview_hash(const volatile uint8_t *p,
                                         uint32_t width,uint32_t height,uint32_t stride)
{
    uint32_t hash=2166136261u;
    for(uint32_t y=0;y<height;++y)
        for(uint32_t x=0;x<width;++x)
            hash=(hash^p[y*stride+x])*16777619u;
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
 * non-overlap, and must have stopped capture and restored PCIe. */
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
    for(uint32_t y=0;y<r->height;++y) {
        for(uint32_t x=0;x<r->width;++x) {
            uint16_t v=0;
            if(y>=r->y && y-r->y<h && x>=r->x && x-r->x<w) {
                uint32_t sy=(y-r->y)*sh/h;
                uint32_t sx=(x-r->x)*sw/w;
                v=c790_preview_bgr888_to_rgb565(src+sy*stride+3u*sx);
            }
            volatile uint8_t *p=dst+y*r->pitch+2u*x;
            p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);
            hash=(hash^(uint8_t)v)*16777619u;
            hash=(hash^(uint8_t)(v>>8))*16777619u;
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
