/* AI-assisted CM5-D2 guest smoke test. Only touches allocated Chip RAM. */
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include "paula_host.h"
#define P(i) (PAULA_GUEST_PROBE[(i)])
static int load(uint32_t addr)
{
    P(PC2_COMMAND)=PC2_LOAD|addr;
    for (unsigned i=0;i<100;++i) {
        uint32_t state=P(PC2_STATUS);
        if (state==PC2_READY) return 1;
        if (state!=PC2_PENDING) break;
        Delay(1);
    }
    printf("Load %08lx failed, status=%lu\n",(unsigned long)addr,
           (unsigned long)P(PC2_STATUS));
    return 0;
}
static uint32_t cached(unsigned offset)
{
    P(PC2_SELECT)=offset;
    return P(PC2_DATA);
}
static uint32_t pattern(unsigned i) { return 0x89abcdefu^(i*0x01020305u); }
int main(void)
{
    if (!host_advertises_cm5_capture()) {
        puts("CM5 cache diagnostic capability absent; no probe access.");
        return 20;
    }
    if (P(PP_MAGIC)!=PAULA_PROBE_MAGIC || P(PP_VERSION)!=PAULA_PROBE_VERSION ||
        P(PP_WORDS)!=PAULA_PROBE_WORDS || P(PC2_MAGIC)!=PC2_SIGNATURE ||
        P(PP_FLAGS)!=PP_FLAG_ARMED) {
        puts("CM5-D2 cache diagnostic unavailable or not armed.");
        return 20;
    }
    void *allocation=AllocMem(768,MEMF_CHIP|MEMF_PUBLIC);
    uint32_t addr=((uint32_t)(uintptr_t)allocation+255u)&~255u;
    if (!allocation || addr<256 || addr>0x200000u-512u) {
        if (allocation) FreeMem(allocation,768);
        puts("No suitable aligned Chip RAM."); return 20;
    }
    volatile uint32_t *p=(volatile uint32_t *)(uintptr_t)addr;
    uint32_t fetches=P(PP_CACHE_FETCHES), stale=P(PP_CACHE_STALE);
    uint32_t ready=P(PP_CACHE_READY), writes=P(PP_CACHE_WRITE_BYTES);
    int ok=1;
    for (unsigned i=0;i<128;++i) p[i]=pattern(i);
    /* Do not read physical RAM before requesting the baseline. */
    for (unsigned page=0;page<2;++page) {
        if (!load(addr+page*256u)) { ok=0; goto cleanup; }
        for (unsigned i=0;i<64;++i)
            if (cached(i*4u)!=pattern(i+page*64u)) { ok=0; goto cleanup; }
    }
    volatile UBYTE *bytes=(volatile UBYTE *)p;
    bytes[1]=0x12;
    *(volatile UWORD *)(bytes+2)=0x3456;
    p[1]=0x11223344;
    *(volatile UWORD *)(bytes+254)=0x5678;
    *(volatile UWORD *)(bytes+256)=0x9abc;
    if (!load(addr) || cached(0)!=0x89123456u || cached(4)!=0x11223344u ||
        cached(252)!=((pattern(63)&0xffff0000u)|0x5678u) ||
        !load(addr+256u) || cached(0)!=(0x9abc0000u|(pattern(64)&0xffffu)))
        ok=0;
    if (P(PP_CACHE_FETCHES)-fetches!=2u || P(PP_CACHE_WRITE_BYTES)-writes!=11u)
        ok=0;
    P(PC2_COMMAND)=PC2_DROP|addr;
    if (!load(addr) || cached(0)!=0x89123456u) ok=0;
    if (p[0]!=0x89123456u || p[1]!=0x11223344u ||
        p[63]!=((pattern(63)&0xffff0000u)|0x5678u) ||
        p[64]!=(0x9abc0000u|(pattern(64)&0xffffu))) ok=0;
cleanup:
    /* Cancel any outstanding request before freeing the pages. */
    P(PC2_COMMAND)=PC2_DROP|addr;
    P(PC2_COMMAND)=PC2_DROP|(addr+256u);
    printf("Fetches=%lu write bytes=%lu stale=%lu pending=%lu ready=%lu frames=%lu\n",
        (unsigned long)(P(PP_CACHE_FETCHES)-fetches),
        (unsigned long)(P(PP_CACHE_WRITE_BYTES)-writes),
        (unsigned long)(P(PP_CACHE_STALE)-stale),
        (unsigned long)P(PP_CACHE_PENDING),(unsigned long)P(PP_CACHE_READY),
        (unsigned long)P(PP_RENDER_FRAMES));
    if (P(PP_CACHE_FETCHES)-fetches!=3u || P(PP_CACHE_STALE)!=stale ||
        P(PP_CACHE_PENDING) || P(PP_CACHE_READY)!=ready || P(PP_RENDER_FRAMES))
        ok=0;
    FreeMem(allocation,768);
    puts(ok?"CM5-D2 CACHE PASS":"CM5-D2 CACHE FAIL");
    return ok?0:20;
}
