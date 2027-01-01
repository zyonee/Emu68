/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
typedef uint32_t ULONG;
enum { PAL_MONITOR_ID=0x21000, HIRES_KEY=0x8000 };
#define INVALID_ID UINT32_MAX
struct Screen {struct {int *BitMap;} RastPort; struct {unsigned Modes;} ViewPort; int Width,Height; unsigned Flags;};
struct IntuitionBase {struct Screen *FirstScreen;};
struct GfxBase {int x;};
struct Library {int x;};
static struct IntuitionBase ib,*IntuitionBase;
static struct GfxBase gb,*GfxBase;
static struct Library lib,*cgx;
static int a,b;
static struct Screen wb={{&a},{0},1920,1080,1},pal={{&b},{1},640,256,2},other;
static unsigned fault,held,locks,refs,opened,bars,delays;
static void *OpenLibrary(const char *s,unsigned v)
{
    (void)v;
    if(fault==1 && *s=='g') return NULL;
    ++refs;
    if(*s=='i') return &ib;
    if(*s=='g') return &gb;
    return &lib;
}
static void CloseLibrary(struct Library *l){assert(l && refs && !held);--refs;}
static ULONG LockIBase(unsigned n){assert(!n && !held);held=1;return 7;}
static void UnlockIBase(ULONG n){assert(n==7 && held);held=0;}
static unsigned scenario;
static void Delay(unsigned n){
    assert(!held);delays+=n;
    if(!scenario) return;
    if(scenario==1) ib.FirstScreen=delays<10 || delays>=30?&wb:&pal;
    if(scenario==2) ib.FirstScreen=delays>=10 && delays<14?&pal:&wb;
    if(scenario==3) ib.FirstScreen=delays>=10?&pal:&wb;
    if(scenario==4) ib.FirstScreen=delays>=10 && delays<30?NULL:&wb;
    if(scenario==5) {
        ib.FirstScreen=delays<10?&wb:&pal;
        pal.Width=640+(delays/6)%2;
    }
}
static void ScreenToFront(struct Screen *s){
    assert(!held && opened);
    if(s==&pal && fault==5) return;
    if(s==&wb && fault==7) return;
    ib.FirstScreen=s;
}
static ULONG cgx_attr(int *p,ULONG t){assert(!held && t==0x80000008u);return p==&a || fault==4;}
static struct Screen *LockPubScreen(const char *s){(void)s;++locks;return &wb;}
static void UnlockPubScreen(const char *s,struct Screen *w){(void)s;assert(w==&wb);--locks;}
static ULONG GetVPModeID(void *v){return v==&pal.ViewPort?(fault==8?INVALID_ID:PAL_MONITOR_ID|HIRES_KEY):0x50010000u;}
static struct Screen *mock_open(void){if(fault==3)return NULL;opened=1;return &pal;}
#define OpenScreenTags(...) mock_open()
static int CloseScreen(struct Screen *s){assert(!held && opened && s==&pal);opened=0;ib.FirstScreen=&wb;return fault!=6;}
#define SetRGB4(...) ((void)0)
#define SetAPen(...) ((void)0)
#define RectFill(...) (++bars)
#define WaitBlit() ((void)0)
#include "../amiga/c790_screen.inc"
#include "../amiga/c790_watch.inc"
int main(void)
{
    for(fault=0;fault<=8;++fault) {
        ib.FirstScreen=fault==2?&other:&wb;
        bars=delays=0;
        assert(c790_screen_test()==(fault?20:0));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(delays<1000);
        if(!fault) assert(bars==8 && delays==328 && ib.FirstScreen==&wb);
    }
    fault=0;
    for(scenario=1;scenario<=5;++scenario) {
        ib.FirstScreen=&wb;
        delays=0;
        assert(c790_screen_watch()==(scenario==1?0:20));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        if(scenario==5) assert(delays>=96 && delays<110);
        else assert(delays==(scenario==1?34:1500));
    }
    puts("CM5-U16B: watch, short transient, missing front, timeout, overflow and cleanup passed");
    puts("CM5-U16A: three PAL/Workbench cycles, mode rejection, timeout and cleanup passed");
}
