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
    case 0xf30180c4:
        return clk && fail==8?clk|0x10000000u:
               clk && fail==9?clk|0x20000000u:clk;
    case 0xf30180c8: return clk&&fail==6?2:1;
    case 0xf30180d0: return clk&&fail==7?0:1;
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
    assert(r.result==C790_RX_CLOCK && r.restored && !clk &&
           r.clock_failure==1 && r.clock_first==0 && r.clock_last==0 &&
           r.clock_polls==256 && r.div_enabled==1 && r.sel_enabled==1);
    reset(); fail=6; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_CLOCK && r.restored && writes==2 &&
           r.clock_failure==2 && r.div_enabled==2 && r.div_after==1 &&
           r.clock_first==0x800 && r.clock_last==0x800 && r.clock_polls==1);
    reset(); fail=7; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_CLOCK && r.restored && writes==2 &&
           r.clock_failure==2 && r.sel_enabled==0 && r.sel_after==1);
    reset(); fail=2; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_MUX && r.restored && !clk && !mux);
    reset(); fail=3; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_RESTORE && !r.restored && clk && mux==1);
    reset(); fail=4; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_RESTORE && !r.restored && clk && !mux);
    reset(); fail=5; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_SNAPSHOT && r.restored && !clk && !mux);
    reset(); fail=8; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_OK && r.restored && writes==4 &&
           r.clock_first==0x10000800 && r.clock_last==0x10000800 &&
           r.active.mipi[0]==0x10000800 && r.clock_polls==1 && !clk && !mux);
    reset(); fail=9; r=c790_rx_trial_run(readreg,writereg);
    assert(r.result==C790_RX_CLOCK && r.restored && writes==2 &&
           r.clock_first==0x20000800 && r.clock_failure==1 && !r.mux_touched);
    assert(!c790_mipi_ctrl_enabled(0x10000000));
    assert(!c790_mipi_ctrl_enabled(0xffffffff));
    assert(!c790_clock_active((uint32_t[]){0x10000800,2,1}));
    assert(!c790_clock_active((uint32_t[]){0x10000800,1,2}));
    puts("CM5-U4B.3: observed bit 28 accepted, other unexpected bits rejected");
    puts("CM5-U4B: system clock, temporary MIPI0 clock/mux claim, failure and restoration passed");
    puts("CM5-U4B.2: failed CTRL/DIV/SEL evidence retained");
    return 0;
}
