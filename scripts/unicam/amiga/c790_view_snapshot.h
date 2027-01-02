/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Stopped DMA slot -> independent packed RGB888 CPU snapshot.
 */
#ifndef C790_VIEW_SNAPSHOT_H
#define C790_VIEW_SNAPSHOT_H
#include <stddef.h>
#include <stdint.h>
#include "c790_frame_report.h"
#include "c790_link_sample.h"
#include "c790_clock.h"
#include "c790_hvs_owner.h"

static inline size_t c790_view_size(unsigned w,unsigned h)
{
    if(!((w==800 && (h==600 || h==601)) ||
         (w==720 && (h==576 || h==577)))) return 0;
    return (size_t)w*h*3u;
}

/* Private snapshot only, validated separately before conversion.
 * Reject aliasing of the entire source slot and packed destination. */
static inline int c790_view_convert_bgr(uint8_t *rgb,size_t capacity,
    const uint8_t *raw,size_t length,unsigned w,unsigned h)
{
    const size_t size=c790_view_size(w,h);
    const uintptr_t d=(uintptr_t)rgb,s=(uintptr_t)raw;
    if(!rgb || !raw || !size || capacity<size || length!=C790_FRAME_SLOT_LEN ||
       (d>=s?d-s<length:s-d<size)) return 0;
    const unsigned stride=(w*3u+15u)&~15u;
    if((size_t)stride*h>length) return 0;
    for(unsigned y=0;y<h;++y) {
        const uint8_t *p=raw+(size_t)y*stride;
        uint8_t *q=rgb+(size_t)y*w*3u;
        for(unsigned x=0;x<w;++x,p+=3,q+=3) {
            q[0]=p[2];q[1]=p[1];q[2]=p[0];
        }
    }
    return 1;
}
/* A painter must accept the full private image, not just return success
 * after a clipped or incomplete update. The caller owns the RGB buffer. */
static inline int c790_view_paint_checked(const uint8_t *rgb,size_t capacity,
    unsigned w,unsigned h,int (*paint)(const uint8_t *,uint32_t *),uint32_t *plotted)
{
    const size_t size=c790_view_size(w,h);
    if(!rgb || !size || capacity<size || !paint || !plotted) return 0;
    *plotted=0;
    return paint(rgb,plotted) && *plotted==w*h;
}
/* Independent stopped verification of the private conversion. */
static inline int c790_view_rgb_matches(const uint8_t *rgb,size_t capacity,
    const uint8_t *raw,size_t length,unsigned w,unsigned h)
{
    const size_t size=c790_view_size(w,h);
    const unsigned stride=(w*3u+15u)&~15u;
    if(!rgb || !raw || !size || capacity<size || length!=C790_FRAME_SLOT_LEN ||
       (size_t)stride*h>length) return 0;
    for(size_t i=0;i<size;++i) {
        const size_t x=i%(w*3u);
        if(rgb[i]!=raw[(i/(w*3u))*stride+x/3u*3u+2u-x%3u]) return 0;
    }
    return 1;
}

/* Hash every byte read, including the unused tail. RGB is a separate
 * allocation, never the DMA destination. Caller must discard it on failure.
 * No live DMA is permitted while reading. No writes to the source. */
static inline int c790_view_copy(uint8_t *rgb,size_t capacity,
    const volatile uint8_t *slot,size_t length,unsigned w,unsigned h,
    uint32_t expected)
{
    const size_t size=c790_view_size(w,h);
    if(!rgb || !slot || !size || capacity<size ||
       length!=C790_FRAME_SLOT_LEN || size>length) return 0;
    const unsigned stride=(w*3u+15u)&~15u;
    if((size_t)stride*h>length) return 0;
    uint32_t hash=2166136261u;
    for(size_t i=0;i<length;++i) {
        uint8_t v=slot[i];
        hash=(hash^v)*16777619u;
        if(i<(size_t)stride*h) {
            unsigned x=i%stride;
            if(x<w*3u) {
                size_t dest=(i/stride)*w*3u+(x/3u)*3u+2u-x%3u;
                rgb[dest]=v;
            }
        }
    }
    return hash==expected;
}
/* Inspect a private full-slot snapshot, not live DMA memory. Changed
 * rows are a presence check, not proof every pixel was newly written. */
