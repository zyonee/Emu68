/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Record the time course of foreground transitions and input lock.
 * No screen changes, bridge programming or capture authorization. */
#include "c790_settle.h"
#include <stdlib.h>
typedef struct c790_clock_sample (*settle_clock_fn)(void);
struct settle_record {
    struct watch_sample screen;
    struct c790_link_sample link;
    uint32_t start,end,age;
    unsigned poll,stable,qualified,run;
};
static unsigned long settle_ms(uint32_t ticks,uint32_t rate)
{
    return rate?(unsigned long)((uint64_t)ticks*1000u/rate):0;
}
int c790_screen_settle(c790_link_sample_fn link,settle_clock_fn clock)
{
    struct Screen *wb=NULL;
    struct settle_record *records=NULL;
    struct watch_sample last={0};
    struct c790_settle_candidate candidate={0};
    struct c790_clock_sample zero={0},previous={0};
    uint32_t rate=0,now=0,front_since=0,step=0,return_since=0;
    unsigned stage=1,used=0,polls=0,streak=0,missing=0,unlocked=0,moved=0,qualified=0;
    unsigned saw_other=0,returning=0,last_poll=0;
    ULONG mode=INVALID_ID;
    if(!link || !clock) return 20;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !GfxBase || !cgx) goto out;
    stage=2;
    wb=LockPubScreen("Workbench");
    if(!wb || !wb->RastPort.BitMap || !cgx_attr(wb->RastPort.BitMap,0x80000008u)) goto out;
    mode=GetVPModeID(&wb->ViewPort);
    if(mode==(ULONG)INVALID_ID || watch_read(wb).kind!=WATCH_WB) goto out;
    stage=6;
    records=calloc(C790_SETTLE_SAMPLE_CAP,sizeof *records);
    if(!records) goto out;
    zero=previous=clock();rate=zero.rate;
    stage=8;
    if(rate<1000u || rate>UINT32_MAX/600u) goto out;
    stage=3;
    while(polls<C790_SETTLE_POLL_CAP) {
        struct watch_sample v=watch_read(wb);
        struct c790_clock_sample t=clock();
        ++polls;
        if(!c790_settle_delta(previous,t,rate,&step) ||
           (polls>1 && !step) || !c790_settle_delta(zero,t,rate,&now)) {stage=8;break;}
        previous=t;
        if(now>=rate*C790_SETTLE_SECONDS) break;
        if(!v.kind) ++missing;
        int change=!watch_same(v,last);
        if(change) {streak=0;front_since=now;candidate.count=0;returning=0;last=v;}
        ++streak;
        if(streak==5) {
            if(stage==3 && v.kind==WATCH_WB) stage=4;
            if(stage==4 && v.kind==WATCH_OTHER) {stage=5;saw_other=1;}
        }
        if(saw_other && v.kind==WATCH_WB) {
            if(!returning) {returning=1;return_since=now;}
        } else returning=0;
        /* Observe missing screens too, but do not query the bridge
         * without a foreground. Read on transitions and every five polls. */
        if(change || !used || polls-last_poll>=5u) {
            if(used==C790_SETTLE_SAMPLE_CAP) {stage=6;break;}
            struct settle_record *r=&records[used];
            r->screen=v;r->poll=polls;r->start=now;r->end=now;r->age=now-front_since;
            last_poll=polls;
            if(v.kind) {
                if(!link(&r->link)) {stage=7;break;}
                r->stable=watch_same(v,watch_read(wb));
                t=clock();
                if(!c790_settle_delta(previous,t,rate,&step) ||
                   !c790_settle_delta(zero,t,rate,&r->end)) {stage=8;break;}
                previous=t;now=r->end;
                if(!r->stable) {++moved;streak=0;returning=0;}
                if(!c790_link_locked(&r->link)) ++unlocked;
            }
            /* A transaction spanning half a second cannot establish a
             * reliable candidate. Also invalidate on a moving foreground. */
            r->qualified=c790_settle_update(&candidate,&r->link,
                r->stable && r->end-r->start<=rate/2u,now,rate);
            r->run=candidate.count;
            qualified+=r->qualified;
            ++used;
        }
        if(now>=rate*C790_SETTLE_SECONDS) break;
        if(stage==5 && returning && streak>=5 && now-return_since>=rate*C790_SETTLE_RETURN_SECONDS) {
            stage=0;break;
        }
        Delay(1);
    }
out:
    if(wb) UnlockPubScreen("Workbench",wb);
    if(cgx) CloseLibrary(cgx);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    cgx=NULL;GfxBase=NULL;IntuitionBase=NULL;
    printf("SCREENSETTLE result=%u WB=%08lx polls=%u rate=%lu elapsed_ms=%lu samples=%u missing=%u unlocked=%u moved=%u qualified=%u\n",
           stage,(unsigned long)mode,polls,(unsigned long)rate,settle_ms(now,rate),
           used,missing,unlocked,moved,qualified);
    for(unsigned i=0;i<used;++i) {
        const struct settle_record *r=&records[i];
        const struct c790_link_sample *l=&r->link;
        printf("TIME poll=%u ms=%lu read_ms=%lu front_age_ms=%lu front=%s size=%ux%u modes=%04x flags=%04x stable=%u locked=%u supported=%u run=%u qualified=%u sys=%02lx/%02lx vi=%02lx input=%lux%lu interval=%lu htotal=%lu vraw=%lu\n",
               r->poll,settle_ms(r->start,rate),settle_ms(r->end-r->start,rate),settle_ms(r->age,rate),
               r->screen.kind==WATCH_WB?"Workbench":r->screen.kind==WATCH_OTHER?"other":"unknown",
               r->screen.width,r->screen.height,r->screen.modes,r->screen.flags,r->stable,
               (unsigned)c790_link_locked(l),(unsigned)c790_settle_supported(l),r->run,r->qualified,
               (unsigned long)l->first,(unsigned long)l->last,(unsigned long)l->vi,
               (unsigned long)l->width,(unsigned long)l->height,(unsigned long)l->interval,
               (unsigned long)l->htotal,(unsigned long)l->vraw);
    }
    free(records);
    return stage?20:0;
}
