#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_rxcheck.h"
static unsigned writes, clk, mux, irq, fail, sys;
static uint32_t readreg(uint32_t a)
{
    switch(a) {
    case 0xf3018014: return sys;
    case 0xf3018018: return 1;
    case 0xf3018020: return 4;
    case 0xf30180c4: return clk;
    case 0xf30180c8: case 0xf30180d0: return 1;
    case 0xf3120004: assert(clk==0x800); return mux;
    case 0xf312002c: assert(clk==0x800); return irq;
    case 0xf3120034: assert(clk==0x800 && mux==1); return 0;
    case 0xf3114000: assert(clk==0x800 && mux==1);
        return fail==5?0:0x31333000;
    case 0xf3114004: case 0xf3114008: case 0xf3114040:
    case 0xf3114044: case 0xf3114048: case 0xf311404c:
    case 0xf3110000: case 0xf3110020: case 0xf3110024:
    case 0xf3110028: case 0xf3110068: case 0xf31100a8: case 0xf31100e8:
        assert(clk==0x800 && mux==1); return 0;
    default: assert(0); return 0;
    }
}
static void writereg(uint32_t a,uint32_t v)
{
    ++writes;
    if (a==0xf30180c4) {
        assert(v==0||v==0x800);
        if ((fail==1&&v)||(fail==4&&!v)) return;
        clk=v;
    } else {
        assert(a==0xf3120004 && clk==0x800 && v<=1);
        if ((fail==2&&v)||(fail==3&&!v)) return;
        mux=v;
    }
}
static void reset(void) {writes=clk=mux=irq=fail=0;sys=2;}
int main(void)
{
    struct c790_rx_trial r;
    reset(); r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_OK && r.restored && writes==4 && !clk && !mux);
    reset(); mux=1; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_OK && r.restored && writes==2 && !clk && mux==1);
    reset(); sys=0; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_PRECONDITION && !writes);
    reset(); irq=1; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_BUSY && r.restored && writes==2 && !clk && !mux);
    reset(); fail=1; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_CLOCK && r.restored && !clk);
    reset(); fail=2; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_MUX && r.restored && !clk && !mux);
    reset(); fail=3; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_RESTORE && !r.restored && clk && mux==1);
    reset(); fail=4; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_RESTORE && !r.restored && clk && !mux);
    reset(); fail=5; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_SNAPSHOT && r.restored && !clk && !mux);
    puts("CM5-U4B: system clock, temporary MIPI0 clock/mux claim, failure and restoration passed");
    return 0;
}
