/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * One private PAL excursion; VideoCore.card alone selects the HVS head.
 */
#include "c790_hvs_present.h"
static unsigned present_counter(const struct c790_present_io *io)
{
    return (io->read(C790_PRESENT_STATUS)>>16)&63u;
}
static unsigned present_drain(struct Screen *wb,struct Screen *pal,
    const struct c790_present_io *io)
{
    unsigned count=0,last=0;
    for(unsigned n=0;n<100u;++n) {
        if(front_sample(wb,pal)==FRONT_WB && c790_present_rtg(io)) {
            const unsigned v=present_counter(io);
            if(count==0 || v!=last) ++count;
            last=v;
            if(count>=5u) return count-1u; /* four observed advances */
        } else count=0;
        Delay(1);
    }
    return 0;
}
struct present_front_context {struct Screen *wb,*pal;};
static int present_front(void *context)
{
    const struct present_front_context *f=context;
    return f && front_sample(f->wb,f->pal)==FRONT_PAL;
}
static void present_bars(struct Screen *pal)
{
    /* Native source stays visible for the entire overlap diagnostic. */
    for(unsigned i=0;i<8;++i) {
        SetRGB4(&pal->ViewPort,i,(i&2)?0:15,(i&4)?0:15,(i&1)?0:15);
        SetAPen(&pal->RastPort,i);
        RectFill(&pal->RastPort,80*i,0,80*i+79,255);
    }
    WaitBlit();
    (void)pal;
}
static int present_session(const struct c790_present_io *io,
    const struct c790_present_image *im,unsigned *safe,unsigned dual,
    int (*live)(void *,struct c790_present_watch *),void *context)
{
    struct Screen *wb=NULL,*pal=NULL;
    struct c790_present_state s={0};
    unsigned stage=1,selected=0,held=0,advances=0,drained=0,restored=0,flips=0,settled=0;
    struct present_front_context f={0};
    struct c790_present_watch watch={.io=io,.state=&s,.front=present_front,.context=&f};
    if(!safe) return 20;
    *safe=1; /* no list write yet */
    if(!io || !io->read || !io->write || !c790_present_layout(im) ||
       (dual && !c790_present_frame_layout(im)) ||
       (live && (dual || !c790_present_overlap_layout(im)))) return 20;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !GfxBase || !cgx) goto out;
    stage=2;
    wb=LockPubScreen("Workbench");
    if(!wb || !wb->RastPort.BitMap || front_sample(wb,NULL)!=FRONT_WB ||
       !cgx_attr(wb->RastPort.BitMap,0x80000008u) ||
       wb->Width!=1920 || wb->Height!=1080 || !c790_present_rtg(io)) goto out;
    stage=3;
    pal=OpenScreenTags(NULL,SA_Type,CUSTOMSCREEN,SA_Behind,TRUE,
        SA_DisplayID,(ULONG)(PAL_MONITOR_ID|HIRES_KEY),SA_Width,640,
        SA_Height,256,SA_Depth,3,SA_Quiet,TRUE,SA_ShowTitle,FALSE,TAG_DONE);
    if(!pal || GetVPModeID(&pal->ViewPort)!=(PAL_MONITOR_ID|HIRES_KEY) ||
       !pal->RastPort.BitMap || cgx_attr(pal->RastPort.BitMap,0x80000008u)) goto out;
    /* Native bars for live capture; otherwise blue to distinguish the
     * injected still image from native output. */
    if(live) present_bars(pal);
    else SetRGB4(&pal->ViewPort,0,0,0,15);
    if(!present_drain(wb,pal,io)) goto out;
    stage=4;
    if(front_sample(wb,pal)!=FRONT_WB) goto out;
    Forbid();
    const int begun=c790_present_begin(io,&s,im);
    Permit();
    if(s.touched) *safe=0;
    if(!begun) goto out;
    stage=5;
    ScreenToFront(pal);
    for(unsigned n=0;n<100u;++n) {
        if(front_sample(wb,pal)==FRONT_PAL && c790_present_selected(io,&s)) {
            selected=1;break;
        }
        Delay(1);
    }
    if(!selected) goto out;
    if(live) {
        stage=9;
        f=(struct present_front_context){wb,pal};
        /* Select A before settling the capture source. No HVS update
         * or CPU writes to A throughout the callback. */
        for(;settled<150u;++settled) {
            if(!present_front(&f) || !c790_present_selected(io,&s)) goto out;
            Delay(1);
        }
        if(!c790_present_watch_sample(&watch,0,0)) goto out;
        stage=10;
        if(live(context,&watch) || !c790_present_watch_proven(&watch) ||
           !c790_present_watch_sample(&watch,0,0)) goto out;
        stage=11;
        if(!present_front(&f)) goto out;
        Forbid();
        const int flipped=c790_present_flip(io,&s,C790_PRESENT_ADDR_B);
        Permit();
        if(!flipped) goto out;
        ++flips;
    }
    stage=6;
    unsigned prev=present_counter(io);
    for(;held<(dual?700u:250u);++held) {
        if(front_sample(wb,pal)!=FRONT_PAL || !c790_present_selected(io,&s))
            goto out;
        const unsigned f=present_counter(io);
        if(f!=prev) {
            ++advances;
            if(dual && advances%50u==0 && flips<6u) {
                /* Inactive frame is already complete and immutable.
                 * Recheck ownership inside the short no-task-switch
                 * pointer transaction. Never touch the driver head. */
                const uint32_t next=(flips&1u)?C790_PRESENT_ADDR:C790_PRESENT_ADDR_B;
                if(front_sample(wb,pal)!=FRONT_PAL) goto out;
                Forbid();
                const int flipped=c790_present_flip(io,&s,next);
                Permit();
                if(!flipped) goto out;
                ++flips;
            }
        }
        prev=f;
        if(dual && advances>=350u) break;
        Delay(1);
    }
    if(advances<(dual?350u:4u) || (dual && flips!=6u) ||
       front_sample(wb,pal)!=FRONT_PAL || !c790_present_selected(io,&s)) goto out;
    stage=0;
