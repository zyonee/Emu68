/* AI-generated Stage 7F diagnostic test. Never repair delayed samples from readback. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "paula_capture.h"
#include "paula_probe.h"
static uint8_t physical[PAULA_MIRROR_CHIP_LIMIT];
static unsigned reads;
static uint64_t now=100;
uint8_t paula_mirror_host_read(uint32_t a) { ++reads; return physical[a]; }
uint64_t paula_mirror_host_ticks(void) { return now; }
static void control(unsigned v) {
    assert(paula_probe_bus_write(v,4,PAULA_PROBE_BASE+4u*PD_CONTROL));
}
static uint32_t word(unsigned rec,unsigned w) {
    assert(paula_probe_bus_write(rec*5+w,4,PAULA_PROBE_BASE+4u*PD_SELECT));
    return paula_probe_get(PD_DATA);
}
static void expect(unsigned rec,unsigned address,unsigned cache,unsigned phys) {
    assert(word(rec,2)==PD_READBACK_CHIP && word(rec,3)==address);
    assert(word(rec,4)==((cache<<8)|phys));
}
int main(void) {
    assert(paula_probe_init(0,0));
    paula_mirror_observe_chip_read(0,0,0,2); /* disabled */
    assert(paula_mirror_enable(malloc));
    memset(physical,0x55,sizeof(physical));
    control(1);
    paula_mirror_observe_chip_read(0x100,0,0,2); /* missing */
    paula_mirror_prefetch(0x100,1);
    paula_mirror_observe_chip_read(0x100,0,0,2); /* queued */
    assert(!paula_probe_get(PD_COUNT0));
    paula_mirror_service();
    assert(reads==256);
    assert(paula_history_advance(now));
    assert(paula_mirror_read_byte(0x100)==0x55);
    /* A CPU write updates the live view now, while replay remains older. */
    now=200; physical[0x100]=0x66;
    paula_capture_access(0x100,0x66,0,1);
    paula_mirror_observe_chip_read(0x100,0x66,0,1);
    assert(paula_mirror_read_byte(0x100)==0x55);
    assert(!paula_probe_get(PD_COUNT0));
    assert(paula_history_advance(now));
    assert(paula_mirror_read_byte(0x100)==0x66);
    /* Simulate a non-CPU writer, without calling the write hook. */
    physical[0x100]=0x77;
    unsigned pending=paula_mirror_pending(), captured=paula_mirror_captured();
    unsigned queued=paula_probe_get(PP_HISTORY_QUEUED_BYTES);
    unsigned applied=paula_probe_get(PP_HISTORY_APPLIED_BYTES);
    unsigned invalidations=paula_probe_get(PP_CACHE_INVALIDATIONS);
    unsigned fetches=paula_probe_get(PP_CACHE_FETCHES);
    paula_mirror_observe_chip_read(0x100,0x7755,0,2);
    assert(paula_mirror_read_byte(0x100)==0x66); /* no repair */
    /* Big-endian order, each supported width, missing-page exclusion. */
    paula_mirror_observe_chip_read(0x110,0x56,0,1);
    paula_mirror_observe_chip_read(0x112,0x55565555,0,4);
    paula_mirror_observe_chip_read(0x118,0x5555555555555655ULL,0,8);
    paula_mirror_observe_chip_read(0x120,0x5555555555555556ULL,0x5655555555555555ULL,16);
    paula_mirror_observe_chip_read(0x1ff,0x5600,0,2);
    assert(paula_probe_get(PD_COUNT0)==7);
    control(0);
    expect(0,0x100,0x66,0x77);
    expect(1,0x110,0x55,0x56); expect(2,0x113,0x55,0x56);
    expect(3,0x11e,0x55,0x56); expect(4,0x127,0x55,0x56);
    expect(5,0x128,0x55,0x56); expect(6,0x1ff,0x55,0x56);
    assert(paula_probe_get(PD_COUNT0)==7);
    control(1);
    paula_mirror_observe_chip_read(0x100,0,0,3);
    paula_mirror_observe_chip_read(0x1fffff,0,0,2);
    paula_mirror_observe_chip_read(0x200000,0,0,1);
    assert(paula_probe_get(PD_COUNT0)==0);
    assert(reads==256 && pending==paula_mirror_pending() && captured==paula_mirror_captured());
    assert(queued==paula_probe_get(PP_HISTORY_QUEUED_BYTES));
    assert(applied==paula_probe_get(PP_HISTORY_APPLIED_BYTES));
    assert(invalidations==paula_probe_get(PP_CACHE_INVALIDATIONS));
    assert(fetches==paula_probe_get(PP_CACHE_FETCHES));
    control(0);
    paula_mirror_observe_chip_read(0x100,0,0,1);
    assert(paula_probe_get(PD_COUNT0)==0);
    /* Ordinary CPU repair restores live comparison and delayed history. */
    physical[0x100]=0x77; now=300;
    paula_capture_access(0x100,0x77,0,1);
    control(1);
    paula_mirror_observe_chip_read(0x100,0x77,0,1);
    assert(!paula_probe_get(PD_COUNT0));
    assert(paula_mirror_read_byte(0x100)==0x66);
    assert(paula_history_advance(now));
    assert(paula_mirror_read_byte(0x100)==0x77);
    paula_mirror_invalidate(0x100,1);
    paula_mirror_observe_chip_read(0x100,0,0,1);
    assert(!paula_probe_get(PD_COUNT0));
    control(0);
    puts("Chip RAM observation: ready-only, all widths, delayed/live separation, no repair or extra bus transactions passed");
    return 0;
}
