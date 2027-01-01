/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * No unowned pointer leaves the locked section. A non-Workbench
 * screen is evidence of a transition only, never permission to capture. */
#include "c790_link_sample.h"
enum { WATCH_NONE, WATCH_WB, WATCH_OTHER };
struct watch_sample {
    unsigned kind,width,height,modes,flags;
};
struct watch_event {
    struct watch_sample sample;
    unsigned first;
};
static struct watch_sample watch_read(struct Screen *wb)
{
    struct watch_sample v={0};
    ULONG key=LockIBase(0);
    struct Screen *s=IntuitionBase->FirstScreen;
    if(s && s->Width>0 && s->Height>0) {
        v.kind=s==wb?WATCH_WB:WATCH_OTHER;
        v.width=s->Width;
        v.height=s->Height;
        v.modes=s->ViewPort.Modes;
        v.flags=s->Flags;
    }
    UnlockIBase(key);
    return v;
}
static int watch_same(struct watch_sample a,struct watch_sample b)
{
    return a.kind==b.kind && a.width==b.width && a.height==b.height &&
           a.modes==b.modes && a.flags==b.flags;
}
static int watch_run(c790_link_sample_fn link)
{
    struct Screen *wb=NULL;
    struct watch_event events[16];
    struct watch_sample last={0};
    unsigned stage=1,used=0,streak=0,polls=0,missing=0,links=0,unlocked=0,moved=0;
    ULONG mode=INVALID_ID;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !GfxBase || !cgx) goto out;
    stage=2;
    wb=LockPubScreen("Workbench");
    if(!wb || !wb->RastPort.BitMap || !cgx_attr(wb->RastPort.BitMap,0x80000008u))
        goto out;
    mode=GetVPModeID(&wb->ViewPort);
    if(mode==(ULONG)INVALID_ID) goto out;
    stage=3;
    while(polls<1500) {
        struct watch_sample v=watch_read(wb);
        ++polls;
        if(!v.kind) ++missing;
        streak=watch_same(v,last)?streak+1:1;
        last=v;
        /* Leave Intuition unlocked for each bridge transaction. Record
         * a second scalar sample afterwards to detect a changed front.
         * Poll indices are counts, not wall-clock timestamps. */
        if(link && v.kind && (streak==5 || streak==25)) {
            struct c790_link_sample l;
            if(!link(&l)) {stage=7;break;}
            int same=watch_same(v,watch_read(wb));
            ++links;
            if(!same) ++moved;
            if(!c790_link_locked(&l)) ++unlocked;
            printf("LINK poll=%u front=%s streak=%u screen_stable=%u locked=%u sys=%02lx/%02lx vi=%02lx input=%lux%lu interval=%lu htotal=%lu vraw=%lu\n",
                polls,v.kind==WATCH_WB?"Workbench":"other",streak,(unsigned)same,(unsigned)c790_link_locked(&l),
                (unsigned long)l.first,(unsigned long)l.last,(unsigned long)l.vi,
                (unsigned long)l.width,(unsigned long)l.height,(unsigned long)l.interval,
                (unsigned long)l.htotal,(unsigned long)l.vraw);
            if(!same) {streak=0;Delay(1);continue;}
        }
        if(streak==5 && (!used || !watch_same(v,events[used-1].sample))) {
            if(used==16) {stage=6;break;}
            events[used++]=(struct watch_event){v,polls-4};
            if(stage==3) {
                if(v.kind!=WATCH_WB) break;
                stage=4;
            } else if(stage==4 && v.kind==WATCH_OTHER) stage=5;
            else if(stage==5 && v.kind==WATCH_WB && !link) {stage=0;break;}
        }
        if(link && stage==5 && v.kind==WATCH_WB && streak==25) {stage=0;break;}
        Delay(1);
    }
out:
    if(wb) UnlockPubScreen("Workbench",wb);
    if(cgx) CloseLibrary(cgx);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    cgx=NULL;GfxBase=NULL;IntuitionBase=NULL;
    printf("SCREENWATCH result=%u WB=%08lx polls=%u missing=%u events=%u\n",
           stage,(unsigned long)mode,polls,missing,used);
    for(unsigned i=0;i<used;++i) {
        struct watch_sample v=events[i].sample;
        printf("poll=%u front=%s size=%ux%u modes=%04x flags=%04x\n",
               events[i].first,v.kind==WATCH_WB?"Workbench":v.kind==WATCH_OTHER?"other":"unknown",
               v.width,v.height,v.modes,v.flags);
    }
    if(link) printf("SCREENLINK result=%u samples=%u unlocked=%u moved=%u\n",
                    stage,links,unlocked,moved);
    return stage?20:0;
}
int c790_screen_watch(void) {return watch_run(NULL);}
int c790_screen_watch_link(c790_link_sample_fn link)
{
    return link?watch_run(link):20;
}
