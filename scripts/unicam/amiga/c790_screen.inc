/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Intuition-only experiment: no device-tree, CSI or PCIe calls.
 * Both screens remain owned or locked throughout the observation. */
enum { FRONT_OTHER, FRONT_WB, FRONT_PAL };
struct front_log {
    unsigned samples,other,matched[7],completed;
};
static unsigned front_sample(struct Screen *wb,struct Screen *pal)
{
    ULONG key=LockIBase(0);
    struct Screen *s=IntuitionBase->FirstScreen;
    unsigned id=s==wb?FRONT_WB:(pal && s==pal)?FRONT_PAL:FRONT_OTHER;
    UnlockIBase(key);
    return id;
}
static int front_wait(struct Screen *wb,struct Screen *pal,
    unsigned goal,struct front_log *log)
{
    unsigned consecutive=0;
    for(unsigned i=0;i<100;++i) {
        unsigned id=front_sample(wb,pal);
        ++log->samples;
        if(id==FRONT_OTHER) ++log->other;
        consecutive=id==goal?consecutive+1:0;
        if(consecutive==5) {
            log->matched[log->completed++]=i+1;
            return 1;
        }
        Delay(1);
    }
    return 0;
}
static int front_trial(struct Screen *wb,struct Screen *pal,struct front_log *log)
{
    if(!front_wait(wb,pal,FRONT_WB,log)) return 0;
    for(unsigned cycle=0;cycle<3;++cycle) {
        ScreenToFront(pal);
        if(!front_wait(wb,pal,FRONT_PAL,log)) return 0;
        Delay(75);
        if(front_sample(wb,pal)!=FRONT_PAL) return 0;
        ScreenToFront(wb);
        if(!front_wait(wb,pal,FRONT_WB,log)) return 0;
        Delay(25);
        if(front_sample(wb,pal)!=FRONT_WB) return 0;
    }
    return 1;
}
int c790_screen_test(void)
{
    struct Screen *wb=NULL,*pal=NULL;
    struct front_log log={0};
    ULONG wmode=INVALID_ID,pmode=INVALID_ID;
    unsigned stage=1;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !GfxBase || !cgx) goto out;
    stage=2;
    wb=LockPubScreen("Workbench");
    if(!wb || !wb->RastPort.BitMap || front_sample(wb,NULL)!=FRONT_WB ||
       !cgx_attr(wb->RastPort.BitMap,0x80000008u)) goto out;
    wmode=GetVPModeID(&wb->ViewPort);
    if(wmode==(ULONG)INVALID_ID) goto out;
    stage=3;
    pal=OpenScreenTags(NULL,SA_Type,CUSTOMSCREEN,SA_Behind,TRUE,
        SA_DisplayID,(ULONG)(PAL_MONITOR_ID|HIRES_KEY),SA_Width,640,
        SA_Height,256,SA_Depth,3,SA_Quiet,TRUE,SA_ShowTitle,FALSE,TAG_DONE);
    if(!pal) goto out;
    stage=4;
    pmode=GetVPModeID(&pal->ViewPort);
    if(pmode!=(PAL_MONITOR_ID|HIRES_KEY) || !pal->RastPort.BitMap ||
       cgx_attr(pal->RastPort.BitMap,0x80000008u)) goto out;
    /* White, yellow, cyan, green, magenta, red, blue, black. */
    for(unsigned i=0;i<8;++i) {
        SetRGB4(&pal->ViewPort,i,(i&2)?0:15,(i&4)?0:15,(i&1)?0:15);
        SetAPen(&pal->RastPort,i);
        RectFill(&pal->RastPort,80*i,0,80*i+79,255);
    }
    WaitBlit();
    stage=5;
    if(front_trial(wb,pal,&log)) stage=0;
out:
    if(pal) {
        if(front_sample(wb,pal)==FRONT_PAL) ScreenToFront(wb);
        if(!CloseScreen(pal)) stage=6;
    }
    if(wb) UnlockPubScreen("Workbench",wb);
    if(cgx) CloseLibrary(cgx);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    cgx=NULL;GfxBase=NULL;IntuitionBase=NULL;
    printf("SCREENTEST result=%u WB=%08lx PAL=%08lx phases=%u/7 samples=%u other=%u\n",
        stage,(unsigned long)wmode,(unsigned long)pmode,log.completed,log.samples,log.other);
    for(unsigned i=0;i<log.completed;++i)
        printf("phase=%u front=%s polls=%u\n",i+1,(i&1)?"PAL":"Workbench",log.matched[i]);
    return stage?20:0;
}
