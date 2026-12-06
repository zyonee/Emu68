/* AI-generated Stage 8B hardware smoke test; documentation/paula.md.
 * CPU-fed pulse trains, timer.device E-clock pacing, no interrupt masking
 * beyond the allocated audio channels. Not a calibrated timing measurement.
 * Run from CLI, with other audio stopped and listening level low.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <devices/audio.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <stdio.h>

#define REG(o) (*(volatile UWORD *)(0xdff000UL + (o)))
struct Device *TimerBase;

static ULONG stamp(void)
{
    struct EClockVal t;
    ReadEClock(&t);
    return t.ev_lo;
}

/* Start each word at least one requested spacing after the previous word.
 * Do not catch up with back-to-back writes after scheduling interruptions. */
static int pulses(UWORD period, ULONG spacing)
{
    ULONG previous, elapsed, minimum=~0UL, maximum=0, late=0;
    unsigned i;
    REG(0xb6)=period; REG(0xb8)=16;
    previous=stamp();
    for (i=0;i<2000;++i) {
        unsigned polls=0;
        do {
            elapsed=stamp()-previous;
            if (++polls>=100000UL) {
                REG(0xb8)=0;
                puts("E-clock wait exceeded safety limit.");
                return 0;
            }
        } while (elapsed<spacing);
        REG(0x09c)=0x0100;
        REG(0xba)=0x4000;  /* +64 high byte, zero low byte */
        {
            ULONG now=stamp();
            elapsed=now-previous;
            previous=now;
        }
        if (elapsed<minimum) minimum=elapsed;
        if (elapsed>maximum) maximum=elapsed;
        if (elapsed>spacing+spacing/4) ++late;
    }
    REG(0xb8)=0;
    Delay(15);
    printf("Period %u: 2000 pulses, measured spacing %lu..%lu E-clock ticks; %lu late intervals.\n",
           (unsigned)period,(unsigned long)minimum,(unsigned long)maximum,(unsigned long)late);
    return 1;
}

int main(void)
{
    struct MsgPort *port=CreateMsgPort();
    struct timerequest *timer=NULL;
    struct IOAudio *io=NULL;
    struct EClockVal now;
    ULONG freq;
    UBYTE mask=3;
    int timer_open=0,rc=20;
    if (!port) return 20;
    timer=(struct timerequest *)CreateIORequest(port,sizeof(*timer));
    io=(struct IOAudio *)CreateIORequest(port,sizeof(*io));
    if (!timer || !io) goto done;
    if (OpenDevice(TIMERNAME,UNIT_MICROHZ,(struct IORequest *)timer,0)) {
        puts("Could not open timer.device."); goto done;
    }
    timer_open=1; TimerBase=timer->tr_node.io_Device;
    freq=ReadEClock(&now);
    if (freq<100000UL || freq>10000000UL) {
        puts("Unexpected E-clock rate."); goto done;
    }
    io->ioa_Request.io_Message.mn_Node.ln_Pri=127;
    io->ioa_Request.io_Flags=ADIOF_NOWAIT;
    io->ioa_AllocKey=0;
    io->ioa_Data=&mask;
    io->ioa_Length=1;
    if (OpenDevice("audio.device",0,(struct IORequest *)io,0)) {
        puts("Could not allocate audio channels 0 and 1."); goto done;
    }
    REG(0x096)=3; REG(0x09a)=0x0180; REG(0x09c)=0x0180;
    REG(0x09e)=0x0033; REG(0xa8)=0; REG(0xb8)=0;
    Delay(2);
    printf("E-clock %lu Hz. Right only: two nominal 2 kHz pulse trains.\n",(unsigned long)freq);
    puts("First narrow pulses, then twice the pulse width, with a silent gap.");
    if (pulses(124,(freq+1000)/2000) && pulses(248,(freq+1000)/2000)) rc=0;
    REG(0xb8)=0; REG(0x096)=3; REG(0x09c)=0x0180;
    io->ioa_Request.io_Command=CMD_RESET;
    io->ioa_Request.io_Flags=0;
    if (DoIO((struct IORequest *)io)) rc=20;
    io->ioa_Request.io_Command=ADCMD_FREE;
    io->ioa_Request.io_Flags=0;
    if (DoIO((struct IORequest *)io)) rc=20;
    CloseDevice((struct IORequest *)io);
done:
    if (timer_open) CloseDevice((struct IORequest *)timer);
    if (timer) DeleteIORequest((struct IORequest *)timer);
    if (io) DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return rc;
}
