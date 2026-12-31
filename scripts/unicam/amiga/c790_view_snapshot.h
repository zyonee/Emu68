/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Stopped DMA slot -> independent packed RGB888 CPU snapshot.
 */
#ifndef C790_VIEW_SNAPSHOT_H
#define C790_VIEW_SNAPSHOT_H
#include <stddef.h>
#include <stdint.h>
#include "c790_frame_report.h"

static inline size_t c790_view_size(unsigned w,unsigned h)
{
    if(!((w==800 && (h==600 || h==601)) ||
         (w==720 && (h==576 || h==577)))) return 0;
    return (size_t)w*h*3u;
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
int c790_view_present(const uint8_t *rgb,unsigned w,unsigned h);
#endif
