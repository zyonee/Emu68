/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
typedef uint32_t ULONG;
enum { PAL_MONITOR_ID=0x21000, HIRES_KEY=0x8000 };
#define INVALID_ID UINT32_MAX
struct Screen {struct {int *BitMap;} RastPort; int ViewPort;};
struct IntuitionBase {struct Screen *FirstScreen;};
struct GfxBase {int x;};
struct Library {int x;};
static struct IntuitionBase ib,*IntuitionBase;
static struct GfxBase gb,*GfxBase;
static struct Library lib,*cgx;
static int a,b;
static struct Screen wb={{&a},0},pal={{&b},1},other;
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
static void Delay(unsigned n){assert(!held);delays+=n;}
static void ScreenToFront(struct Screen *s){
    assert(!held && opened);
    if(s==&pal && fault==5) return;
    if(s==&wb && fault==7) return;
    ib.FirstScreen=s;
}
static ULONG cgx_attr(int *p,ULONG t){assert(!held && t==0x80000008u);return p==&a || fault==4;}
static struct Screen *LockPubScreen(const char *s){(void)s;++locks;return &wb;}
static void UnlockPubScreen(const char *s,struct Screen *w){(void)s;assert(w==&wb);--locks;}
static ULONG GetVPModeID(int *v){return *v?(fault==8?INVALID_ID:PAL_MONITOR_ID|HIRES_KEY):0x50010000u;}
static struct Screen *mock_open(void){if(fault==3)return NULL;opened=1;return &pal;}
#define OpenScreenTags(...) mock_open()
static int CloseScreen(struct Screen *s){assert(!held && opened && s==&pal);opened=0;ib.FirstScreen=&wb;return fault!=6;}
#define SetRGB4(...) ((void)0)
#define SetAPen(...) ((void)0)
#define RectFill(...) (++bars)
#define WaitBlit() ((void)0)
#include "../amiga/c790_screen.inc"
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
    puts("CM5-U16A: three PAL/Workbench cycles, mode rejection, timeout and cleanup passed");
}
