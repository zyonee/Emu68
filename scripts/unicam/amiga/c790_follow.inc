/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Observe a separate application's screen, never change screen order or
 * dereference an unowned screen outside LockIBase. Hypothetical output only. */
#include "c790_follow_policy.h"
#define FOLLOW_RECORDS 400u
#define FOLLOW_SECONDS 40u
#define FOLLOW_POLLS 1500u
struct follow_record {
    struct watch_sample screen;
    struct c790_link_sample link;
    struct c790_hvs_sample before,after;
    uint32_t start,end;
    unsigned poll,stable,armed,epoch,ready;
};
struct follow_stats {
    struct c790_follow_policy policy;
    struct c790_clock_sample zero,last;
    uint32_t now,rate,first_ready,max_read,return_since,rtg_revoke_at;
    unsigned polls,used,on,off,other,returned,return_ready,rtg_revoke,moved,unlocked,unknown;
};
static int follow_time(struct follow_stats *s,settle_clock_fn clock,int advance)
{
    struct c790_clock_sample t=clock();
    uint32_t step;
    if(!c790_settle_delta(s->last,t,s->rate,&step) || (advance&&!step) ||
       !c790_settle_delta(s->zero,t,s->rate,&s->now)) return 0;
    s->last=t;
    return 1;
}
static void follow_edge(struct follow_stats *s,unsigned prior)
{
    if(prior!=s->policy.native.ready) {
        if(s->policy.native.ready) {
            if(!s->on) s->first_ready=s->now;
            ++s->on;s->rtg_revoke=0;
        } else ++s->off;
    }
}
static unsigned follow_front_kind(struct watch_sample v)
{
    return v.kind==WATCH_WB?C790_FOLLOW_WB:
           v.kind==WATCH_OTHER?C790_FOLLOW_OTHER:C790_FOLLOW_NONE;
}
static unsigned follow_run(struct Screen *wb,struct follow_stats *s,
    struct follow_record *records,c790_link_sample_fn link,settle_clock_fn clock,
    c790_hvs_sample_fn hvs)
{
    struct watch_sample last={0};
    unsigned last_owner=C790_HVS_UNKNOWN,last_poll=0;
    s->zero=s->last=clock();s->rate=s->zero.rate;
    if(s->rate<1000u || s->rate>UINT32_MAX/600u) return 8;
    while(s->polls<FOLLOW_POLLS && s->now<s->rate*FOLLOW_SECONDS) {
        if(!follow_time(s,clock,0)) return 8;
        if(s->now>=s->rate*FOLLOW_SECONDS) break;
        ++s->polls;
        struct watch_sample v=watch_read(wb);
        struct c790_hvs_sample owner=hvs();
        const int change=!watch_same(v,last);
        const unsigned prior=s->policy.native.ready;
        c790_follow_observe(&s->policy,follow_front_kind(v),owner.owner,change,s->now,s->rate);
        follow_edge(s,prior);
        if(owner.owner==C790_HVS_UNKNOWN) ++s->unknown;
        if(v.kind==WATCH_OTHER) s->other=1;
        if(prior && !s->policy.native.ready) {
            s->rtg_revoke=v.kind==WATCH_OTHER && owner.owner==C790_HVS_RTG;
            s->rtg_revoke_at=s->now;
        }
        if(s->other && v.kind==WATCH_WB) {
            if(!s->returned) {
                s->returned=1;s->return_since=s->now;
                s->return_ready=prior || (s->rtg_revoke &&
                    s->now-s->rtg_revoke_at<=s->rate/2u);
            }
        } else {
            s->returned=0;s->return_ready=0;
        }
        if(change || owner.owner!=last_owner || !s->used || s->polls-last_poll>=5u) {
            if(s->used>=FOLLOW_RECORDS) return 6;
            struct follow_record *r=&records[s->used++];
            r->screen=v;r->poll=s->polls;r->start=r->end=s->now;r->before=owner;
            last_poll=s->polls;
            if(v.kind) {
                if(!link(&r->link)) return 7;
                r->after=hvs();
                const int same=watch_same(v,watch_read(wb));
                if(!follow_time(s,clock,0)) return 8;
                r->end=s->now;
                if(r->end-r->start>s->max_read) s->max_read=r->end-r->start;
                if(!same) ++s->moved;
                if(!c790_link_locked(&r->link)) ++s->unlocked;
                r->stable=same && owner.owner!=C790_HVS_UNKNOWN &&
                    owner.owner==r->after.owner && owner.version==r->after.version &&
                    owner.head==r->after.head && r->end-r->start<=s->rate/2u;
                const unsigned old=s->policy.native.ready;
                if(!same) {
                    /* A bracket change destroys the old epoch. No pointer
                     * identity or ownership can be inferred for the new front. */
                    s->policy=(struct c790_follow_policy){0};
                } else {
                    if(!r->stable)
                        c790_follow_observe(&s->policy,follow_front_kind(v),
                            C790_HVS_UNKNOWN,0,s->now,s->rate);
                    c790_follow_sample(&s->policy,&r->link,owner.owner,r->stable,s->now,s->rate);
                }
                follow_edge(s,old);
            }
            r->armed=s->policy.armed;r->epoch=s->policy.epoch;r->ready=s->policy.native.ready;
        }
        last=v;last_owner=owner.owner;
        if(s->now>=s->rate*FOLLOW_SECONDS) break;
        if(s->returned && s->policy.armed &&
           s->now-s->return_since>=s->rate*3u)
            return s->on==1 && s->off==1 && s->return_ready?0:9;
        Delay(1);
        if(!follow_time(s,clock,1)) return 8;
    }
    return 5;
}
int c790_screen_follow(c790_link_sample_fn link,settle_clock_fn clock,c790_hvs_sample_fn hvs)
{
    struct Screen *wb=NULL;
    struct follow_record *records=NULL;
    struct follow_stats s={0};
    ULONG mode=INVALID_ID;
    unsigned stage=1;
    if(!link || !clock || !hvs) return 20;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !GfxBase || !cgx) goto out;
    stage=2;
    wb=LockPubScreen("Workbench");
    if(!wb || !wb->RastPort.BitMap || watch_read(wb).kind!=WATCH_WB ||
       !cgx_attr(wb->RastPort.BitMap,0x80000008u)) goto out;
    mode=GetVPModeID(&wb->ViewPort);
    if(mode==(ULONG)INVALID_ID) goto out;
    stage=6;
    records=calloc(FOLLOW_RECORDS,sizeof *records);
    if(!records) goto out;
    stage=follow_run(wb,&s,records,link,clock,hvs);
