/* AI-generated hardware smoke test; see documentation/paula.md.
 * AmigaOS 2.0+ / NDK. Run from CLI with all other audio stopped.
 * Allocates channels 0 and 1 via audio.device, writes bounded CPU-fed pulses,
 * and resets/frees the channels before exiting. No interrupt busy-wait.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <devices/audio.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>

#define REG(o) (*(volatile UWORD *)(0xdff000UL + (o)))
int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOAudio *io;
    UBYTE mask = 3;
    int ch, i, rc = 20;
    if (!port) return 20;
    io = (struct IOAudio *)CreateIORequest(port, sizeof(*io));
    if (!io) { DeleteMsgPort(port); return 20; }
    /* Maximum precedence prevents channel stealing while directly touching
       hardware. Do not run alongside other audio software. */
    io->ioa_Request.io_Message.mn_Node.ln_Pri = 127;
    io->ioa_Request.io_Flags = ADIOF_NOWAIT;
    io->ioa_AllocKey = 0;
    io->ioa_Data = &mask;
    io->ioa_Length = 1;
    if (OpenDevice("audio.device", 0, (struct IORequest *)io, 0)) {
        puts("Could not allocate audio channels 0 and 1.");
        goto done;
    }
    REG(0x096) = 3;                  /* clear only DMA 0/1 */
    REG(0x09a) = 0x0180;             /* disable only their IRQ enables */
    REG(0x09c) = 0x0180;
    REG(0x09e) = 0x0033;             /* clear their attach bits */
    for (ch = 0; ch < 2; ++ch) {
        unsigned base = 0xa0 + 16 * ch;
        UWORD bit = 0x80 << ch;
        puts(ch ? "Right: CPU-fed pulses" : "Left: CPU-fed pulses");
        REG(base + 6) = 8000;
        REG(base + 8) = 16;
        for (i = 0; i < 100; ++i) {
            REG(0x09c) = bit;
            REG(base + 10) = 0x6000; /* nonzero high byte, zero low byte */
            Delay(2);               /* at least one tick between words */
        }
        REG(base + 8) = 0;
        REG(0x09c) = bit;
        Delay(10);
    }
    rc = 0;
    io->ioa_Request.io_Command = CMD_RESET;
    io->ioa_Request.io_Flags = 0;
    if (DoIO((struct IORequest *)io)) rc = 20;
    io->ioa_Request.io_Command = ADCMD_FREE;
    io->ioa_Request.io_Flags = 0;
    if (DoIO((struct IORequest *)io)) rc = 20;
    CloseDevice((struct IORequest *)io);
done:
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return rc;
}
