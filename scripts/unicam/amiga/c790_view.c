/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Present only a private RGB snapshot through Intuition and CyberGraphX.
 * No hardware registers, RTG bitmap pointers or DMA ownership changes.
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/rastport.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <stdio.h>
#include "c790_view_snapshot.h"

struct IntuitionBase *IntuitionBase;
static struct Library *cgx;

/* Public V41 m68k ABI. Use local wrappers to avoid requiring the optional
 * CyberGraphX developer SDK. GetCyberMapAttr -96, WritePixelArray -126.
 * RECTFMT_RGB is zero; component order is R,G,B in memory. */
static ULONG cgx_attr(struct BitMap *bm,ULONG attr)
{
    register struct Library *base __asm("a6")=cgx;
    register struct BitMap *a0 __asm("a0")=bm;
    register ULONG d0 __asm("d0")=attr;
    __asm volatile("jsr -96(a6)" : "+r"(a0),"+r"(d0) : "r"(base)
                   : "d1","a1","cc","memory");
    return d0;
}
struct GfxBase *GfxBase;
#include "c790_screen.inc"

static ULONG cgx_draw(struct Window *win,const uint8_t *rgb,unsigned w,unsigned h)
{
    register struct Library *base __asm("a6")=cgx;
    register const uint8_t *a0 __asm("a0")=rgb;
    register struct RastPort *a1 __asm("a1")=win->RPort;
    register ULONG d0 __asm("d0")=0,d1 __asm("d1")=0;
    register ULONG d2 __asm("d2")=w*3u,d3 __asm("d3")=win->BorderLeft;
    register ULONG d4 __asm("d4")=win->BorderTop,d5 __asm("d5")=w;
    register ULONG d6 __asm("d6")=h,d7 __asm("d7")=0;
    __asm volatile("jsr -126(a6)" :
        "+r"(d0),"+r"(d1),"+r"(d2),"+r"(d3),"+r"(d4),"+r"(d5),
        "+r"(d6),"+r"(d7),"+r"(a0),"+r"(a1) : "r"(base) : "cc","memory");
    return d0;
}

static struct Screen *view_screen;
static struct Window *view_win;
static unsigned view_w,view_h;
static ULONG view_depth;

void c790_view_close(void)
{
    if(view_win) CloseWindow(view_win);
    if(view_screen) UnlockPubScreen("Workbench",view_screen);
    if(cgx) CloseLibrary(cgx);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    view_win=NULL;view_screen=NULL;cgx=NULL;IntuitionBase=NULL;
    view_w=view_h=0;view_depth=0;
}

int c790_view_open(unsigned w,unsigned h,int background)
{
    if(view_win || view_screen || cgx || IntuitionBase || !c790_view_size(w,h))
        return 0;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !cgx) {
        puts("VIEW: Intuition v39 and cybergraphics.library v41 required.");
        goto cleanup;
    }
    view_screen=LockPubScreen("Workbench");
    if(!view_screen || !view_screen->RastPort.BitMap) {
        puts("VIEW: no Workbench public screen.");goto cleanup;
    }
    if(!cgx_attr(view_screen->RastPort.BitMap,0x80000008u)) {
        puts("VIEW: Workbench must use a true-colour RTG mode.");goto cleanup;
    }
    view_depth=cgx_attr(view_screen->RastPort.BitMap,0x80000007u);
    if(view_depth!=15 && view_depth!=16 && view_depth!=24 && view_depth!=32) {
        puts("VIEW: unsupported RTG screen depth.");goto cleanup;
    }
    if(!view_screen->Font ||
       (unsigned)view_screen->Width<w+view_screen->WBorLeft+view_screen->WBorRight ||
       (unsigned)view_screen->Height<h+view_screen->WBorTop+view_screen->WBorBottom+
                                      view_screen->Font->ta_YSize+1u) {
        puts("VIEW: Workbench too small; use at least 1024x768 RTG.");goto cleanup;
    }
    view_win=OpenWindowTags(NULL,WA_PubScreen,(ULONG)view_screen,
        WA_Title,(ULONG)(background?"C790 - bounded frame updates":"C790 - verified stopped frame"),
        WA_Left,0,WA_Top,0,WA_InnerWidth,w,WA_InnerHeight,h,
        WA_CloseGadget,TRUE,WA_DragBar,TRUE,WA_DepthGadget,TRUE,
        WA_Activate,background?FALSE:TRUE,WA_AutoAdjust,TRUE,WA_SimpleRefresh,TRUE,
        WA_IDCMP,IDCMP_CLOSEWINDOW|IDCMP_REFRESHWINDOW,TAG_DONE);
    if(!view_win || !view_win->RPort || !view_win->UserPort ||
       view_win->Width-view_win->BorderLeft-view_win->BorderRight<(int)w ||
       view_win->Height-view_win->BorderTop-view_win->BorderBottom<(int)h) {
        puts("VIEW: cannot open full-size preview window.");goto cleanup;
    }
    view_w=w;view_h=h;
    return 1;
