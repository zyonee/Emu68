/* AI-generated Stage 8A hardware smoke test; documentation/paula.md.
 * Run from CLI with other audio stopped and listening level low.
 * The DC tests are low amplitude; a listening test alone cannot verify DC
 * rejection because the HDMI receiver/speakers may also be AC-coupled.
 * Use analog=a1200, filter=off, nearest for the initial test.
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
static const BYTE sine[WAVEBYTES]={
    0,12,24,35,45,53,59,63,64,63,59,53,45,35,24,12,
    0,-12,-24,-35,-45,-53,-59,-63,-64,-63,-59,-53,-45,-35,-24,-12
};
static void hold(UWORD data)
{
    REG(0x09c)=0x0100; /* clear AUD1 interrupt before each new word */
    REG(0xba)=data;
    Delay(50);
}
static void tone(unsigned ch, const BYTE *wave, UWORD period)
{
    unsigned base=0xa0+16*ch;
    REG(0x096)=1u<<ch; REG(base+8)=0;
    Delay(2);
    REG(base)=(UWORD)((ULONG)wave>>16);
    REG(base+2)=(UWORD)(ULONG)wave;
    REG(base+4)=WAVEBYTES/2;
    REG(base+6)=period; REG(base+8)=24;
    REG(0x096)=0x8200u|(1u<<ch);
    Delay(100);
    REG(base+8)=0; REG(0x096)=1u<<ch;
    Delay(15);
}
int main(void)
{
    struct MsgPort *port=CreateMsgPort();
    struct IOAudio *io=NULL;
    BYTE *wave=NULL;
    UBYTE mask=3;
    UWORD oldmaster;
    int i,rc=20;
    if (!port) return 20;
    io=(struct IOAudio *)CreateIORequest(port,sizeof(*io));
    if (!io) goto done;
    wave=AllocMem(2*WAVEBYTES,MEMF_CHIP);
    if (!wave) goto done;
    memcpy(wave,sine,WAVEBYTES);
    for (i=0;i<WAVEBYTES;++i) wave[WAVEBYTES+i]=(i&1)?-32:32;
    io->ioa_Request.io_Message.mn_Node.ln_Pri=127;
    io->ioa_Request.io_Flags=ADIOF_NOWAIT;
    io->ioa_AllocKey=0;
    io->ioa_Data=&mask;
    io->ioa_Length=1;
    if (OpenDevice("audio.device",0,(struct IORequest *)io,0)) {
        puts("Could not allocate audio channels 0 and 1."); goto done;
    }
    oldmaster=REG(0x002)&0x0200;
    REG(0x096)=3; REG(0x09a)=0x0180; REG(0x09c)=0x0180;
    REG(0x09e)=0x0033;
    REG(0xa8)=0; REG(0xb8)=0;
    Delay(2);
    puts("Right: three low-amplitude DAC steps (+32, -32, 0), each held for 50 ticks.");
    puts("With AC coupling each step must decay to zero; only transients may be audible.");
    REG(0xb6)=1000; REG(0xb8)=16;
    hold(0x2020); hold(0xe0e0); hold(0x0000);
    REG(0xb8)=0;
    puts("Right: approximately 500 Hz steady tone (PAL).");
    tone(1,wave,222);
    puts("Left: approximately 500 Hz steady tone (PAL).");
    tone(0,wave,222);
    puts("Right: approximately 8 kHz alternating sample tone (PAL).");
    tone(1,wave+WAVEBYTES,222);
    puts("Finished; silence.");
    REG(0xa8)=0; REG(0xb8)=0; REG(0x096)=3;
    Delay(2); REG(0x09c)=0x0180;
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
    if (wave) FreeMem(wave,2*WAVEBYTES);
    if (io) DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return rc;
}
