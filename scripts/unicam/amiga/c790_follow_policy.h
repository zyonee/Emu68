/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Passive evidence tracker: no capture or display authorization.
 * A fresh Workbench baseline is consumed by one other-screen excursion.
 */
#ifndef C790_FOLLOW_POLICY_H
#define C790_FOLLOW_POLICY_H
#include "c790_switch_policy.h"
#include "c790_hvs_owner.h"
enum c790_follow_front { C790_FOLLOW_NONE, C790_FOLLOW_WB, C790_FOLLOW_OTHER };
struct c790_follow_policy {
    struct c790_switch_policy native;
    struct c790_settle_candidate baseline;
    unsigned front,armed,epoch;
};
static inline void c790_follow_observe(struct c790_follow_policy *p,
    unsigned front,unsigned owner,int changed,uint32_t now,uint32_t rate)
{
    if(rate<1000u || rate>UINT32_MAX/600u || front>C790_FOLLOW_OTHER) {
        *p=(struct c790_follow_policy){0};return;
    }
    /* A long gap cannot carry old baseline evidence into a new epoch. */
    if(p->baseline.count && (now<p->baseline.last || now-p->baseline.last>rate/2u)) {
        p->baseline.count=0;p->armed=0;
    }
    if(front!=p->front || changed) {
        p->epoch=front==C790_FOLLOW_OTHER && p->front==C790_FOLLOW_WB && p->armed;
        p->front=front;p->baseline.count=0;p->armed=0;
        c790_switch_front(&p->native,0,now,rate);
    }
    if(front!=C790_FOLLOW_WB || owner!=C790_HVS_RTG) {
        p->baseline.count=0;p->armed=0;
    }
    if(front!=C790_FOLLOW_OTHER) p->epoch=0;
    c790_switch_front(&p->native,front==C790_FOLLOW_OTHER &&
                      p->epoch && owner==C790_HVS_BLANK,now,rate);
}
static inline void c790_follow_sample(struct c790_follow_policy *p,
    const struct c790_link_sample *l,unsigned owner,int stable,uint32_t now,uint32_t rate)
{
    if(p->front==C790_FOLLOW_WB) {
        p->armed=c790_settle_update(&p->baseline,l,stable &&
            owner==C790_HVS_RTG && l->width==800u,now,rate);
    }
    c790_switch_sample(&p->native,l,stable && owner==C790_HVS_BLANK,now,rate);
}
#endif
