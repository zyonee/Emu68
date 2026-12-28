#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../amiga/c790_capture.h"

static uint32_t regs[64];
static unsigned writes,latches,idle_latches,stops,delay_count,mode,pciebad;
static uint32_t rd(uint32_t a)
{
    switch(a) {
    case 0xf6124034:return pciebad?0:21;
    case 0xf6124038:return 0x10;
    case 0xf61240b4:return 1;
    case 0xf61240b8:return 0;
    case 0xf6124068:return 0x30;
    case 0xf6124008:return 21u<<27;
    }
    assert(a>=C790_CSI && a<C790_CSI+0x100);
    if(a==C790_CSI && latches && delay_count)
        return mode==2?0:mode==3?0x400000:C790_FE_ACK;
    if(a==C790_CSI+0x34 && mode==4) return 0;
    if(a==C790_CSI+0x3c && (!idle_latches || mode==5)) return 0;
    if(a==C790_CSI+0x28 && mode==6 && regs[0x28/4]==C790_CH_ACTIVE) return 0xdead;
    return regs[(a-C790_CSI)/4];
}
static void wr(uint32_t a,uint32_t v)
{
    ++writes;
    if(a==C790_CSI+0x28) {
        assert(v==0||v==8||v==C790_CH_ACTIVE);
        assert(!(v&0x10));
    }
    if(a==C790_CSI+0x2c) {
        assert(v==0x03b10000u); /* 0x10_3b100000 >> 4, low word */
        assert(regs[0x34/4]==C790_CAP_LEN/16 &&
               regs[0x30/4]==150 && regs[0x3c/4]==1);
        if(regs[0x28/4]==8) ++stops;
        else if(regs[0x28/4]==0) ++idle_latches;
        else { assert(regs[0x28/4]==C790_CH_ACTIVE && idle_latches); ++latches; }
    }
    assert(a>=C790_CSI && a<C790_CSI+0x100);
    regs[(a-C790_CSI)/4]=v;
}
static void pause(unsigned n) { delay_count+=n; }
static struct c790_capture setup(void)
{
    struct c790_capture c={0};
    memset(regs,0,sizeof regs);
    regs[0x28/4]=0x08020000;
    writes=latches=idle_latches=stops=delay_count=mode=pciebad=0;
    c.base=0x3b000000;
    assert(c790_capture_geometry(&c,800,601,0));
    assert(c.addr_hi==1 && c.addr_lo==0x03b10000u);
    return c;
}
int main(void)
{
    const struct c790_phy_ops o={rd,wr,0,0,pause};
    struct c790_capture c=setup();
    assert(c790_capture_pcie(&c,rd));
    pciebad=1;
    assert(!c790_capture_pcie(&c,rd));
    assert(!c790_capture_geometry(&c,800,601,1));
    assert(!c790_capture_geometry(&c,1920,1080,0));
    assert(c790_capture_prepare(&o,&c)&&latches==1&&c.armed&&idle_latches==1);
    assert(c.programmed[2]==0 && c.idle[2]==1 && c.active_hi==1);
    assert(c790_capture_observe(&o,&c)&&c.ack);
    assert(c790_capture_finish(&o,&c)&&stops==2&&c.stopped);
    c=setup(); mode=2;
    assert(c790_capture_prepare(&o,&c));
    assert(!c790_capture_observe(&o,&c)&&c.polls==30);
    assert(c790_capture_finish(&o,&c)&&stops==2);
    c=setup(); mode=3;
    assert(c790_capture_prepare(&o,&c));
    assert(!c790_capture_observe(&o,&c)&&c.polls==1);
    assert(c790_capture_finish(&o,&c));
    c=setup(); mode=4;
    assert(!c790_capture_prepare(&o,&c)&&!c.armed&&!latches);
    assert(c790_capture_finish(&o,&c)&&!stops);
    c=setup(); mode=5;
    assert(!c790_capture_prepare(&o,&c)&&!c.armed&&!latches&&idle_latches==1);
    assert(c.idle[2]==0 && c790_capture_finish(&o,&c)&&!stops);
    c=setup(); mode=6;
    assert(!c790_capture_prepare(&o,&c)&&c.armed&&!latches&&idle_latches==1);
    assert(c790_capture_finish(&o,&c)&&stops==2);
    c=setup(); regs[0x28/4]|=1;
    assert(!c790_capture_prepare(&o,&c)&&!writes);
    puts("CM5-U5B.1: PCIe gates, geometry, disabled address latch, persistent zero rejection, ACK/timeout/error and cleanup passed");
    return 0;
}