out:
    {
        const unsigned old=s.policy.native.ready;
        c790_switch_front(&s.policy.native,0,s.now,s.rate);
        follow_edge(&s,old);
    }
    if(wb) UnlockPubScreen("Workbench",wb);
    if(cgx) CloseLibrary(cgx);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    cgx=NULL;GfxBase=NULL;IntuitionBase=NULL;
    printf("SCREENFOLLOW result=%u WB=%08lx polls=%u samples=%u other=%u returned=%u return_ready=%u armed=%u on=%u off=%u ready=%u first_ready_ms=%lu elapsed_ms=%lu max_read_ms=%lu moved=%u unlocked=%u unknown_owner_polls=%u\n",
           stage,(unsigned long)mode,s.polls,s.used,s.other,s.returned,s.return_ready,s.policy.armed,
           s.on,s.off,s.policy.native.ready,settle_ms(s.first_ready,s.rate),
           settle_ms(s.now,s.rate),settle_ms(s.max_read,s.rate),s.moved,s.unlocked,s.unknown);
    for(unsigned i=0;i<s.used;++i) {
        const struct follow_record *r=&records[i];
        const struct c790_link_sample *l=&r->link;
        printf("FOLLOW poll=%u ms=%lu read_ms=%lu front=%s size=%ux%u modes=%04x flags=%04x hvs=%s/%s head=%08lx/%08lx stable=%u locked=%u input=%lux%lu interval=%lu htotal=%lu vraw=%lu sys=%02lx/%02lx armed=%u epoch=%u would_show=%u\n",
            r->poll,settle_ms(r->start,s.rate),settle_ms(r->end-r->start,s.rate),
            r->screen.kind==WATCH_WB?"Workbench":r->screen.kind==WATCH_OTHER?"other":"unknown",
            r->screen.width,r->screen.height,r->screen.modes,r->screen.flags,
            c790_hvs_name(r->before.owner),c790_hvs_name(r->after.owner),
            (unsigned long)r->before.head,(unsigned long)r->after.head,r->stable,
            (unsigned)c790_link_locked(l),(unsigned long)l->width,(unsigned long)l->height,
            (unsigned long)l->interval,(unsigned long)l->htotal,(unsigned long)l->vraw,
            (unsigned long)l->first,(unsigned long)l->last,r->armed,r->epoch,r->ready);
    }
    free(records);
    return stage?20:0;
}
