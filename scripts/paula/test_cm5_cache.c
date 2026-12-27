/* AI-assisted CM5-D2 probe and real mirror queue regression. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "paula_capture.h"
#include "paula_probe.h"

static uint8_t physical[PAULA_MIRROR_CHIP_LIMIT];
static unsigned calls, fail, posted;
static uint32_t posted_address, posted_value;
static void post(uint32_t address,uint32_t value)
{
    assert(!posted);
    posted=1; posted_address=address; posted_value=value;
    paula_capture_access(address,value,0,4);
}
int paula_cm5_host_read_page(uint32_t addr,uint8_t *page)
{
    ++calls;
    assert(addr>=256 && addr<=sizeof(physical)-256 && !(addr&255));
    assert(paula_probe_get(PP_FLAGS)&PP_FLAG_CACHE_WORKER);
    if (posted) {
        for (unsigned i=0;i<4;i++) physical[posted_address+i]=(uint8_t)(posted_value>>(24-8*i));
        posted=0;
    }
    memcpy(page,physical+addr,fail?16:256);
    return !fail;
}
static void put(unsigned reg,uint32_t v)
{
    assert(paula_probe_bus_write(v,4,PAULA_PROBE_BASE+4u*reg));
}
static uint32_t get(unsigned reg)
{
    uint64_t v=0,lo=0;
    assert(paula_probe_bus_read(&v,&lo,4,PAULA_PROBE_BASE+4u*reg));
    return (uint32_t)v;
}
static uint32_t word(unsigned off) { put(PC2_SELECT,off); return get(PC2_DATA); }
int main(void)
{
    assert(paula_probe_init(0,0));
    assert(get(PC2_MAGIC)==PC2_SIGNATURE);
    put(PC2_COMMAND,PC2_LOAD|0x100);
    assert(get(PC2_STATUS)==PC2_REJECTED && !paula_mirror_service_pending());
    assert(paula_mirror_enable(malloc));
    const uint32_t invalid[]={PC2_LOAD, PC2_LOAD|0x101, PC2_LOAD|0x200000,
         PC2_LOAD|0xdff000, PC2_LOAD|0x1000000, 0x30000100};
    for (unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++) {
        put(PC2_COMMAND,invalid[i]);
        assert(get(PC2_STATUS)==PC2_REJECTED && !calls && !paula_mirror_service_pending());
    }
    assert(paula_probe_bus_write(PC2_LOAD|0x100,2,PAULA_PROBE_BASE+4u*PC2_COMMAND));
    assert(!paula_mirror_service_pending());
    post(0x100,0x89abcdef);
    put(PC2_COMMAND,PC2_LOAD|0x100);
    assert(get(PC2_STATUS)==PC2_PENDING && !calls && !word(0));
    put(PC2_COMMAND,PC2_LOAD|0x200);
    assert(get(PC2_STATUS)==PC2_PENDING && get(PP_CACHE_PENDING)==1);
    paula_mirror_service();
    assert(calls==1 && !posted && get(PC2_STATUS)==PC2_READY && word(0)==0x89abcdef);
    assert(word(4)==0 && word(256)==0 && word(1)==0);
    assert(paula_mirror_read_byte(0x100)==0x89 && calls==1);
    put(PC2_COMMAND,PC2_LOAD|0x100);
    assert(get(PC2_STATUS)==PC2_READY && !paula_mirror_pending_hint());
    paula_capture_access(0x101,0x12,0,1);
    paula_capture_access(0x102,0x3456,0,2);
    assert(word(0)==0x89123456 && get(PP_CACHE_WRITE_BYTES)==3);
    put(PC2_COMMAND,PC2_LOAD|0x200);
    paula_mirror_service();
    assert(calls==2 && get(PC2_STATUS)==PC2_READY);
    paula_capture_access(0x1fe,0x11223344,0,4);
    assert(word(0)==0x33440000);
    put(PC2_COMMAND,PC2_LOAD|0x100);
    assert(word(252)==0x00001122 && get(PP_CACHE_WRITE_BYTES)==7);
    put(PC2_COMMAND,PC2_DROP|0x100);
    assert(get(PC2_STATUS)==PC2_IDLE && !word(0) && get(PP_CACHE_READY)==1);
    put(PC2_COMMAND,PC2_LOAD|0x100);
    fail=1;
    paula_mirror_service();
    assert(calls==3 && get(PC2_STATUS)==PC2_FAILED && !word(0));
    assert(get(PP_CACHE_FETCHES)==2 && get(PP_CACHE_STALE)==1 &&
           get(PP_CACHE_READY)==1 && !get(PP_CACHE_PENDING) &&
           !(get(PP_FLAGS)&PP_FLAG_CACHE_WORKER));
    fail=0;
    put(PC2_COMMAND,PC2_LOAD|0x100);
    paula_mirror_service();
    assert(calls==4 && word(0)==0x89abcdef && get(PC2_STATUS)==PC2_READY);
    put(PC2_COMMAND,PC2_LOAD|0x300);
    put(PC2_COMMAND,PC2_DROP|0x300);
    assert(!paula_mirror_service_pending() && get(PC2_STATUS)==PC2_IDLE);
    paula_mirror_service();
    assert(calls==4);
    put(PC2_COMMAND,PC2_LOAD|0x1fff00);
    paula_cm5_capture_reset();
    assert(!paula_mirror_service_pending() && get(PC2_STATUS)==PC2_IDLE &&
           !get(PP_CACHE_READY) && !get(PP_CACHE_FETCHES));
    put(PC2_COMMAND,PC2_LOAD|0x1fff00);
    paula_mirror_service();
    assert(calls==5 && get(PC2_STATUS)==PC2_READY && !word(252));
    puts("CM5-D2: request gating, posted ordering model, cache hits, cross-page write-through, failure/retry, cancellation and reset passed");
    return 0;
}
