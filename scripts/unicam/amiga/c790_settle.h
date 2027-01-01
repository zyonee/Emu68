/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Diagnostic qualification only. No authorization to enable video or DMA. */
#ifndef C790_SETTLE_H
#define C790_SETTLE_H
#include "c790_link_sample.h"
#include "c790_clock.h"
#define C790_SETTLE_SECONDS 40u
#define C790_SETTLE_RETURN_SECONDS 5u
#define C790_SETTLE_POLL_CAP 1500u
#define C790_SETTLE_SAMPLE_CAP 400u
struct c790_settle_candidate {
    struct c790_link_sample anchor;
    uint32_t first,last;
    unsigned count;
};
static inline int c790_settle_delta(struct c790_clock_sample a,
    struct c790_clock_sample b,uint32_t rate,uint32_t *ticks)
{
    struct c790_clock_stats d={0};
    if(!c790_clock_add(&d,a,b,rate)) return 0;
    *ticks=d.sum;
    return 1;
}
static inline int c790_settle_near(uint32_t a,uint32_t b,uint32_t tolerance)
{
    return (a>=b?a-b:b-a)<=tolerance;
}
/* Only the two previously captured geometries, expected progressive
 * timings and plausible refresh intervals enter the candidate tracker.
 * No general-purpose mode validation or HDMI lock guarantee is implied. */
static inline int c790_settle_supported(const struct c790_link_sample *l)
{
    if(!c790_link_locked(l) || l->vi!=0) return 0;
    return (l->width==720 && (l->height==576 || l->height==577) &&
            l->interval>=190 && l->interval<=210 &&
            l->htotal>=900 && l->htotal<=950 &&
            l->vraw>=1152 && l->vraw<=1250) ||
           (l->width==800 && (l->height==600 || l->height==601) &&
            l->interval>=160 && l->interval<=175 &&
            l->htotal>=1030 && l->htotal<=1080 &&
            l->vraw>=1200 && l->vraw<=1300);
}
static inline int c790_settle_consistent(const struct c790_link_sample *a,
    const struct c790_link_sample *b)
{
    return a->width==b->width && a->height==b->height && a->vi==b->vi &&
           c790_settle_near(a->interval,b->interval,2) &&
           c790_settle_near(a->htotal,b->htotal,2) &&
           c790_settle_near(a->vraw,b->vraw,4);
}
/* Start over on loss, unsupported timing, changing screen, sampling gaps
 * or drift relative to the original anchor (not the previous sample).
 * Require four observations and at least 300 ms of measured history. */
static inline int c790_settle_update(struct c790_settle_candidate *c,
    const struct c790_link_sample *l,int stable,uint32_t now,uint32_t rate)
{
    if(!stable || rate<1000u || rate>UINT32_MAX/600u || !c790_settle_supported(l)) {
        c->count=0;return 0;
    }
    if(!c->count || now<c->last || now-c->last>rate/2u ||
       !c790_settle_consistent(&c->anchor,l)) {
        c->anchor=*l;c->first=now;c->count=0;
    }
    c->last=now;++c->count;
    return c->count>=4u && now-c->first>=(rate*3u)/10u;
}
#endif
