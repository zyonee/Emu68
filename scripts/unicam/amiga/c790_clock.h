/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Portable arithmetic for bounded E-Clock measurements.
 */
#ifndef C790_CLOCK_H
#define C790_CLOCK_H
#include <stdint.h>
struct c790_clock_sample { uint32_t hi,lo,rate; };
struct c790_clock_stats { uint32_t sum,min,max,count,zero; };
static inline int c790_clock_add(struct c790_clock_stats *s,
    struct c790_clock_sample a,struct c790_clock_sample b,uint32_t rate)
{
    if(!s || !rate || rate>UINT32_MAX/600u || a.rate!=rate || b.rate!=rate)
        return 0;
    uint32_t lo=b.lo-a.lo, hi=b.hi-a.hi-(b.lo<a.lo);
    const uint32_t max=rate*600u;
    if(hi || lo>max || s->sum>max-lo || s->count==UINT32_MAX) return 0;
    if(!s->count || lo<s->min) s->min=lo;
    if(lo>s->max) s->max=lo;
    s->sum+=lo; ++s->count;s->zero+=lo==0;
    return 1;
}
/* Completion deadline, checked before and after each short sleep
 * and again on ACK. A malformed or regressing clock is a failure. */
static inline int c790_clock_within_poll(struct c790_clock_sample a,
    struct c790_clock_sample b,uint32_t rate)
{
    struct c790_clock_stats delta={0};
    return c790_clock_add(&delta,a,b,rate) && rate>=5u && delta.sum<rate/5u;
}
/* Additional whole-run guard for the explicit endurance experiment.
 * This is a cooperative deadline, not a watchdog for blocked library calls. */
#define C790_SUSTAINED_SECONDS 60u
static inline int c790_clock_within_sustained(struct c790_clock_sample a,
    struct c790_clock_sample b,uint32_t rate)
{
    struct c790_clock_stats delta={0};
    return c790_clock_add(&delta,a,b,rate) && delta.sum<rate*C790_SUSTAINED_SECONDS;
}
/* Serialized CPU phases are subsets of the total measured interval.
 * Reject a stuck timer, missing measurements or inconsistent totals. */
static inline int c790_clock_complete(const struct c790_clock_stats *run,
    const struct c790_clock_stats *copy,const struct c790_clock_stats *convert,
    const struct c790_clock_stats *paint,unsigned count)
{
    if(run->count!=1 || !run->sum || !count ||
       copy->count!=count || convert->count!=count || paint->count!=count ||
       !copy->sum || !convert->sum || !paint->sum) return 0;
    uint32_t remaining=run->sum;
    if(copy->sum>remaining) return 0;
    remaining-=copy->sum;
    if(convert->sum>remaining) return 0;
    return paint->sum<=remaining-convert->sum;
}
#endif
