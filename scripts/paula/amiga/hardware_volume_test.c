/* AI-generated Stage 7D hardware smoke test; documentation/paula.md.
 * Run from CLI, with other audio stopped and listening volume low.
 * A right-channel DMA carrier continues while CPU writes change AUD1VOL.
 * Slow steps and DOS-tick gating are audible smoke tests, not cycle timing.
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
static const BYTE waveform[WAVEBYTES] = {
    0,12,24,35,45,53,59,63,64,63,59,53,45,35,24,12,
    0,-12,-24,-35,-45,-53,-59,-63,-64,-63,-59,-53,-45,-35,-24,-12
};
int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOAudio *io = NULL;
    BYTE *wave = NULL;
    UBYTE mask = 3;
    UWORD oldmaster;
    int i, rc = 20;
    static const UWORD levels[] = {0,1,16,32,48,63,64,127,0x80,0x90,0};
    if (!port) return 20;
    io = (struct IOAudio *)CreateIORequest(port, sizeof(*io));
    if (!io) goto done;
    wave = AllocMem(WAVEBYTES, MEMF_CHIP);
    if (!wave) goto done;
    memcpy(wave,waveform,WAVEBYTES);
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
    REG(0xa8)=0;
    REG(0x09e)=0x0033; /* clear attachment involving the carrier */
    Delay(2);
    REG(0xb0)=(UWORD)((ULONG)wave >> 16);
    REG(0xb2)=(UWORD)(ULONG)wave;
    REG(0xb4)=WAVEBYTES/2;
    REG(0xb6)=222; REG(0xb8)=0;
    REG(0x096)=0x8202;
    puts("Right only: ascending volume steps; 64 and 127 must match.");
    puts("0x80 is silent; 0x90 matches volume 16.");
    for (i=0;i<(int)(sizeof(levels)/sizeof(levels[0]));++i) {
        printf("AUD1VOL = %u\n",(unsigned)levels[i]);
        REG(0xb8)=levels[i]; Delay(50);
    }
    puts("25 Hz nominal volume gating, then silence.");
    for (i=0;i<100;++i) {
        REG(0xb8)=64; Delay(1);
        REG(0xb8)=0; Delay(1);
    }
    REG(0xb8)=0; REG(0x096)=3;
    Delay(2);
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
    if (wave) FreeMem(wave,WAVEBYTES);
    if (io) DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return rc;
}