out:
    if(pal && front_sample(wb,pal)==FRONT_PAL) ScreenToFront(wb);
    if(pal) {
        if(!CloseScreen(pal)) stage=7;
        pal=NULL;
    }
    if(s.touched) {
        drained=present_drain(wb,NULL,io);
        if(drained && front_sample(wb,NULL)==FRONT_WB) {
            Forbid();
            restored=c790_present_restore(io,&s,drained);
            Permit();
        }
        *safe=restored;
        if(!restored) stage=8;
    }
    if(wb) UnlockPubScreen("Workbench",wb);
    if(cgx) CloseLibrary(cgx);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    cgx=NULL;GfxBase=NULL;IntuitionBase=NULL;
    printf("%s result=%u touched=%03x published=%u selected=%u hold_ticks=%u frame_advances=%u drained=%u restored=%u safe=%u\n",
           live?"DISPLAYOVERLAP":dual?"DISPLAYFLIP":c790_present_frame_layout(im)?"DISPLAYFRAME":"DISPLAYTEST",stage,s.touched,s.published,selected,held,advances,drained,restored,*safe);
    if(live) printf("DISPLAYOVERLAP settle_ticks=%u samples=%u active_samples=%u active_advances=%u rx_changes=%u owner_failed=%u switches=%u\n",
        settled,watch.samples,watch.active_samples,watch.active_advances,watch.rx_changes,watch.failed,flips);
    if(dual) printf("DISPLAYFLIP switches=%u expected=6 observed_advances=%u\n",flips,advances);
    return stage?20:0;
}

int c790_screen_present(const struct c790_present_io *io,
    const struct c790_present_image *im,unsigned *safe)
{
    return present_session(io,im,safe,0,NULL,NULL);
}

int c790_screen_flip(const struct c790_present_io *io,
    const struct c790_present_image *im,unsigned *safe)
{
    return present_session(io,im,safe,1,NULL,NULL);
}

