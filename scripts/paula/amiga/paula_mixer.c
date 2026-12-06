/* SPDX-License-Identifier: MIT
 * AI-generated Stage 8C PaulaMixer for AmigaOS 3.x, GadTools/Intuition v39.
 * Only for this fork with Paula HDMI/probe enabled. See documentation/paula.md.
 * No audio.device allocation, custom-chip writes or filesystem changes.
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/text.h>
#include <libraries/gadtools.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <stdio.h>
#include "mixer_control.h"
#include "mixer_discovery.h"

struct IntuitionBase *IntuitionBase;
struct Library *GadToolsBase;
static const char version[] __attribute__((used)) = "\0$VER: PaulaMixer 1.1 (6.12.2026)";
#define PROBE ((volatile uint32_t *)PAULA_PROBE_BASE)
#define CLIENT_W 420
#define CLIENT_H 158
/* IDs 0..7 match enum paula_mixer_field. */
enum { ID_REFRESH=8, ID_CLOSE, ID_STATUS, ID_LED, ID_MUTE_LABEL, ID_COUNT };
static struct Gadget *gads[ID_COUNT], *head, *tail;
static struct Window *win;
static struct Screen *screen;
static APTR visual;
static WORD left, top;
static struct TextAttr font={"topaz.font",8,FS_NORMAL,FPF_ROMFONT};
static STRPTR modes[]={"Nearest","Linear","Cubic","Sinc","BLEP",NULL};
static STRPTR channels[]={"0 L","1 R","2 R","3 L"};
static uint32_t displayed;
static int enabled=-1, write_failed;
static char *last_status, *last_led;

static LONG requester(STRPTR text, STRPTR buttons)
{
    struct EasyStruct e={sizeof(struct EasyStruct),0,"PaulaMixer",text,buttons};
    return EasyRequestArgs(NULL,&e,NULL,NULL);
}
/* The resource's public SFD declares A0/A1 arguments and six-byte vectors:
 * OpenKey -6, CloseKey -12, FindProperty -24, GetPropLen -36,
 * GetPropValue -48. Use the existing ROM resource without requiring its SDK.
 * GCC's Amiga register ABI returns values in D0; A0/A1/D1 are scratch.
 */
#define DT_CALL(offset, base, arg0, arg1) ({ \
    register APTR dt_a6 __asm__("a6")=(base); \
    register APTR dt_a0 __asm__("a0")=(APTR)(arg0); \
    register APTR dt_a1 __asm__("a1")=(APTR)(arg1); \
    register ULONG dt_d0 __asm__("d0"); \
    __asm__ volatile("jsr %%a6@(" #offset ":W)" \
        : "=r"(dt_d0), "+r"(dt_a0), "+r"(dt_a1) \
        : "r"(dt_a6) : "d1", "cc", "memory"); \
    dt_d0; \
})
static int host_advertises_mixer(void)
{
    APTR base=OpenResource("devicetree.resource");
    if (!base) return 0;
    APTR key=(APTR)DT_CALL(-6,base,"/emu68",NULL);
    if (!key) return 0;
    APTR property=(APTR)DT_CALL(-24,base,key,PAULA_MIXER_CAP_PROPERTY);
    int supported=0;
    if (property) {
        ULONG length=DT_CALL(-36,base,property,NULL);
        const void *value=(const void *)DT_CALL(-48,base,property,NULL);
        supported=mixer_capability_matches(value,length);
    }
    (void)DT_CALL(-12,base,key,NULL);
    return supported;
}
/* Only called once the kernel capability has been validated. */
static int compatible(void)
{
    return PROBE[PP_MAGIC]==PAULA_PROBE_MAGIC &&
           PROBE[PP_VERSION]==PAULA_PROBE_VERSION &&
           PROBE[PP_WORDS]>=PAULA_PROBE_WORDS &&
           PROBE[PM_MAGIC]==PAULA_MIXER_MAGIC &&
           PROBE[PM_VERSION]==PAULA_MIXER_VERSION;
}
/* Keep the M68k task-level read/modify/write indivisible with respect to the
 * other CLI tools. This doesn't pause the secondary ARM audio worker.
 * No waiting, allocation, DOS calls or GUI calls while forbidden.
 */
