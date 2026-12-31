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

int c790_view_present(const uint8_t *rgb,unsigned w,unsigned h)
{
    struct Screen *screen=NULL;
    struct Window *win=NULL;
    int rc=20,done=0;
    if(!rgb || !c790_view_size(w,h)) return rc;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !cgx) {
        puts("VIEW: Intuition v39 and cybergraphics.library v41 required.");
        goto cleanup;
    }
    screen=LockPubScreen("Workbench");
    if(!screen || !screen->RastPort.BitMap) {
        puts("VIEW: no Workbench public screen.");goto cleanup;
    }
    if(!cgx_attr(screen->RastPort.BitMap,0x80000008u)) {
        puts("VIEW: Workbench must use a true-colour RTG mode.");goto cleanup;
    }
    ULONG depth=cgx_attr(screen->RastPort.BitMap,0x80000007u);
    if(depth!=15 && depth!=16 && depth!=24 && depth!=32) {
        puts("VIEW: unsupported RTG screen depth.");goto cleanup;
    }
    if(!screen->Font ||
       (unsigned)screen->Width<w+screen->WBorLeft+screen->WBorRight ||
       (unsigned)screen->Height<h+screen->WBorTop+screen->WBorBottom+
                                      screen->Font->ta_YSize+1u) {
        puts("VIEW: Workbench too small; use at least 1024x768 RTG.");goto cleanup;
    }
    win=OpenWindowTags(NULL,WA_PubScreen,(ULONG)screen,
        WA_Title,(ULONG)"C790 - verified stopped frame",
        WA_Left,0,WA_Top,0,WA_InnerWidth,w,WA_InnerHeight,h,
        WA_CloseGadget,TRUE,WA_DragBar,TRUE,WA_DepthGadget,TRUE,
        WA_Activate,TRUE,WA_AutoAdjust,TRUE,WA_SimpleRefresh,TRUE,
        WA_IDCMP,IDCMP_CLOSEWINDOW|IDCMP_REFRESHWINDOW,TAG_DONE);
    if(!win || !win->RPort || !win->UserPort ||
       win->Width-win->BorderLeft-win->BorderRight<(int)w ||
       win->Height-win->BorderTop-win->BorderBottom<(int)h) {
        puts("VIEW: cannot open full-size preview window.");goto cleanup;
    }
    ScreenToFront(screen);
    WindowToFront(win);
    ActivateWindow(win);
    ULONG plotted=cgx_draw(win,rgb,w,h);
    /* Older CGX implementations may return inaccurate pixel counts;
     * report for diagnosis, require visual confirmation on hardware. */
    printf("VIEW: %ux%u RGB888 depth=%lu WritePixelArray=%lu; close window to finish.\n",
           w,h,(unsigned long)depth,(unsigned long)plotted);
    fflush(stdout);
    while(!done) {
        ULONG sig=Wait((1UL<<win->UserPort->mp_SigBit)|SIGBREAKF_CTRL_C);
        if(sig&SIGBREAKF_CTRL_C) break;
        struct IntuiMessage *msg;
        while(!done && (msg=(struct IntuiMessage *)GetMsg(win->UserPort))) {
            ULONG cls=msg->Class;
            ReplyMsg((struct Message *)msg);
            if(cls==IDCMP_CLOSEWINDOW) done=1;
            else if(cls==IDCMP_REFRESHWINDOW) {
                BeginRefresh(win);
                (void)cgx_draw(win,rgb,w,h);
                EndRefresh(win,TRUE);
            }
        }
    }
    puts("VIEW: closed normally.");rc=0;
cleanup:
    if(win) CloseWindow(win);
    if(screen) UnlockPubScreen("Workbench",screen);
    if(cgx) CloseLibrary(cgx);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}
