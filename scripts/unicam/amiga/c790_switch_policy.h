/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Dry-run ONLY: explicit native request, foreground proof, expected input
 * family and bounded timing qualification. Does not grant DMA ownership. */
#ifndef C790_SWITCH_POLICY_H
#define C790_SWITCH_POLICY_H
#include "c790_settle.h"
#define C790_SWITCH_HOLD_MS 2500u
struct c790_switch_policy {
    struct c790_settle_candidate input;
    uint32_t since;
    unsigned native,ready;
};
/* Called even between bridge reads and before issuing RTG return.
 * A missing, unknown or RTG front cancels the request immediately. */
static inline void c790_switch_front(struct c790_switch_policy *p,
    int native,uint32_t now,uint32_t rate)
{
    if(!native || rate<1000u || rate>UINT32_MAX/600u ||
       (p->native && now<p->since)) {
        *p=(struct c790_switch_policy){0};
        return;
    }
    if(!p->native) {
        p->native=1;p->since=now;
    }
    if(p->input.count && (now<p->input.last || now-p->input.last>rate/2u)) {
        p->input.count=0;p->ready=0;
    }
}
/* The owned PAL test screen is mapped to the user's configured 720x576/577
 * Indivision family. An otherwise stable 800x600/601 input cannot satisfy
 * this test. Never use a screen's logical dimensions to select CSI stride. */
static inline unsigned c790_switch_sample(struct c790_switch_policy *p,
    const struct c790_link_sample *l,int stable,uint32_t now,uint32_t rate)
{
    if(!stable) {
        c790_switch_front(p,0,now,rate);
        return 0;
    }
    if(!p->native || now<p->since || rate<1000u || rate>UINT32_MAX/600u) {
        c790_switch_front(p,0,now,rate);
        return 0;
    }
    int supported=c790_settle_update(&p->input,l,l->width==720u,now,rate);
    p->ready=supported &&
        (uint64_t)(now-p->since)*1000u >= (uint64_t)rate*C790_SWITCH_HOLD_MS;
    return p->ready;
}
#endif
