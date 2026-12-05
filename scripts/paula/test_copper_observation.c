/* AI-generated host test: physical readback is evidence, not replay data. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "paula_capture.h"
#include "paula_probe.h"
static unsigned reads;
uint8_t paula_mirror_host_read(uint32_t address) { ++reads; return (uint8_t)address; }
uint64_t paula_mirror_host_ticks(void) { return 100; }
static void control(unsigned v) {
    assert(paula_probe_bus_write(v,4,PAULA_PROBE_BASE+4u*PD_CONTROL));
}
static uint32_t word(unsigned rec,unsigned w) {
    assert(paula_probe_bus_write(rec*5+w,4,PAULA_PROBE_BASE+4u*PD_SELECT));
    return paula_probe_get(PD_DATA);
}
int main(void) {
    assert(paula_probe_init(0,0));
    control(1);
    assert(!paula_diag_active());
    paula_mirror_observe_read(0xdff002,0x20f,2);
    assert(!paula_probe_get(PD_COUNT0));
    assert(paula_mirror_enable(malloc));
    control(1);
    assert(paula_diag_active());
    /* Before a CPU write, no bit is known. */
    paula_mirror_observe_read(0xdff010,0xff,2);
    assert(!paula_probe_get(PD_COUNT0));
    control(0);
    /* Explicitly clear source 0 and set DMA master and AUD1. */
    paula_capture_access(0xdff09e,1,0,2);
    paula_capture_access(0xdff096,0x8202,0,2);
    paula_capture_access(0xdff096,1,0,2);
    unsigned pending=paula_mirror_pending(), captured=paula_mirror_captured();
    control(1);
    paula_mirror_observe_read(0xdff010,0xfe,2); /* unknown bits ignored */
    paula_mirror_observe_read(0xdff002,0xe20e,2); /* status & unknown bits */
    paula_mirror_observe_read(0xdff011,1,1);
    paula_mirror_observe_read(0xdff010,1,4);
    assert(!paula_probe_get(PD_COUNT0));
    paula_mirror_observe_read(0xdff010,1,2);
    paula_mirror_observe_read(0xdff002,0x0201,2);
    control(0);
    assert(paula_probe_get(PD_COUNT0)==2);
    assert(word(0,2)==PD_READBACK_ADK && word(0,3)==1 && word(0,4)==0x00010000u);
    assert(word(1,2)==PD_READBACK_DMA && word(1,3)==0x201 && word(1,4)==0x02030202u);
    assert(paula_mirror_pending()==pending && paula_mirror_captured()==captured && !reads);
    /* An ambiguous CPU write invalidates prior knowledge, as does reset. */
    paula_capture_access(0xdff09f,1,0,1);
    control(1);
    paula_mirror_observe_read(0xdff010,1,2);
    assert(!paula_probe_get(PD_COUNT0));
    paula_mirror_cia_seed(0,0);
    paula_mirror_observe_read(0xdff002,0,2);
    assert(!paula_probe_get(PD_COUNT0));
    control(0);
    /* Compare even when an audio replay queue is full. */
    for(unsigned i=0;i<PAULA_MIRROR_EVENT_CAPACITY;i++)
        paula_capture_access(0xdff0a6,100,0,2);
    paula_capture_access(0xdff09e,0x8002,0,2);
    assert(paula_mirror_dropped());
    control(1);
    paula_mirror_observe_read(0xdff010,2,2);
    assert(!paula_probe_get(PD_COUNT0));
    paula_mirror_observe_read(0xdff010,0,2);
    control(0);
    assert(paula_probe_get(PD_COUNT0)==1 && word(0,4)==0x00020002u);
    assert(!reads);
    puts("Copper readback observations: known-bit masks, set/clear, reset, byte uncertainty, queue overflow and zero replay injection passed");
    return 0;
}
