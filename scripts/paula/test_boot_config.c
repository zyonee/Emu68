/* Host test of the actual boot configuration parser and mirror/probe gates. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "paula_boot.h"
#include "paula_probe.h"
#include "paula_mirror.h"
#include "paula_capture.h"

static const paula_boot_property absent={0}, on={0,0,1};
static unsigned reads, allocations;
static void *fail_alloc(size_t bytes) { assert(bytes>0); ++allocations; return NULL; }
static void *poison_alloc(size_t bytes) {
    ++allocations;
    void *p=malloc(bytes);
    if(p) memset(p,0xa5,bytes);
    return p;
}
uint8_t paula_mirror_host_read(uint32_t address) { ++reads; return (uint8_t)address; }
static uint64_t ticks=100;
uint64_t paula_mirror_host_ticks(void) { return ticks; }
static paula_boot_property str(const char *s) {
    return (paula_boot_property){s,(uint32_t)strlen(s)+1,1};
}
static paula_boot_property cell(uint32_t n,uint8_t b[4]) {
    b[0]=n>>24; b[1]=n>>16; b[2]=n>>8; b[3]=n;
    return (paula_boot_property){b,4,1};
}
int main(void) {
    paula_boot_config c;
    uint8_t cb[4],lb[4];
    const paula_boot_property def=cell(UINT32_MAX,cb);
    assert(!paula_boot_resolve(&c,absent,absent,absent,absent));
    assert(!c.enabled && c.core==PAULA_BOOT_DEFAULT_CORE && c.latency_ms==PAULA_BOOT_DEFAULT_LATENCY_MS && c.port==PAULA_HDMI_PORT && c.port_auto);
    assert(!paula_boot_resolve(&c,on,def,cell(UINT32_MAX,lb),str("auto")));
    assert(c.enabled && c.core==PAULA_BOOT_DEFAULT_CORE && c.latency_ms==PAULA_BOOT_DEFAULT_LATENCY_MS);
    unsigned cases=0;
    for (unsigned enable=0;enable<2;enable++)
    for (unsigned core=1;core<=3;core+=2)
    for (unsigned latency=0;latency<=50;latency++)
    for (unsigned port=0;port<3;port++) {
        assert(!paula_boot_resolve(&c,enable?on:absent,cell(core,cb),cell(latency,lb),str(port==2?"auto":port?"1":"0")));
        assert(c.enabled==enable && c.core==core && c.latency_ms==latency && c.port_auto==(port==2));
        for (int serial=0;serial<2;serial++)
        for (int ppc=0;ppc<2;ppc++)
        for (unsigned cpu=0;cpu<4;cpu++) {
            unsigned expected=(!enable || cpu!=core)?PAULA_CORE_UNAVAILABLE:
                cpu==1 && serial?PAULA_CORE_SERIAL:cpu==3 && ppc?PAULA_CORE_PPC:PAULA_CORE_READY;
            assert(paula_boot_core_state(&c,cpu,serial,ppc)==expected);
            ++cases;
        }
        for (int a=0;a<2;a++) for (int b=0;b<2;b++) {
            unsigned expected=port==2?PAULA_HDMI_PORT:port;
            if (port==2 && !(expected?b:a) && (expected?a:b)) expected^=1;
            assert(paula_boot_port(&c,a,b)==expected);
        }
    }
    for (unsigned n=0;n<6;n++) if(n!=1 && n!=3) {
        assert(paula_boot_resolve(&c,on,cell(n,cb),absent,absent)==PAULA_BOOT_BAD_CORE && !c.enabled);
        for (unsigned cpu=0;cpu<4;cpu++) assert(paula_boot_core_state(&c,cpu,0,0)==PAULA_CORE_UNAVAILABLE);
    }
    assert(paula_boot_resolve(&c,str("on"),absent,absent,absent)==PAULA_BOOT_BAD_ENABLE && !c.enabled);
    assert(paula_boot_resolve(&c,on,(paula_boot_property){cb,3,1},absent,absent)==PAULA_BOOT_BAD_CORE && !c.enabled);
    assert(paula_boot_resolve(&c,on,absent,cell(51,lb),str("2"))==(PAULA_BOOT_BAD_LATENCY|PAULA_BOOT_BAD_PORT));
    assert(c.enabled && c.latency_ms==PAULA_BOOT_DEFAULT_LATENCY_MS && c.port_auto);
    assert(paula_boot_resolve(&c,on,absent,(paula_boot_property){0,4,1},(paula_boot_property){"auto",4,1})==(PAULA_BOOT_BAD_LATENCY|PAULA_BOOT_BAD_PORT));
    /* Independent percentages, including zero and all valid pairs. */
    uint8_t vb[4],sb[4];
    assert(!paula_boot_resolve_mixer(&c,absent,absent));
    assert(c.volume==100 && c.stereo==100);
    for (unsigned v=0;v<=100;v++) for (unsigned st=0;st<=100;st++) {
        assert(!paula_boot_resolve_mixer(&c,cell(v,vb),cell(st,sb)));
        assert(c.volume==v && c.stereo==st);
    }
    assert(paula_boot_resolve_mixer(&c,cell(101,vb),cell(50,sb))==PAULA_BOOT_BAD_VOLUME);
    assert(c.volume==100 && c.stereo==50);
    assert(paula_boot_resolve_mixer(&c,cell(0,vb),cell(UINT32_MAX,sb))==PAULA_BOOT_BAD_STEREO);
    assert(c.volume==0 && c.stereo==100);
    assert(paula_boot_resolve_mixer(&c,(paula_boot_property){vb,3,1},(paula_boot_property){0,4,1})==
           (PAULA_BOOT_BAD_VOLUME|PAULA_BOOT_BAD_STEREO));
    assert(c.volume==100 && c.stereo==100);
    assert(c.timing==PAULA_TIMING_SUBFRAME);
    assert(!paula_boot_resolve_timing(&c,str("subframe")) && c.timing==PAULA_TIMING_SUBFRAME);
    assert(!paula_boot_resolve_timing(&c,absent) && c.timing==PAULA_TIMING_SUBFRAME);
    assert(!paula_boot_resolve_timing(&c,str("frame")) && c.timing==PAULA_TIMING_FRAME);
    assert(paula_boot_resolve_timing(&c,str("bad"))==PAULA_BOOT_BAD_TIMING && c.timing==PAULA_TIMING_SUBFRAME);
    assert(paula_boot_resolve_timing(&c,(paula_boot_property){"subframe",8,1})==PAULA_BOOT_BAD_TIMING && c.timing==PAULA_TIMING_SUBFRAME);
    assert(c.analog==PAULA_ANALOG_A1200);
    assert(!paula_boot_resolve_analog(&c,str("raw")) && c.analog==PAULA_ANALOG_RAW);
    assert(!paula_boot_resolve_analog(&c,absent) && c.analog==PAULA_ANALOG_A1200);
    assert(!paula_boot_resolve_analog(&c,str("a1200")) && c.analog==PAULA_ANALOG_A1200);
    assert(paula_boot_resolve_analog(&c,str("bad"))==PAULA_BOOT_BAD_ANALOG && c.analog==PAULA_ANALOG_A1200);
    assert(paula_boot_resolve_analog(&c,(paula_boot_property){"raw",3,1})==PAULA_BOOT_BAD_ANALOG);
    assert(paula_boot_resolve_analog(&c,(paula_boot_property){NULL,4,1})==PAULA_BOOT_BAD_ANALOG);
    assert(!paula_boot_resolve_filter(&c,absent) && c.filter==PAULA_LED_AUTO);
    assert(!paula_boot_resolve_filter(&c,str("auto")) && c.filter==PAULA_LED_AUTO);
    assert(!paula_boot_resolve_filter(&c,str("on")) && c.filter==PAULA_LED_ON);
    assert(!paula_boot_resolve_filter(&c,str("off")) && c.filter==PAULA_LED_OFF);
    assert(paula_boot_resolve_filter(&c,str("bad"))==PAULA_BOOT_BAD_FILTER && c.filter==PAULA_LED_AUTO);
    assert(paula_boot_resolve_filter(&c,(paula_boot_property){"on",2,1})==PAULA_BOOT_BAD_FILTER);
    assert(paula_boot_resolve_filter(&c,(paula_boot_property){"on\0off",7,1})==PAULA_BOOT_BAD_FILTER);
    /* Capture-only paths must remain inert until boot arms the mirror.
     * Even a guest diagnostic start command must not arm a disabled trace. */
    assert(paula_probe_init(0,0));
    assert(paula_probe_bus_write(1,4,PAULA_PROBE_BASE+PD_CONTROL*4));
    assert(!paula_diag_active());
    paula_capture_access(PAULA_CIA_DDRA,2,0,1);
    paula_capture_access(0xdff0a0,0,0,2);
    paula_capture_access(0x1000,0x1234,0,2);
    paula_mirror_service();
    assert(!paula_mirror_captured() && !paula_mirror_pending() && !paula_mirror_service_pending() && !reads);
    assert(!(paula_probe_get(PP_FLAGS)&PP_FLAG_ARMED));
    assert(!allocations);
    assert(!paula_mirror_enable(fail_alloc) && allocations==1);
    assert(!paula_probe_get(PP_MIRROR_HEAP_BYTES));
    assert(!(paula_probe_get(PP_FLAGS)&PP_FLAG_ARMED));
    assert(!paula_mirror_read_byte(0));
    paula_mirror_prefetch(0,256);
    assert(!paula_mirror_pending_hint());
    assert(paula_mirror_enable(poison_alloc) && allocations==2);
    assert(paula_probe_get(PP_MIRROR_HEAP_BYTES)==(6u*1024u*1024u+32768u*40u));
    assert(paula_probe_get(PP_FLAGS)&PP_FLAG_ARMED);
    assert(paula_probe_bus_write(1,4,PAULA_PROBE_BASE+PD_CONTROL*4));
    assert(paula_diag_active());
    paula_capture_access(0xdff0a0,0,0,2);
    assert(paula_mirror_captured()==1 && paula_mirror_pending()==1);
    assert(paula_probe_bus_write(0,4,PAULA_PROBE_BASE+PD_CONTROL*4));
    assert(!paula_diag_active());
    paula_mirror_event e;
    assert(paula_mirror_peek(&e) && e.address==0xdff0a0); paula_mirror_pop();
    // Input latch changes do not switch the filter until DDRA drives PA1.
    paula_capture_access(PAULA_CIA_PRA,2,0,1);
    paula_capture_access(PAULA_CIA_DDRA,2,0,1);
    assert(!paula_mirror_pending());
    ticks=200;
    paula_capture_access(0xbfe000u,0xff00u,0,2); // low CIA lane
    assert(paula_mirror_peek(&e) && e.address==PAULA_LED_EVENT && e.value==1 && e.width==1 && e.ticks==200);
    paula_mirror_pop();
    paula_capture_access(PAULA_CIA_PRA,0x80,0,1); // unrelated bit
    paula_capture_access(0xbfd000u,0xffff,0,2); // CIA-B, not CIA-A
    paula_capture_access(0xbfe000u,2,0,1); // even lane only
    assert(!paula_mirror_pending());
    ticks=300;
    paula_capture_access(0xdff0a0,0x1234,0,2);
    ticks=400;
    paula_capture_access(PAULA_CIA_DDRA,0,0,1);
    assert(paula_mirror_peek(&e) && e.address==0xdff0a0 && e.ticks==300); paula_mirror_pop();
    assert(paula_mirror_peek(&e) && e.address==PAULA_LED_EVENT && e.value==0 && e.ticks==400); paula_mirror_pop();
    paula_capture_access(0xbfe203u,2,0,1); // register alias
    assert(paula_mirror_peek(&e) && e.value==1); paula_mirror_pop();
    paula_mirror_cia_seed(0,0); // hardware reset
    assert(paula_mirror_peek(&e) && e.value==0); paula_mirror_pop();
    paula_mirror_cia_seed(0,2); // physical boot seed
    assert(paula_mirror_peek(&e) && e.value==1); paula_mirror_pop();
    // Overflow: the latest CIA state remains available to resync.
    for (unsigned i=0;i<PAULA_MIRROR_EVENT_CAPACITY;i++) paula_capture_access(0xdff0a0,i,0,2);
    paula_capture_access(PAULA_CIA_PRA,2,0,1);
    assert(paula_mirror_dropped()==1);
    paula_mirror_snapshot snap;
    assert(paula_mirror_snapshot_take(&snap) && !snap.led_on && snap.skipped==PAULA_MIRROR_EVENT_CAPACITY);
    assert(!paula_mirror_pending() && !reads);
    // Exercise every large heap buffer with deliberately non-zero initial data.
    ticks=500;
    paula_mirror_prefetch(0x1000,512);
    paula_mirror_service(); paula_mirror_service();
    assert(reads==512);
    assert(paula_history_advance(500));
    for (unsigned i=0;i<512;++i) assert(paula_mirror_read_byte(0x1000+i)==(uint8_t)i);
    ticks=600;
    paula_mirror_write(0x10fc,0x1122334455667788ull,0,8);
    assert(paula_history_advance(599));
    for (unsigned i=0;i<8;++i) assert(paula_mirror_read_byte(0x10fc+i)==(uint8_t)(0xfc+i));
    assert(paula_history_advance(600));
    for (unsigned i=0;i<8;++i) assert(paula_mirror_read_byte(0x10fc+i)==(uint8_t)(0x11u*(i+1)));
    assert(paula_probe_get(PP_HISTORY_APPLIED_BYTES)==8);
    // Invalidation/refill must not reuse stale replay bytes from the old generation.
    ticks=700;
    paula_mirror_invalidate(0x1000,256);
    paula_mirror_prefetch(0x1000,256);
    for (unsigned i=0;i<4 && paula_mirror_service_pending();++i)
        paula_mirror_service();
    assert(!paula_mirror_service_pending());
    assert(paula_history_advance(700));
    assert(paula_mirror_read_byte(0x10fc)==0xfcu);
    // The full-size FIFO still fails closed to the live cache on overflow.
    ticks=800;
    for(unsigned i=0;i<32769u;++i) paula_mirror_write(0x1000,i,0,1);
    assert(paula_probe_get(PP_HISTORY_FAILURES)==1);
    assert(paula_mirror_read_byte(0x1000)==0);
    assert(allocations==2);
    puts("Heap allocation failure, poisoned baseline, delayed writes across pages, refill generation and full history FIFO passed");
    printf("CIA capture, lane decoding, direction/latch, reset, timestamps and overflow recovery passed\n");
    printf("%u core-state checks; ports, parser fallbacks, mirror and diagnostic gates passed (defaults %u/%u/%u)\n",cases,PAULA_BOOT_DEFAULT_CORE,PAULA_BOOT_DEFAULT_LATENCY_MS,PAULA_HDMI_PORT);
    return 0;
}
