/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Read-only bridge register observations, bracketed by link status. */
#ifndef C790_LINK_SAMPLE_H
#define C790_LINK_SAMPLE_H
#include <stdint.h>
struct c790_link_sample {
    uint32_t first,last,vi,width,height,interval,htotal,vraw;
};
typedef int (*c790_link_value_fn)(uint16_t,unsigned,uint32_t *);
typedef int (*c790_link_sample_fn)(struct c790_link_sample *);
static inline int c790_link_read(c790_link_value_fn read,struct c790_link_sample *s)
{
    *s=(struct c790_link_sample){0};
    if(!read(0x8520,1,&s->first) || !read(0x8522,1,&s->vi) ||
       !read(0x8582,2,&s->width) || !read(0x8588,2,&s->height) ||
       !read(0x85a1,2,&s->interval) || !read(0x858a,2,&s->htotal) ||
       !read(0x858c,2,&s->vraw) || !read(0x8520,1,&s->last)) return 0;
    s->width&=0x1fff;s->height&=0x1fff;s->interval&=0x3ff;
    s->htotal&=0x1fff;s->vraw&=0x3fff;
    return 1;
}
static inline int c790_link_locked(const struct c790_link_sample *s)
{
    return (s->first&0x87u)==0x87u && (s->last&0x87u)==0x87u &&
           s->width && s->height && s->interval;
}
#endif
