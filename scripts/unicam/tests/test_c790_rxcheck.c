#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_rxcheck.h"
static unsigned reads, gate, mux;
static uint32_t mock(uint32_t a)
{
    ++reads;
    switch(a) {
    case 0xf3018014: return 2;
    case 0xf3018020: return 4;
    case 0xf30180c4: return gate?0x800:0;
    case 0xf3018018:
    case 0xf30180c8: case 0xf30180d0: return 1;
    case 0xf3120004: assert(gate); return mux;
    case 0xf312002c: case 0xf3120034:
    case 0xf3114000: case 0xf3114004: case 0xf3114008:
    case 0xf3114040: case 0xf3114044: case 0xf3114048: case 0xf311404c:
    case 0xf3110000: case 0xf3110020: case 0xf3110024:
    case 0xf3110028: case 0xf3110068: case 0xf31100a8: case 0xf31100e8:
        assert(gate && mux==1); return a;
    default: assert(0); return 0;
    }
}
int main(void)
{
    struct c790_rx_snapshot r;
    r=c790_rxcheck(mock); assert(r.level==0 && reads==6);
    gate=1; reads=0;
    r=c790_rxcheck(mock); assert(r.level==1 && reads==7);
    mux=UINT32_MAX; reads=0;
    r=c790_rxcheck(mock); assert(r.level==1 && reads==7);
    mux=1; reads=0;
    r=c790_rxcheck(mock);
    assert(r.level==2 && reads==23 && r.phy[0]==0xf3114000 &&
           r.csi[6]==0xf31100e8);
    assert(!c790_clock_active((uint32_t[]){0x800,1,0}));
    assert(!c790_clock_active((uint32_t[]){0x800,0,1}));
    assert(!c790_clock_active((uint32_t[]){UINT32_MAX,1,1}));
    puts("CM5-U4A: clock gate, CSI mux gate and read-only register allowlist passed");
    return 0;
}
