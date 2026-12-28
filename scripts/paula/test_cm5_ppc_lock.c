/* AI-assisted CM5-P2: real cache transaction, deterministic guest-bus
 * handoff model. No actual PPC execution or physical bus timing is exercised. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "paula_capture.h"
#include "paula_probe.h"

static uint8_t physical[PAULA_MIRROR_CHIP_LIMIT];
static unsigned ppc, held, acquires, releases, reads, fail, stop_on_acquire;
static unsigned before_claim, after_read, deferred;
static unsigned ready_before, check_ready;
static uint32_t last_read;
static uint64_t ticks;

uint64_t paula_mirror_host_ticks(void) { return ticks; }
int paula_host_ppc_enabled(void) { return ppc; }

static void guest_write(uint32_t addr, uint32_t word)
{
    assert(!held); /* guest owns the same ticket, not the refill */
    for (unsigned i=0; i<4; ++i)
        physical[addr+i]=(uint8_t)(word>>(24-8*i));
    paula_capture_access(addr,word,0,4);
}
void paula_host_bus_lock(void)
{
    assert(ppc && !held);
    /* Model a preceding PPC ticket completing just before ours. */
    if (before_claim) {
        guest_write(0x100,0x12345678);
        before_claim=0;
    }
    held=1;
    ++acquires;
    ready_before=paula_mirror_pages_ready();
    if (stop_on_acquire) paula_cm5_mirror_disable();
}
void paula_host_bus_unlock(void)
{
    assert(held && ppc);
    assert(!(paula_probe_get(PP_FLAGS)&PP_FLAG_CACHE_WORKER));
    if (check_ready) {
        /* A waiter must not enter until ready metadata and counters are
         * visible; its write must update a ready page, not a loading one. */
        assert(paula_mirror_pages_ready()==ready_before+1);
        assert(paula_probe_get(PP_CACHE_READY)==ready_before+1);
        assert(paula_probe_get(PP_CACHE_PENDING)==0);
        check_ready=0;
    }
    held=0;
    ++releases;
    if (deferred) {
        ticks=20;
        guest_write(0x100,0xabcdef01);
        deferred=0;
    }
}
int paula_cm5_host_read_page(uint32_t addr,uint8_t *page)
{
    assert(held==ppc);
    assert(paula_probe_get(PP_FLAGS)&PP_FLAG_CACHE_WORKER);
    last_read=addr;
    ++reads;
    memcpy(page,physical+addr,fail?16:256);
    /* At this point page_data contains the old bytes, but publication has
     * not happened. Model the PPC writer waiting for the bus ticket. */
    if (after_read) {
        assert(held && addr==0x100 && !deferred);
        assert(physical[addr]==0x12);
        deferred=1;
        after_read=0;
        check_ready=1;
    }
    return !fail;
}
static void reset(void)
{
    assert(!held);
    assert(paula_probe_init(0,0));
    assert(paula_mirror_enable(malloc));
    ticks=10;
}
static void service(void)
{
    unsigned a=acquires,r=releases;
    int pending=paula_mirror_service_pending();
    paula_mirror_service();
    assert(!held && acquires==releases);
    assert(acquires==a+(ppc && pending));
    assert(releases==r+(ppc && pending));
}
static void load(uint32_t addr)
{
    paula_mirror_prefetch(addr,1);
    service();
}
int main(void)
{
    reset();
    /* Baseline fast path: no lock on idle or active no-PPC refill. */
    service();
    load(0x800);
    assert(reads==1 && !acquires && paula_mirror_pages_ready()==1);

    reset();
    ppc=1;
    service(); /* idle does not acquire a ticket */
    before_claim=after_read=1;
    load(0x100);
    assert(!before_claim && !after_read && !deferred);
    assert(paula_probe_get(PP_CACHE_WRITE_BYTES)==4);
    assert(paula_probe_get(PP_HISTORY_QUEUED_BYTES)==4);
    /* The initial cache image contains the preceding writer's bytes.
     * The queued writer is replayed only at its subsequent timestamp. */
    assert(paula_history_advance(10));
    assert(paula_mirror_read_byte(0x100)==0x12);
    assert(paula_mirror_read_byte(0x103)==0x78);
    assert(paula_history_advance(20));
    assert(paula_mirror_read_byte(0x100)==0xab);
    assert(paula_mirror_read_byte(0x103)==0x01);
    /* A post-publication write spanning two ready pages preserves history. */
    load(0x200);
    ticks=30;
    guest_write(0x1fe,0x11223344);
    assert(paula_history_advance(30));
    assert(paula_mirror_read_byte(0x1fe)==0x11);
    assert(paula_mirror_read_byte(0x1ff)==0x22);
    assert(paula_mirror_read_byte(0x200)==0x33);
    assert(paula_mirror_read_byte(0x201)==0x44);

    reset();
    /* Timeout must release lock and not publish partial page; retry. */
    fail=1;
    load(0x300);
    assert(!paula_mirror_pages_ready() && !paula_mirror_service_pending());
    assert(paula_probe_get(PP_CACHE_STALE)==1);
    fail=0;
    load(0x300);
    assert(paula_mirror_pages_ready()==1);

    /* Demand queue wins over early prefetch, only one page per ticket. */
    reset();
    paula_mirror_capture(0xdff0a0,0,2);
    paula_mirror_capture(0xdff0a2,0x400,2);
    paula_mirror_capture(0xdff0a4,128,2);
    assert(paula_probe_get(PP_EARLY_REQUESTS)==1);
    paula_mirror_prefetch(0x600,1);
    service();
    assert(last_read==0x600 && paula_mirror_service_pending());
    service();
    assert(last_read==0x400 && !paula_mirror_service_pending());

    reset();
    /* Ticket acquired but capture stopped while waiting: no read. */
    stop_on_acquire=1;
    unsigned n=reads;
    load(0x700);
    assert(reads==n && !paula_mirror_service_pending());
    stop_on_acquire=0;
    service();

    reset();
    /* Repeated invalidation/refill across a complete demand queue wrap. */
    for (unsigned i=0;i<8193u;++i) {
        paula_mirror_invalidate(0x800,1);
        load(0x800);
        assert(paula_mirror_pages_ready()==1);
    }
    assert(paula_probe_get(PP_CACHE_FETCHES)==8193u);
    assert(!paula_probe_get(PP_HISTORY_FAILURES));
    puts("CM5-P2: lock handoff, cache publication, delayed history, cross-page write, failure/retry, demand priority, stop and queue wrap passed");
    return 0;
}
