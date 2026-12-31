/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only presentation of CPU-owned copies of complete frames.
 */
#ifndef C790_LIVE_PREVIEW_H
#define C790_LIVE_PREVIEW_H
#include "c790_sequence.h"
enum { C790_LIVE_PASS, C790_LIVE_NOT_READY, C790_LIVE_LAYOUT,
       C790_LIVE_ALLOC, C790_LIVE_CAPTURE, C790_LIVE_DRAW,
       C790_LIVE_FINAL_VERIFY };
struct c790_live_report {
    uint32_t version,result,attempted,shown,width,height,transitions;
    uint32_t max_copy_us,max_draw_us,max_total_us,last_source,last_dest;
    uint32_t verify_us,screen_width,screen_height;
};
/* This helper never accesses the DMA slot: source is the CPU-owned
 * snapshot (full or decimated), copied with BME disabled. During presentation
 * the next DMA may be in flight inside the exact narrowed aperture. */
static inline int c790_live_draw(const uint8_t *sample,
    unsigned width,unsigned height,uint32_t hash,
    volatile uint8_t *dst,struct c790_preview_report *p)
{
    if(!((width==360u && (height==288u||height==289u)) ||
         (width==400u && (height==300u||height==301u)) ||
         (width==720u && (height==576u||height==577u)) ||
         (width==800u && (height==600u||height==601u)))) return 0;
    return c790_preview_blit_pixels(sample,width,height,width*3u,
                                    width*height*3u,hash,dst,p);
}
#endif
