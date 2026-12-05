/* AI-generated Stage 7F smoke test, NOT blitter coherency emulation.
 * Stop other audio; use low listening volume. PROBE only on this fork
 * with ordinary diagnostics enabled. OwnBlitter/WaitBlit protect the
 * graphics hardware, and audio.device reserves the two audio channels.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <exec/memory.h>
#include <devices/audio.h>
#include <graphics/gfxbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <stdio.h>
#include <string.h>
struct GfxBase *GfxBase;
#define REG(o) (*(volatile UWORD *)(0xdff000UL + (o)))
#define PROBE ((volatile ULONG *)0xdeadb000UL)
#define WAVEBYTES 32u
#define ALLOCBYTES 512u
static const BYTE waveform[WAVEBYTES] = {
    0,12,24,35,45,53,59,63,64,63,59,53,45,35,24,12,
    0,-12,-24,-35,-45,-53,-59,-63,-64,-63,-59,-53,-45,-35,-24,-12
};
static ULONG trace_word(ULONG rec, ULONG word)
{
    PROBE[105]=rec*5+word;
    return PROBE[106];
}
/* Capture only the explicitly requested physical buffer reads. The trace
 * comparison itself does not issue a bus read or change the sample cache. */
static int observe(volatile BYTE *wave, int zero, int probe)
{
    unsigned physical_errors=0, mismatches=0, bad_records=0;
    if (probe) {
        PROBE[102]=1;
        if (!PROBE[102]) { puts("Could not arm trace."); return 0; }
    }
    for (unsigned i=0;i<WAVEBYTES;++i) {
        BYTE actual=wave[i];
        if (actual!=(zero?0:waveform[i])) ++physical_errors;
    }
    if (probe) {
        PROBE[102]=0;
        ULONG count=PROBE[103], lost=PROBE[107];
        if (count>8192) count=8192;
        for (ULONG i=0;i<count;++i) {
            if (trace_word(i,2)!=0xc0000003UL) continue;
            ULONG a=trace_word(i,3);
            if (a<(ULONG)wave || a-(ULONG)wave>=WAVEBYTES) continue;
            ULONG b=trace_word(i,4);
            unsigned expected=(UBYTE)waveform[a-(ULONG)wave];
            if (!zero || !expected || b!=((ULONG)expected<<8)) ++bad_records;
            ++mismatches;
        }
        printf("Waveform trace: %u mismatched bytes, %lu lost records. Expected %u.\n",
               mismatches,(unsigned long)lost,zero?30u:0u);
        if (bad_records || lost || mismatches!=(zero?30u:0u)) {
            puts("Cache observation differs from expectation (or page was not ready).");
            return 0;
        }
    }
    printf("Physical waveform verification: %u incorrect bytes.\n",physical_errors);
    return physical_errors==0;
}
static void cpu_restore(volatile BYTE *wave)
{
    for (unsigned i=0;i<WAVEBYTES;++i) wave[i]=waveform[i];
}
static int blitter_clear(volatile BYTE *wave)
{
    OwnBlitter();
    WaitBlit();
    /* Do not alter the OS's blitter DMA configuration. */
    if ((REG(0x002)&0x0240)!=0x0240) { DisownBlitter(); return 0; }
    REG(0x040)=0x0100; /* BLTCON0: D only, zero minterm */
    REG(0x042)=0;      /* BLTCON1: ascending block mode */
    REG(0x044)=0xffff; REG(0x046)=0xffff;
    REG(0x054)=(UWORD)((ULONG)wave>>16); REG(0x056)=(UWORD)(ULONG)wave;
    REG(0x066)=0;      /* BLTDMOD */
    REG(0x058)=64+WAVEBYTES/2; /* one row of 16 words, starts blit */
    WaitBlit();
    DisownBlitter();
    return 1;
}
int main(int argc,char **argv)
{
    struct MsgPort *port=NULL;
    struct IOAudio *io=NULL;
    BYTE *allocation=NULL;
    volatile BYTE *wave=NULL;
    UBYTE mask=3;
    UWORD oldmaster=0;
    int opened=0, rc=20, probe=0, baseline, cleared, restored;
    if (argc==2 && !strcmp(argv[1],"PROBE")) probe=1;
    else if (argc!=1) { puts("Usage: PaulaBlitterTest [PROBE]"); return 20; }
    if (probe && (PROBE[0]!=0x5041554cUL || PROBE[101]!=0x50444934UL || PROBE[102])) {
        puts("Requires this fork with normal diagnostics enabled and no active trace.");
        return 20;
    }
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",36);
    if (!GfxBase) goto done;
    port=CreateMsgPort();
    if (!port) goto done;
    io=(struct IOAudio *)CreateIORequest(port,sizeof(*io));
    if (!io) goto done;
    allocation=AllocMem(ALLOCBYTES,MEMF_CHIP);
    if (!allocation) goto done;
    wave=(volatile BYTE *)(((ULONG)allocation+255UL)&~255UL);
    if ((ULONG)wave>0x200000UL-WAVEBYTES) {
        puts("Waveform outside supported Chip RAM range."); goto done;
    }
    cpu_restore(wave);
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
    Delay(2);
    REG(0xb0)=(UWORD)((ULONG)wave>>16); REG(0xb2)=(UWORD)(ULONG)wave;
    REG(0xb4)=WAVEBYTES/2; REG(0xb6)=222; REG(0xb8)=32;
    REG(0x096)=0x8202;
    puts("Phase 1: right-channel tone, CPU-written waveform.");
    Delay(150); /* warm the looping sample page */
    baseline=observe(wave,0,probe);
    puts("Phase 2: blitter clears waveform; analog should mute, HDMI may continue.");
    if (!blitter_clear(wave)) { puts("Blitter DMA not enabled; test skipped."); goto done; }
    cleared=observe(wave,1,probe);
    Delay(150);
    puts("Phase 3: CPU restores waveform; both outputs should play.");
    cpu_restore(wave);
    restored=observe(wave,0,probe);
    Delay(150);
    if (baseline && cleared && restored) rc=0;
done:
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
    if (allocation) FreeMem(allocation,ALLOCBYTES);
    if (io) DeleteIORequest((struct IORequest *)io);
    if (port) DeleteMsgPort(port);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    return rc;
}
