/* AI-generated Stage 7E observation test, NOT Copper emulation.
 * Stop other audio, use a native screen and low listening volume.
 * Optional PROBE argument ONLY on this fork with PAULA_DIAGNOSTICS=ON.
 * Uses graphics.library user Copper lists; never takes over the entire DMA bus.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <exec/memory.h>
#include <devices/audio.h>
#include <graphics/copper.h>
#include <graphics/gfxmacros.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <intuition/intuitionbase.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdio.h>
#include <string.h>
struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase;
#define REG(o) (*(volatile UWORD *)(0xdff000UL + (o)))
#define PROBE ((volatile ULONG *)0xdeadb000UL)
#define WAVEBYTES 32
static const BYTE waveform[WAVEBYTES] = {
    0,12,24,35,45,53,59,63,64,63,59,53,45,35,24,12,
    0,-12,-24,-35,-45,-53,-59,-63,-64,-63,-59,-53,-45,-35,-24,-12
};
static ULONG trace_word(ULONG rec, ULONG word)
{
    PROBE[105]=rec*5+word;
    return PROBE[106];
}
static UWORD observe(int probe)
{
    UWORD v;
    if (!probe) return REG(0x010);
    PROBE[102]=1;
    if (!PROBE[102]) {
        puts("Could not arm diagnostic trace.");
        return REG(0x010);
    }
    v=REG(0x010);
    PROBE[102]=0;
    ULONG count=PROBE[103], lost=PROBE[107], found=0;
    if (count>8192) count=8192;
    for (ULONG i=0;i<count;++i) {
        if (trace_word(i,2)==0xc0000002UL) {
            ULONG a=trace_word(i,3), b=trace_word(i,4);
            printf("ADKCONR mismatch: physical=%04lx expected=%04lx known=%04lx\n",
                (unsigned long)a,(unsigned long)(b&0xffffUL),(unsigned long)(b>>16));
            ++found;
        }
    }
    printf("Trace: %lu ADK discrepancies, %lu lost records.\n",
           (unsigned long)found,(unsigned long)lost);
    return v;
}
int main(int argc,char **argv)
{
    struct MsgPort *port=NULL;
    struct IOAudio *io=NULL;
    struct Screen *screen=NULL;
    struct UCopList *ucl=NULL;
    BYTE *wave=NULL;
    UBYTE mask=3;
    UWORD oldmaster=0, baseline, copper;
    int opened=0, rc=20, probe=0;
    if (argc==2 && !strcmp(argv[1],"PROBE")) probe=1;
    else if (argc!=1) { puts("Usage: PaulaCopperTest [PROBE]"); return 20; }
    if (probe && (PROBE[0]!=0x5041554cUL || PROBE[101]!=0x50444934UL || PROBE[102])) {
        puts("Requires this fork with normal diagnostics enabled and no active trace.");
        return 20;
    }
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",36);
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",36);
    if (!GfxBase || !IntuitionBase) goto done;
    port=CreateMsgPort();
    if (!port) goto done;
    io=(struct IOAudio *)CreateIORequest(port,sizeof(*io));
    if (!io) goto done;
    wave=AllocMem(WAVEBYTES,MEMF_CHIP);
    if (!wave) goto done;
    memcpy(wave,waveform,WAVEBYTES);
    io->ioa_Request.io_Message.mn_Node.ln_Pri=127;
    io->ioa_Request.io_Flags=ADIOF_NOWAIT;
    io->ioa_AllocKey=0;
    io->ioa_Data=&mask;
    io->ioa_Length=1;
    if (OpenDevice("audio.device",0,(struct IORequest *)io,0)) {
        puts("Could not allocate audio channels 0 and 1."); goto done;
    }
    opened=1;
    oldmaster=REG(0x002)&0x0200;
    REG(0x096)=3; REG(0x09a)=0x0180; REG(0x09c)=0x0180;
    REG(0xa8)=0; REG(0xb8)=0; REG(0x09e)=0x0033;
    screen=OpenScreenTags(NULL,SA_Width,320,SA_Height,200,SA_Depth,1,
                          SA_DisplayID,LORES_KEY,SA_Type,CUSTOMSCREEN,TAG_DONE);
    if (!screen) { puts("Could not open native test screen."); goto done; }
    ucl=AllocMem(sizeof(*ucl),MEMF_PUBLIC|MEMF_CLEAR);
    if (!ucl) goto done;
    if (!UCopperListInit(ucl,8)) { FreeMem(ucl,sizeof(*ucl)); ucl=NULL; goto done; }
    /* CMove records register addresses; the generated MOVE instructions
     * execute on physical Agnus/Alice, not on the CPU. */
    CWAIT(ucl,0,0);
    CMove(ucl,(APTR)0xdff0b8UL,0); CBump(ucl); /* mute carrier */
    CMove(ucl,(APTR)0xdff09eUL,0x8001); CBump(ucl); /* execution witness */
    CEND(ucl);
    Delay(2);
    REG(0xb0)=(UWORD)((ULONG)wave>>16); REG(0xb2)=(UWORD)(ULONG)wave;
    REG(0xb4)=WAVEBYTES/2; REG(0xb6)=222; REG(0xb8)=32;
    REG(0x096)=0x8202;
    baseline=observe(probe);
    puts("Phase 1: three seconds of steady right-channel tone.");
    Delay(150);
    Forbid();
    screen->ViewPort.UCopIns=ucl; /* ownership transfers to screen */
    Permit();
    ucl=NULL;
    RethinkDisplay();
    WaitTOF(); WaitTOF(); Delay(20);
    copper=observe(probe);
    puts("Phase 2: Copper writes AUD1VOL=0; physical analog tone should stop.");
    puts("Current HDMI mirror is expected to keep playing the previous tone.");
    printf("Physical ADKCONR: before=%04x after=%04x (ATVOL0 must change 0->1).\n",
           (unsigned)baseline,(unsigned)copper);
    Delay(150);
    if (!(baseline&1) && (copper&1)) rc=0;
    else puts("Copper execution not established; result inconclusive.");
done:
    /* Retire the Copper list before touching the registers it controls. */
    if (screen) {
        CloseScreen(screen);
        WaitTOF(); WaitTOF();
    }
    if (ucl) { /* allocated but not installed: use library list cleanup */
        struct ViewPort vp;
        memset(&vp,0,sizeof(vp)); vp.UCopIns=ucl;
        FreeVPortCopLists(&vp);
    }
    if (opened) {
        REG(0xb8)=0; REG(0x096)=3; REG(0x09e)=0x0033;
        Delay(2); REG(0x09c)=0x0180;
        if (!oldmaster) REG(0x096)=0x0200;
        io->ioa_Request.io_Command=CMD_RESET;
        io->ioa_Request.io_Flags=0;
        if (DoIO((struct IORequest *)io)) rc=20;
        io->ioa_Request.io_Command=ADCMD_FREE;
        io->ioa_Request.io_Flags=0;
        if (DoIO((struct IORequest *)io)) rc=20;
        CloseDevice((struct IORequest *)io);
    }
    if (wave) FreeMem(wave,WAVEBYTES);
    if (io) DeleteIORequest((struct IORequest *)io);
    if (port) DeleteMsgPort(port);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    return rc;
}
