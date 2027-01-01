/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_clock.h"
int main(void)
{
    const uint32_t rate=709379;
    struct c790_clock_stats s={0};
    struct c790_clock_sample a={1,0xfffffff0u,rate},b={2,0x10,rate};
    assert(c790_clock_add(&s,a,b,rate));
    assert(s.sum==32 && s.min==32 && s.max==32 && s.count==1 && !s.zero);
    a=b;b.lo+=123;
    assert(c790_clock_add(&s,a,b,rate));
    assert(s.sum==155 && s.min==32 && s.max==123 && s.count==2);
    assert(c790_clock_add(&s,b,b,rate));
    assert(s.sum==155 && s.min==0 && s.max==123 && s.count==3 && s.zero==1);
    assert(!c790_clock_add(&s,b,a,rate)); /* backwards */
    b.rate++;assert(!c790_clock_add(&s,a,b,rate));b.rate--;
    b.hi++;assert(!c790_clock_add(&s,a,b,rate));b.hi--;
    b=a;b.lo+=rate*600u+1u;assert(!c790_clock_add(&s,a,b,rate));
    assert(!c790_clock_add(&s,a,a,0));
    assert(!c790_clock_add(&s,a,a,UINT32_MAX));
    s.sum=rate*600u-1u;b=a;b.lo+=2;
    assert(!c790_clock_add(&s,a,b,rate));
    assert(s.sum==rate*600u-1u && s.count==3);
    struct c790_clock_stats run={.count=1,.sum=100},
        copy={.count=119,.sum=20},convert={.count=119,.sum=30},
        paint={.count=119,.sum=40};
    assert(c790_clock_complete(&run,&copy,&convert,&paint,119));
    paint.sum=51;assert(!c790_clock_complete(&run,&copy,&convert,&paint,119));
    paint.sum=0;assert(!c790_clock_complete(&run,&copy,&convert,&paint,119));
    paint.sum=40;paint.count--;assert(!c790_clock_complete(&run,&copy,&convert,&paint,119));
    a=(struct c790_clock_sample){1,0xfffffff0u,rate};
    b=(struct c790_clock_sample){2,0x10,rate};
    assert(c790_clock_within_poll(a,b,rate));
    b=a;b.lo+=rate/5u-1u;b.hi+=b.lo<a.lo;
    assert(c790_clock_within_poll(a,b,rate));
    ++b.lo;assert(!c790_clock_within_poll(a,b,rate));
    assert(!c790_clock_within_poll(b,a,rate));
    b=a;b.rate++;assert(!c790_clock_within_poll(a,b,rate));
    a=(struct c790_clock_sample){1,0xfffffff0u,rate};
    b=a;b.lo+=rate*C790_SUSTAINED_SECONDS-1u;b.hi+=b.lo<a.lo;
    assert(c790_clock_within_sustained(a,b,rate));
    ++b.lo;assert(!c790_clock_within_sustained(a,b,rate));
    assert(!c790_clock_within_sustained(b,a,rate));
    b=a;b.rate++;assert(!c790_clock_within_sustained(a,b,rate));
    puts("CM5-U14F: cooperative 60 s deadline, clock wrap, deadline and drift passed");
    puts("CM5-U13I: 200 ms completion deadline, wrap, reversal and clock rate drift passed");
    puts("CM5-U13H: E-Clock delta, low-word wrap, min/max/zero, rate drift, reversal and bounded totals passed");
}
