/* AI-generated CM5-D1 guest smoke test. Stop all audio software first.
 * Only uses audio channel 0, keeps its DAC muted, and frees it on exit. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <devices/audio.h>
#include <proto/exec.h>
#include <stdio.h>
#include "paula_host.h"

#define REG(o) (*(volatile UWORD *)(0xdff000UL+(o)))
#define P(i) (PAULA_GUEST_PROBE[(i)])
struct record { uint32_t kind, a, b; };

static uint32_t field(unsigned rec,unsigned w)
{
    P(PD_SELECT)=rec*5u+w;
    return P(PD_DATA);
}

int main(void)
{
    int rc=20;
    if (!host_advertises_cm5_capture()) {
        puts("CM5-D1 capability absent; no probe access attempted.");
        return 20;
    }
    if (P(PP_MAGIC)!=PAULA_PROBE_MAGIC || P(PP_VERSION)!=PAULA_PROBE_VERSION ||
        P(PP_WORDS)!=PAULA_PROBE_WORDS || P(PD_MAGIC)!=PD_SIGNATURE ||
        P(PP_FLAGS)!=PP_FLAG_ARMED) {
        puts("CM5-D1 probe not armed (check PPC/configuration).");
        return 20;
    }
    volatile UBYTE *chip=AllocMem(64,MEMF_CHIP|MEMF_PUBLIC);
    uint32_t addr=(uint32_t)(uintptr_t)chip;
    if (!chip || (addr&3u) || addr>0x200000u-64u) {
        puts("No aligned Chip RAM below 2 MiB.");
        if (chip) FreeMem((APTR)chip,64);
        return 20;
    }
    struct MsgPort *port=CreateMsgPort();
    struct IOAudio *io=port?(struct IOAudio *)CreateIORequest(port,sizeof(*io)):NULL;
    UBYTE mask=1;
    if (!io) goto done;
    io->ioa_Request.io_Message.mn_Node.ln_Pri=127;
    io->ioa_Request.io_Flags=ADIOF_NOWAIT;
    io->ioa_AllocKey=0;
    io->ioa_Data=&mask;
    io->ioa_Length=1;
    if (OpenDevice("audio.device",0,(struct IORequest *)io,0)) {
        puts("Could not allocate audio channel 0.");
        goto done;
    }
    const struct record expected[]={
        {PD_CM5_CHIP_WRITE|1,addr,0x81},
        {PD_CM5_CHIP_WRITE|2,addr+2,0x2345},
        {PD_CM5_CHIP_WRITE|4,addr+4,0x89abcdef},
        {PD_CM5_CHIP_WRITE|4,addr+8,0x01234567},
        {0xdff096,1,2}, {0xdff09a,0x80,2}, {0xdff09c,0x80,2},
        {0xdff09e,0x11,2}, {0xdff0a8,0,2},
        {0xdff0a0,addr>>16,2}, {0xdff0a2,addr&0xffff,2},
        {0xdff0a4,8,2}, {0xdff0a6,8000,2}, {0xdff0aa,0x1357,2}
    };
    unsigned matched=0, n=0, lost=0, dropped=0, pending=0;
    unsigned before;
    Forbid();
    if (P(PD_CONTROL)) {
        Permit();
        puts("Another trace is active; stop it first.");
        goto release;
    }
    before=P(PP_DROPPED);
    P(PD_CONTROL)=1;
    if (!P(PD_CONTROL)) {
        Permit();
        puts("Unable to start trace.");
        goto release;
    }
    chip[0]=0x81;
    *(volatile UWORD *)(chip+2)=0x2345;
    *(volatile ULONG *)(chip+4)=0x89abcdef;
    *(volatile ULONG *)(chip+8)=0x01234567;
    REG(0x096)=1; REG(0x09a)=0x80; REG(0x09c)=0x80;
    REG(0x09e)=0x11; REG(0x0a8)=0;
    *(volatile ULONG *)0xdff0a0UL=addr;
    REG(0x0a4)=8; REG(0x0a6)=8000; REG(0x0aa)=0x1357;
    P(PD_CONTROL)=0;
    n=P(PD_COUNT0); lost=P(PD_LOST0);
    dropped=P(PP_DROPPED)-before; pending=P(PP_PENDING);
    Permit();
    /* The guest's own readback also checks the actual written memory. */
    int memory_ok=chip[0]==0x81 && *(volatile UWORD *)(chip+2)==0x2345 &&
        *(volatile ULONG *)(chip+4)==0x89abcdef &&
        *(volatile ULONG *)(chip+8)==0x01234567;
    unsigned total=sizeof(expected)/sizeof(*expected);
    for (unsigned i=0;i<n && i<PD_CAPACITY && matched<total;++i) {
        const struct record *r=&expected[matched];
        if (field(i,2)==r->kind && field(i,3)==r->a && field(i,4)==r->b)
            ++matched;
    }
    printf("CM5-D1: Chip=%08lx records=%lu matched=%lu/%lu\n",
           (unsigned long)addr,(unsigned long)n,(unsigned long)matched,(unsigned long)total);
    printf("Trace lost=%lu ring dropped=%lu pending=%lu memory=%s\n",
           (unsigned long)lost,(unsigned long)dropped,(unsigned long)pending,
           memory_ok?"PASS":"FAIL");
    printf("Cache fetches=%lu render frames=%lu\n",
           (unsigned long)P(PP_CACHE_FETCHES),(unsigned long)P(PP_RENDER_FRAMES));
    if (matched!=total) {
        printf("First missing: kind=%08lx a=%08lx b=%08lx\n",
               (unsigned long)expected[matched].kind,
               (unsigned long)expected[matched].a,(unsigned long)expected[matched].b);
        /* Print only the first 32 records, even if the buffer is full. */
        for (unsigned i=0;i<n && i<32;++i) {
            uint32_t kind=field(i,2), a=field(i,3), b=field(i,4);
            printf("%lu: %08lx %08lx %08lx\n",(unsigned long)i,
                   (unsigned long)kind,(unsigned long)a,(unsigned long)b);
        }
    }
    if (matched==total && n<=PD_CAPACITY && !lost && !dropped && !pending &&
        memory_ok && !P(PP_CACHE_FETCHES) && !P(PP_RENDER_FRAMES)) rc=0;
release:
    io->ioa_Request.io_Command=CMD_RESET;
    io->ioa_Request.io_Flags=0;
    if (DoIO((struct IORequest *)io)) rc=20;
    io->ioa_Request.io_Command=ADCMD_FREE;
    io->ioa_Request.io_Flags=0;
    if (DoIO((struct IORequest *)io)) rc=20;
    CloseDevice((struct IORequest *)io);
done:
    if (io) DeleteIORequest((struct IORequest *)io);
    if (port) DeleteMsgPort(port);
    FreeMem((APTR)chip,64);
    puts(rc?"CM5-D1 FAIL":"CM5-D1 PASS");
    return rc;
}