struct c790_view_check { unsigned rows,tail; uint32_t hash; };
static inline int c790_view_check_full(const uint8_t *raw,size_t length,
    unsigned w,unsigned h,uint32_t fill,struct c790_view_check *out)
{
    if(!out) return 0;
    *out=(struct c790_view_check){.hash=2166136261u};
    if(!raw || !c790_view_size(w,h) || length!=C790_FRAME_SLOT_LEN) return 0;
    const unsigned stride=(w*3u+15u)&~15u;
    const size_t active=(size_t)stride*h;
    if(active>length) return 0;
    unsigned row=0;
    for(size_t i=0;i<length;++i) {
        const unsigned changed=raw[i]!=(uint8_t)(fill>>((i&3u)*8u));
        out->hash=(out->hash^raw[i])*16777619u;
        if(i<active) {
            row|=changed;
            if((i+1u)%stride==0) {out->rows+=row;row=0;}
        } else out->tail+=changed;
    }
    return out->rows==h && !out->tail;
}
/* Copy an exclusively completed DMA slot with aligned longword reads.
 * Both load and store use native byte order, so the byte stream is
 * unchanged on either big- or little-endian hosts. GCC may_alias allows
 * viewing the existing byte storage as words without aliasing UB.
 * No 64-bit/burst MMIO assumption and no access outside the slot. */
typedef uint32_t c790_copy_word __attribute__((__may_alias__));
static inline int c790_view_copy_words(uint8_t *raw,size_t capacity,
    const volatile uint8_t *slot,size_t length)
{
    const uintptr_t d=(uintptr_t)raw,s=(uintptr_t)slot;
    if(!raw || !slot || ((d|s)&3u) || length!=C790_FRAME_SLOT_LEN ||
       capacity<length || (length&3u) ||
       (d>=s?d-s:s-d)<length) return 0;
    c790_copy_word *dst=(c790_copy_word *)raw;
    const volatile c790_copy_word *src=(const volatile c790_copy_word *)slot;
    for(size_t i=0;i<length/4u;++i) dst[i]=src[i];
    return 1;
}
/* Fast presence and tail check on a private aligned copy only.
 * A row passes if any word differs from the original fill. This is
 * not a freshness proof or hash; the final two copies are compared
 * byte-for-byte to the stopped DMA slots separately. */
static inline int c790_view_check_words(const uint8_t *raw,size_t length,
    unsigned w,unsigned h,uint32_t fill)
{
    if(!raw || ((uintptr_t)raw&3u) || length!=C790_FRAME_SLOT_LEN ||
       !c790_view_size(w,h)) return 0;
    const unsigned stride=((w*3u+15u)&~15u)/4u;
    const size_t active=(size_t)stride*h;
    if(active>length/4u) return 0;
    uint32_t native;
    for(unsigned b=0;b<4;++b) ((uint8_t *)&native)[b]=(uint8_t)(fill>>(8u*b));
    const c790_copy_word *words=(const c790_copy_word *)raw;
    for(unsigned y=0;y<h;++y) {
        unsigned x=0;
        while(x<stride && words[(size_t)y*stride+x]==native) ++x;
        if(x==stride) return 0;
    }
    for(size_t i=active;i<length/4u;++i) if(words[i]!=native) return 0;
    return 1;
}
/* Long preview uses two private CPU slots, indexed by the completed
 * DMA slot. Short diagnostics retain each full frame independently. */