int c790_screen_overlap(const struct c790_present_io *io,
    const struct c790_present_image *im,unsigned *safe,
    int (*live)(void *,struct c790_present_watch *),void *context)
{
    if(!live) {if(safe) *safe=1;return 20;}
    return present_session(io,im,safe,0,live,context);
}

/* Private native source, no HVS writes. Wait through a mode change
 * before invoking the existing bounded runtime capture under the
 * calling probe's diagnostic lock. Never present on capture failure. */
int c790_screen_capture(const struct c790_present_io *io,
    int (*capture)(void *),void *context)
{
    struct Screen *wb=NULL,*pal=NULL;
    unsigned stage=1,held=0,drained=0,close_ok=1;
    if(!io || !io->read || !capture) return 20;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !GfxBase || !cgx) goto out;
    stage=2;
    wb=LockPubScreen("Workbench");
    if(!wb || !wb->RastPort.BitMap || front_sample(wb,NULL)!=FRONT_WB ||
       !cgx_attr(wb->RastPort.BitMap,0x80000008u) ||
       wb->Width!=1920 || wb->Height!=1080 || !c790_present_rtg(io) ||
       io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END) goto out;
    stage=3;
    pal=OpenScreenTags(NULL,SA_Type,CUSTOMSCREEN,SA_Behind,TRUE,
        SA_DisplayID,(ULONG)(PAL_MONITOR_ID|HIRES_KEY),SA_Width,640,
        SA_Height,256,SA_Depth,3,SA_Quiet,TRUE,SA_ShowTitle,FALSE,TAG_DONE);
    if(!pal || GetVPModeID(&pal->ViewPort)!=(PAL_MONITOR_ID|HIRES_KEY) ||
       !pal->RastPort.BitMap || cgx_attr(pal->RastPort.BitMap,0x80000008u)) goto out;
    /* A deliberate nonblack native source, distinct from boot data. */
    for(unsigned i=0;i<8;++i) {
        SetRGB4(&pal->ViewPort,i,(i&2)?0:15,(i&4)?0:15,(i&1)?0:15);
        SetAPen(&pal->RastPort,i);
        RectFill(&pal->RastPort,80*i,0,80*i+79,255);
    }
    WaitBlit();
    if(!present_drain(wb,pal,io)) goto out;
    stage=4;
    ScreenToFront(pal);
    for(unsigned n=0;n<100u;++n) {
        if(front_sample(wb,pal)==FRONT_PAL && c790_present_mode(io) &&
           io->read(C790_PRESENT_HEAD)==C790_HVS_BLANK_HEAD &&
           io->read(C790_PRESENT_BLANK)==C790_PRESENT_END) break;
        if(n==99u) goto out;
        Delay(1);
    }
    for(;held<150u;++held) {
        if(front_sample(wb,pal)!=FRONT_PAL || !c790_present_mode(io) ||
           io->read(C790_PRESENT_HEAD)!=C790_HVS_BLANK_HEAD ||
           io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END) goto out;
        Delay(1);
    }
    stage=5;
    if(front_sample(wb,pal)!=FRONT_PAL || !c790_present_mode(io) ||
       io->read(C790_PRESENT_HEAD)!=C790_HVS_BLANK_HEAD ||
       io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END || capture(context)) goto out;
    if(front_sample(wb,pal)!=FRONT_PAL ||
       io->read(C790_PRESENT_HEAD)!=C790_HVS_BLANK_HEAD ||
       io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END) goto out;
    stage=0;
out:
    if(pal) {
        if(front_sample(wb,pal)==FRONT_PAL) ScreenToFront(wb);
        close_ok=CloseScreen(pal);
        if(!close_ok) stage=6;
        drained=present_drain(wb,NULL,io);
        if(!drained) stage=7;
    }
    if(wb) UnlockPubScreen("Workbench",wb);
    if(cgx) CloseLibrary(cgx);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    cgx=NULL;GfxBase=NULL;IntuitionBase=NULL;
    printf("FRESH_SOURCE result=%u settle_ticks=%u drained=%u closed=%u\n",
        stage,held,drained,close_ok);
    return stage?20:0;
}