cleanup:
    c790_view_close();
    return 0;
}

/* Nonblocking, bounded IDCMP handling. A close or Ctrl-C requests
 * stop; caller must stop/mute capture before releasing this window. */
int c790_view_update(const uint8_t *rgb,uint32_t *plotted)
{
    if(!rgb || !plotted || !view_win || !view_w || !view_h) return 0;
    if(SetSignal(0,SIGBREAKF_CTRL_C)&SIGBREAKF_CTRL_C) return 0;
    for(unsigned i=0;i<32;++i) {
        struct IntuiMessage *msg=(struct IntuiMessage *)GetMsg(view_win->UserPort);
        if(!msg) break;
        ULONG cls=msg->Class;
        ReplyMsg((struct Message *)msg);
        if(cls==IDCMP_CLOSEWINDOW) return 0;
        if(cls==IDCMP_REFRESHWINDOW) {
            BeginRefresh(view_win);
            (void)cgx_draw(view_win,rgb,view_w,view_h);
            EndRefresh(view_win,TRUE);
        }
    }
    *plotted=cgx_draw(view_win,rgb,view_w,view_h);
    return 1;
}

int c790_view_finish(const uint8_t *rgb)
{
    if(!rgb || !view_win || !view_screen) return 20;
    ScreenToFront(view_screen);
    WindowToFront(view_win);
    ActivateWindow(view_win);
    ULONG plotted=cgx_draw(view_win,rgb,view_w,view_h);
    printf("VIEW: %ux%u RGB888 depth=%lu WritePixelArray=%lu; close window to finish.\n",
           view_w,view_h,(unsigned long)view_depth,(unsigned long)plotted);
    fflush(stdout);
    int done=0;
    while(!done) {
        ULONG sig=Wait((1UL<<view_win->UserPort->mp_SigBit)|SIGBREAKF_CTRL_C);
        if(sig&SIGBREAKF_CTRL_C) break;
        struct IntuiMessage *msg;
        while(!done && (msg=(struct IntuiMessage *)GetMsg(view_win->UserPort))) {
            ULONG cls=msg->Class;
            ReplyMsg((struct Message *)msg);
            if(cls==IDCMP_CLOSEWINDOW) done=1;
            else if(cls==IDCMP_REFRESHWINDOW) {
                BeginRefresh(view_win);
                (void)cgx_draw(view_win,rgb,view_w,view_h);
                EndRefresh(view_win,TRUE);
            }
        }
    }
    puts("VIEW: closed normally.");
    return 0;
}

int c790_view_present(const uint8_t *rgb,unsigned w,unsigned h)
{
    if(!rgb || !c790_view_open(w,h,0)) return 20;
    int rc=c790_view_finish(rgb);
    c790_view_close();
    return rc;
}

#include "c790_watch.inc"
#include "c790_settle.inc"
#include "c790_policy.inc"

#include "c790_follow.inc"

#include "c790_present.inc"