static inline int c790_view_slot_index(unsigned frame,unsigned slot,
    unsigned count,int rolling,unsigned *index)
{
    if(!index || (count!=8u && count!=120u && count!=C790_LIVE_SUSTAINED_FRAMES) || frame<2 ||
       frame>count || slot!=((frame-1u)&1u) || ((count!=8u)!=!!rolling))
        return 0;
    *index=rolling?slot:frame-2u;
    return 1;
}
/* Convert and validate the private copy in one pass. Each active row
 * must differ from the fill pattern, and the unused tail must not.
 * Like c790_view_check_full, this is presence, not pixel freshness. */
static inline int c790_view_prepare(uint8_t *rgb,size_t capacity,
    const uint8_t *raw,size_t length,unsigned w,unsigned h,uint32_t fill,
    struct c790_view_check *out)
{
    if(!out) return 0;
    *out=(struct c790_view_check){.hash=2166136261u};
    const size_t size=c790_view_size(w,h);
    if(!rgb || !raw || !size || capacity<size || length!=C790_FRAME_SLOT_LEN)
        return 0;
    const unsigned stride=(w*3u+15u)&~15u;
    const size_t active=(size_t)stride*h;
    if(active>length) return 0;
    uint32_t hash=2166136261u;
    size_t i=0,dest=0;
    for(unsigned y=0;y<h;++y) {
        unsigned changed=0;
        for(unsigned x=0;x<w;++x) {
            uint8_t b=raw[i],g=raw[i+1],r=raw[i+2];
            changed|=b!=(uint8_t)(fill>>((i&3u)*8u));
            changed|=g!=(uint8_t)(fill>>(((i+1u)&3u)*8u));
            changed|=r!=(uint8_t)(fill>>(((i+2u)&3u)*8u));
            hash=(hash^b)*16777619u;hash=(hash^g)*16777619u;hash=(hash^r)*16777619u;
            rgb[dest++]=r;rgb[dest++]=g;rgb[dest++]=b;
            i+=3;
        }
        for(unsigned x=w*3u;x<stride;++x,++i) {
            uint8_t v=raw[i];
            changed|=v!=(uint8_t)(fill>>((i&3u)*8u));
            hash=(hash^v)*16777619u;
        }
        out->rows+=!!changed;
    }
    for(;i<length;++i) {
        uint8_t v=raw[i];
        out->tail+=v!=(uint8_t)(fill>>((i&3u)*8u));
        hash=(hash^v)*16777619u;
    }
    out->hash=hash;
    return out->rows==h && !out->tail;
}
/* One preview session per probe process. Open without activation for
 * the bounded between-descriptor drawing experiment. */
struct c790_present_io;
struct c790_present_image;
struct c790_present_watch;
int c790_screen_overlap(const struct c790_present_io *,
    const struct c790_present_image *,unsigned *,
    int (*)(void *,struct c790_present_watch *),void *);
int c790_screen_present(const struct c790_present_io *io,
    const struct c790_present_image *im,unsigned *safe);
int c790_screen_flip(const struct c790_present_io *io,
    const struct c790_present_image *im,unsigned *safe);
int c790_screen_capture(const struct c790_present_io *io,
    int (*capture)(void *),void *context);
int c790_screen_test(void);
int c790_screen_watch(void);
int c790_screen_watch_link(c790_link_sample_fn link);
int c790_screen_settle(c790_link_sample_fn link,struct c790_clock_sample (*clock)(void));
int c790_screen_policy(c790_link_sample_fn link,struct c790_clock_sample (*clock)(void));
int c790_screen_follow(c790_link_sample_fn link,struct c790_clock_sample (*clock)(void),
                      c790_hvs_sample_fn hvs);
int c790_screen_owner(c790_link_sample_fn link,struct c790_clock_sample (*clock)(void),
                      c790_hvs_sample_fn hvs);
int c790_view_open(unsigned w,unsigned h,int background);
int c790_view_update(const uint8_t *rgb,uint32_t *plotted);
int c790_view_finish(const uint8_t *rgb);
void c790_view_close(void);
int c790_view_present(const uint8_t *rgb,unsigned w,unsigned h);
#endif