static int submit(enum paula_mixer_field field, uint32_t value)
{
    uint32_t next;
    int ok=0;
    Forbid();
    if (mixer_running(PROBE[PP_FLAGS])) {
        if (field==MIX_DEFAULTS) value=PROBE[PM_DEFAULTS];
        if (mixer_edit(PROBE[PM_REQUEST],field,value,&next)) {
            PROBE[PM_REQUEST]=next;
            ok=PROBE[PM_REQUEST]==next;
        }
    }
    Permit();
    return ok;
}
static int add(ULONG kind, unsigned id, WORD x, WORD y, WORD w, WORD h,
               STRPTR label, ULONG flags, struct TagItem *tags)
{
    struct NewGadget ng={0};
    ng.ng_LeftEdge=left+x; ng.ng_TopEdge=top+y;
    ng.ng_Width=w; ng.ng_Height=h; ng.ng_GadgetText=label;
    ng.ng_TextAttr=&font; ng.ng_GadgetID=id; ng.ng_Flags=flags;
    ng.ng_VisualInfo=visual;
    tail=CreateGadgetA(kind,tail,&ng,tags);
    gads[id]=tail;
    return tail!=NULL;
}
static int build_gadgets(void)
{
    struct TagItem slider[]={
        {GTSL_Min,0},{GTSL_Max,100},{GTSL_Level,0},
        {GTSL_LevelFormat,(ULONG)"%ld%%"},{GTSL_MaxLevelLen,4},
        {GTSL_LevelPlace,PLACETEXT_RIGHT},{GA_RelVerify,TRUE},
        {GA_Immediate,FALSE},{TAG_DONE,0}
    };
    struct TagItem cycle[]={{GTCY_Labels,(ULONG)modes},{TAG_DONE,0}};
    struct TagItem check[]={{GTCB_Checked,FALSE},{TAG_DONE,0}};
    struct TagItem text[]={{GTTX_Text,(ULONG)""},{GTTX_Border,TRUE},{TAG_DONE,0}};
    tail=CreateContext(&head);
    if (!tail || !add(SLIDER_KIND,MIX_MASTER,132,7,230,13,"Volume",PLACETEXT_LEFT,slider) ||
        !add(SLIDER_KIND,MIX_STEREO,132,28,230,13,"Stereo width",PLACETEXT_LEFT,slider) ||
        !add(CYCLE_KIND,MIX_RECONSTRUCTION,132,49,230,14,"Reconstruction",PLACETEXT_LEFT,cycle)) return 0;
    for (unsigned i=0;i<4;i++)
        if (!add(CHECKBOX_KIND,MIX_MUTE0+i,132+68*i,72,26,11,channels[i],PLACETEXT_RIGHT,check)) return 0;
    struct TagItem label[]={{GTTX_Text,(ULONG)"Mute channels"},{TAG_DONE,0}};
    if (!add(TEXT_KIND,ID_MUTE_LABEL,8,73,118,12,NULL,0,label) ||
        !add(TEXT_KIND,ID_STATUS,8,95,404,13,NULL,0,text) ||
        !add(TEXT_KIND,ID_LED,8,111,404,13,NULL,0,text) ||
        !add(BUTTON_KIND,MIX_DEFAULTS,8,136,128,15,"Boot defaults",0,NULL) ||
        !add(BUTTON_KIND,ID_REFRESH,146,136,128,15,"Refresh",0,NULL) ||
        !add(BUTTON_KIND,ID_CLOSE,284,136,128,15,"Close",0,NULL)) return 0;
    return 1;
}
static void status(void)
{
    uint32_t flags=PROBE[PP_FLAGS], requested=PROBE[PM_REQUEST];
    uint32_t applied=PROBE[PM_APPLIED];
    char *s, *led;
    int running=mixer_running(flags);
    if (flags&PP_FLAG_MAI_FAILED) s="HDMI audio failed - check boot configuration";
    else if (flags&PP_FLAG_CAPTURE_FAILED) s="Paula capture failed";
    else if (!running) s="Paula HDMI not running - controls disabled";
    else if (!paula_mixer_valid(requested)) s="Invalid mixer request - controls disabled";
    else if (write_failed) s="Request not accepted - Refresh and retry";
    else if (requested!=displayed) s="External settings changed - Refresh controls";
    else if (requested!=applied) s="Settings requested - awaiting audio worker";
    else s="HDMI active - settings adopted";
    if (!running) led="LED filter: unavailable";
    else if (PROBE[PP_FILTER_ACTIVE]) led="LED filter: on (effective replay state)";
    else led="LED filter: off (effective replay state)";
    if (s!=last_status) { GT_SetGadgetAttrs(gads[ID_STATUS],win,NULL,GTTX_Text,(ULONG)s,TAG_DONE); last_status=s; }
    if (led!=last_led) { GT_SetGadgetAttrs(gads[ID_LED],win,NULL,GTTX_Text,(ULONG)led,TAG_DONE); last_led=led; }
    /* Never write the sliders from periodic status updates. Only change their
     * disabled state when required, avoiding interference with a drag. */
    int can_edit=running && paula_mixer_valid(requested);
    if (can_edit!=enabled) {
        for (unsigned i=0;i<=MIX_DEFAULTS;i++)
            GT_SetGadgetAttrs(gads[i],win,NULL,GA_Disabled,!can_edit,TAG_DONE);
        enabled=can_edit;
    }
}
static void refresh(void)
{
    uint32_t word=PROBE[PM_REQUEST];
    if (paula_mixer_valid(word)) {
        GT_SetGadgetAttrs(gads[MIX_MASTER],win,NULL,GTSL_Level,word&127u,TAG_DONE);
        GT_SetGadgetAttrs(gads[MIX_STEREO],win,NULL,GTSL_Level,(word>>7)&127u,TAG_DONE);
        GT_SetGadgetAttrs(gads[MIX_RECONSTRUCTION],win,NULL,GTCY_Active,mixer_mode(word),TAG_DONE);
        for (unsigned i=0;i<4;i++)
            GT_SetGadgetAttrs(gads[MIX_MUTE0+i],win,NULL,GTCB_Checked,(word>>(15+i))&1u,TAG_DONE);
        displayed=word;
    }
    status();
}
int main(void)
{
    int rc=20, done=0;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    if (!IntuitionBase) { puts("PaulaMixer requires AmigaOS 3.x (Intuition v39)."); return rc; }
    GadToolsBase=OpenLibrary("gadtools.library",39);
    if (!GadToolsBase) { requester("GadTools v39 is required.","OK"); goto cleanup; }
    /* Fail closed before any private MMIO access. A stock kernel or an old
     * Paula fork, even with paula.dtbo installed, will not advertise this ABI. */
    if (!host_advertises_mixer()) {
        requester("Compatible Paula HDMI firmware not detected.\n"
                  "Install an Emu68 build with PaulaMixer discovery support.","OK");
        goto cleanup;
    }
    if (!compatible()) { requester("PaulaMixer v5 probe not found or incompatible.","OK"); goto cleanup; }
    screen=LockPubScreen(NULL);
    if (!screen) { requester("Cannot lock the default public screen.","OK"); goto cleanup; }
    left=screen->WBorLeft;
    top=screen->WBorTop+screen->Font->ta_YSize+1;
    if (screen->Width<left+CLIENT_W+screen->WBorRight ||
        screen->Height<top+CLIENT_H+screen->WBorBottom) {
        requester("Public screen too small for PaulaMixer.\nUse a wider or taller Workbench screen.","OK"); goto cleanup;
    }
    visual=GetVisualInfo(screen,TAG_DONE);
    if (!visual || !build_gadgets()) { requester("Cannot allocate mixer gadgets.","OK"); goto cleanup; }
    win=OpenWindowTags(NULL,WA_PubScreen,(ULONG)screen,WA_Title,(ULONG)"PaulaMixer - HDMI",
                       WA_Left,0,WA_Top,0,WA_InnerWidth,CLIENT_W,WA_InnerHeight,CLIENT_H,
                       WA_Gadgets,(ULONG)head,WA_CloseGadget,TRUE,WA_DragBar,TRUE,
                       WA_DepthGadget,TRUE,WA_Activate,TRUE,WA_AutoAdjust,TRUE,
                       WA_SimpleRefresh,TRUE,WA_IDCMP,IDCMP_CLOSEWINDOW|IDCMP_REFRESHWINDOW|
                       IDCMP_INTUITICKS|SLIDERIDCMP|CYCLEIDCMP|CHECKBOXIDCMP|BUTTONIDCMP,TAG_DONE);
    if (!win) { requester("Cannot open mixer window.","OK"); goto cleanup; }
    GT_RefreshWindow(win,NULL);
    refresh();
    while (!done) {
        ULONG sig=Wait((1UL<<win->UserPort->mp_SigBit)|SIGBREAKF_CTRL_C);
        if (sig&SIGBREAKF_CTRL_C) break;
        struct IntuiMessage *msg;
        while (!done && (msg=GT_GetIMsg(win->UserPort))) {
            ULONG cls=msg->Class;
            UWORD code=msg->Code;
            struct Gadget *g=cls==IDCMP_GADGETUP?(struct Gadget *)msg->IAddress:NULL;
            unsigned id=g?g->GadgetID:ID_COUNT;
            GT_ReplyIMsg(msg);
            if (cls==IDCMP_CLOSEWINDOW || id==ID_CLOSE) done=1;
            else if (cls==IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win,TRUE); }
            else if (cls==IDCMP_INTUITICKS) status();
            else if (cls==IDCMP_GADGETUP) {
                if (id==ID_REFRESH) { write_failed=0; refresh(); }
                else if (id<=MIX_DEFAULTS) {
                    ULONG value=code;
                    if (id>=MIX_MUTE0 && id<=MIX_MUTE3 &&
                        !GT_GetGadgetAttrs(g,win,NULL,GTCB_Checked,(ULONG)&value,TAG_DONE)) {
                        write_failed=1; refresh(); continue;
                    }
                    if (id>=MIX_MUTE0 && id<=MIX_MUTE3) value=value!=0;
                    write_failed=!submit((enum paula_mixer_field)id,value);
                    refresh();
                }
            }
        }
    }
    rc=0;
cleanup:
    if (win) CloseWindow(win);
    if (head) FreeGadgets(head);
    if (visual) FreeVisualInfo(visual);
    if (screen) UnlockPubScreen(NULL,screen);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}
