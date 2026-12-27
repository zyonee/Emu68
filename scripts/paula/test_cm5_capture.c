/* AI-generated CM5-D1 logical write capture regression. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "paula_capture.h"
#include "paula_probe.h"
static unsigned reads;
uint8_t paula_mirror_host_read(uint32_t a) { (void)a; ++reads; return 0; }
uint64_t paula_mirror_host_ticks(void) { return 100; }
static void control(unsigned v)
{
    assert(paula_probe_bus_write(v,4,PAULA_PROBE_BASE+4u*PD_CONTROL));
}
static uint32_t field(unsigned rec,unsigned w)
{
    assert(paula_probe_bus_write(rec*5+w,4,PAULA_PROBE_BASE+4u*PD_SELECT));
    return paula_probe_get(PD_DATA);
}
static void expect(unsigned rec,uint32_t kind,uint32_t a,uint32_t b)
{
    assert(field(rec,2)==kind && field(rec,3)==a && field(rec,4)==b);
}
int main(void)
{
    assert(paula_probe_init(0,0));
    control(1);
    assert(!paula_diag_active());
    assert(!paula_mirror_enable(0));
    paula_cm5_capture_reset();
    assert(!paula_probe_get(PP_FLAGS));
    assert(paula_mirror_enable(malloc));
    paula_capture_access(0x100,0x12,0,1);
    assert(!paula_probe_get(PD_COUNT0));
    control(1);
    assert(paula_diag_active());
    paula_capture_access(0x100,0x81,0,1);
    paula_capture_access(0x102,0x2345,0,2);
    paula_capture_access(0x104,0x89abcdef,0,4);
    paula_capture_access(0x108,0x0123456789abcdefULL,0,8);
    paula_capture_access(0x110,0x1020304050607080ULL,0x90a0b0c0d0e0f001ULL,16);
    paula_capture_access(0x1ffffe,0x12345678,0,4);
    paula_capture_access(0x200000,1,0,1);
    paula_capture_access(0x100,1,0,3);
    paula_capture_access(0xdff0a0,0x00100200,0,4);
    paula_capture_access(0xdff0a3,0xff,0,1);
    paula_capture_access(0xdff0a4,8,0,2);
    paula_capture_access(0xbfe201,2,0,1);
    paula_capture_access(0xbfe001,2,0,1);
    control(0);
    expect(0,PD_CM5_CHIP_WRITE|1,0x100,0x81);
    expect(1,PD_CM5_CHIP_WRITE|2,0x102,0x2345);
    expect(2,PD_CM5_CHIP_WRITE|4,0x104,0x89abcdef);
    expect(3,PD_CM5_CHIP_WRITE|4,0x108,0x01234567);
    expect(4,PD_CM5_CHIP_WRITE|4,0x10c,0x89abcdef);
    expect(5,PD_CM5_CHIP_WRITE|4,0x110,0x10203040);
    expect(6,PD_CM5_CHIP_WRITE|4,0x114,0x50607080);
    expect(7,PD_CM5_CHIP_WRITE|4,0x118,0x90a0b0c0);
    expect(8,PD_CM5_CHIP_WRITE|4,0x11c,0xd0e0f001);
    expect(9,PD_CM5_CHIP_WRITE|2,0x1ffffe,0x1234);
    expect(10,0xdff0a0,0x10,2);
    expect(11,0xdff0a2,0x200,2);
    expect(12,0xdff0a4,8,2);
    expect(13,PAULA_LED_EVENT,1,1);
    expect(14,PAULA_LED_EVENT,0,1);
    assert(paula_probe_get(PD_COUNT0)==15);
    assert(paula_probe_get(PP_CAPTURED)==5 && paula_probe_get(PP_CONSUMED)==5);
    assert(!paula_probe_get(PP_PENDING) && !paula_probe_get(PP_DROPPED));
    assert(!reads && !paula_probe_get(PP_CACHE_READY) && !paula_probe_get(PP_CACHE_WRITE_BYTES));
    control(1);
    for (unsigned i=0;i<PD_CAPACITY+1u;++i)
        paula_capture_access(0x100,i,0,2);
    assert(paula_probe_get(PD_COUNT0)==PD_CAPACITY && paula_probe_get(PD_LOST0)==1);
    paula_cm5_capture_reset();
    assert(!paula_diag_active() && !paula_probe_get(PD_COUNT0) && !paula_probe_get(PD_LOST0));
    assert(paula_probe_get(PP_FLAGS)==PP_FLAG_ARMED && !paula_probe_get(PP_CAPTURED));
    control(1);
    paula_capture_access(0xdff0a6,8000,0,2);
    control(0);
    expect(0,0xdff0a6,8000,2);
    assert(!reads);
    puts("CM5-D1: all write widths, clipped boundary, register order, CIA drain, trace gating/overflow and reset passed; zero physical reads");
}
