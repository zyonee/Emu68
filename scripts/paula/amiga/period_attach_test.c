/* AI-generated Stage 7C hardware smoke test; documentation/paula.md.
 * Run from CLI, with all other audio stopped and listening volume low.
 * Allocates channels 0/1 and Chip RAM via Exec/audio.device. The carrier
 * is a DMA sine wave on channel 1 (right). Channel 0 first receives CPU
 * period words, then DMA period words, then interleaved volume/period
 * DMA words. No busy waits. CPU-fed combined is covered by host tests.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <exec/memory.h>
#include <devices/audio.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>
#define REG(o) (*(volatile UWORD *)(0xdff000UL + (o)))
#define WAVEBYTES 32
#define ENVWORDS 96
static const BYTE waveform[WAVEBYTES] = {
    0,12,24,35,45,53,59,63,64,63,59,53,45,35,24,12,
    0,-12,-24,-35,-45,-53,-59,-63,-64,-63,-59,-53,-45,-35,-24,-12
};
static void point(unsigned ch, const void *p, UWORD words)
{
    ULONG address = (ULONG)p;
    REG(0xa0+16*ch) = (UWORD)(address >> 16);
    REG(0xa2+16*ch) = (UWORD)address;
    REG(0xa4+16*ch) = words;
}
int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOAudio *io = NULL;
    UBYTE mask = 3;
    BYTE *wave = NULL;
    UWORD *env = NULL;
    int i, rc = 20;
    UWORD oldmaster;
    static const UWORD periods[] = {888,444,222,444};
    static const UWORD levels[] = {16,48,16,48};
    if (!port) return 20;
    io = (struct IOAudio *)CreateIORequest(port, sizeof(*io));
    if (!io) goto done;
    wave = AllocMem(WAVEBYTES, MEMF_CHIP);
    env = AllocMem(ENVWORDS*sizeof(*env), MEMF_CHIP);
    if (!wave || !env) goto done;
    memcpy(wave,waveform,WAVEBYTES);
    /* Four groups of twelve period words, about 0.44 s/group on PAL. */
    for (i=0;i<48;++i) env[i] = periods[i/12];
    io->ioa_Request.io_Message.mn_Node.ln_Pri = 127;
    io->ioa_Request.io_Flags = ADIOF_NOWAIT;
    io->ioa_AllocKey = 0;
    io->ioa_Data = &mask;
    io->ioa_Length = 1;
    if (OpenDevice("audio.device",0,(struct IORequest *)io,0)) {
        puts("Could not allocate audio channels 0 and 1."); goto done;
    }
    oldmaster = REG(0x002)&0x0200;
    REG(0x096)=3; REG(0x09a)=0x0180; REG(0x09c)=0x0180;
    REG(0x09e)=0x0033;
    Delay(2);
    point(1,wave,WAVEBYTES/2);
    REG(0xb6)=888; REG(0xb8)=24;
    REG(0xa6)=2000; REG(0xa8)=0;
    REG(0x09e)=0x8010; /* ATPER0 -> AUD1PER */
    REG(0x096)=0x8202; /* carrier DMA only */
    puts("1. CPU period attachment: low, middle, high, middle (right).");
    for (i=0;i<4;++i) {
        REG(0x09c)=0x0080;
        REG(0xaa)=periods[i];
        Delay(30);
    }
    puts("2. DMA period attachment: same pitch steps, repeated.");
    point(0,env,48);
    REG(0xa6)=65535;
    REG(0x096)=0x8001;
    Delay(250);
    REG(0x096)=1; Delay(3); /* settle outstanding DMA before rewriting */
    REG(0x09e)=0x0010;
    REG(0xb8)=0; Delay(5);
    /* Four groups of twelve volume/period pairs. Combined mode consumes
     * one word per source period, so each group still lasts about 0.44 s. */
    for (i=0;i<ENVWORDS;i+=2) {
        env[i]=levels[i/24]; env[i+1]=periods[i/24];
    }
    point(0,env,ENVWORDS);
    REG(0xa6)=65535; REG(0xb6)=888; REG(0xb8)=16;
    REG(0x09e)=0x8011; /* ATVOL0 + ATPER0 */
    REG(0x09c)=0x0080;
    REG(0x096)=0x8001;
    puts("3. Combined DMA: quiet low, loud middle, quiet high, loud middle.");
    Delay(250);
    REG(0x096)=1; Delay(3);
    REG(0x09e)=0x0011;
    REG(0xb6)=444; REG(0xb8)=24;
    puts("4. Attachment off: steady middle pitch, then silence.");
    Delay(50);
    REG(0xb8)=0; REG(0x096)=3;
    Delay(2); /* allow outstanding physical DMA to settle */
    REG(0x09c)=0x0180;
    if (!oldmaster) REG(0x096)=0x0200;
    rc=0;
    io->ioa_Request.io_Command=CMD_RESET;
    io->ioa_Request.io_Flags=0;
    if (DoIO((struct IORequest *)io)) rc=20;
    io->ioa_Request.io_Command=ADCMD_FREE;
    io->ioa_Request.io_Flags=0;
    if (DoIO((struct IORequest *)io)) rc=20;
    CloseDevice((struct IORequest *)io);
done:
    if (env) FreeMem(env,ENVWORDS*sizeof(*env));
    if (wave) FreeMem(wave,WAVEBYTES);
    if (io) DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return rc;
}
