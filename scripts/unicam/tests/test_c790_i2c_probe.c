/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../amiga/c790_i2c_probe.h"

enum { GOOD, BUSY, WRONG_MUX, NACK, NO_STOP, NO_ENABLE, LOW_BUS,
       NO_DISABLE, WRONG_ID, BURST_WRITE, BURST_READ };
static unsigned scenario, writes, commands, read_count, rx_count;
static uint32_t regs[64], ctrl[20], pads[20], cmds[18];
static uint32_t rd(uint32_t a)
{
    if (a==C790_RIO_IN)
        return scenario==LOW_BUS && commands==0 && (ctrl[4]&31)==3
               ? 1 : 0x31;
    if (a>=C790_CTRL(34)&&a<=C790_CTRL(53)) return ctrl[(a-C790_CTRL(34))/8];
    if (a>=C790_PAD(34)&&a<=C790_PAD(53)) return pads[(a-C790_PAD(34))/4];
    assert(a>=C790_I2C&&a<=C790_I2C+0xfc);
    unsigned o=a-C790_I2C;
    if (o==C790_DATA) {
        assert(rx_count);
        --rx_count;
        if (scenario==BURST_READ) return read_count++;
        return ++read_count==1 ? 0x01 : scenario==WRONG_ID ? 0xa5 : 0;
    }
    if (o==C790_RXFLR) return rx_count;
    if (o==C790_CLR) {
        regs[C790_RAW/4]=0; regs[C790_ABRT/4]=0;
        return 0;
    }
    return regs[o/4];
}
static void wr(uint32_t a, uint32_t v)
{
    ++writes;
    if (a==C790_CTRL(38)||a==C790_CTRL(39)) {
        assert(pads[(a-C790_CTRL(34))/8]&0x80);
        ctrl[(a-C790_CTRL(34))/8]=v; return;
    }
    if (a==C790_PAD(38)||a==C790_PAD(39)) {
        unsigned p=(a-C790_PAD(34))/4;
        if (!(v&0x80)) assert((ctrl[p]&31)==3);
        pads[p]=v; return;
    }
    assert(a>=C790_I2C&&a<=C790_I2C+0xfc);
    unsigned o=a-C790_I2C;
    if (o==C790_ENABLE) {
        if (v==3) {
            regs[C790_STATUS/4]=6; rx_count=0;
            regs[C790_ENABLE/4]=1;
            return;
        }
        regs[o/4]=v;
        regs[C790_EN_STATUS/4]= (v==1&&scenario!=NO_ENABLE) ||
                                      (v==0&&scenario==NO_DISABLE);
        if (!v) { regs[C790_STATUS/4]=6; rx_count=0; }
        return;
    }
    if (o==C790_DATA) {
        assert(regs[C790_EN_STATUS/4]&&regs[C790_MASK/4]==0);
        assert(commands<18);
        cmds[commands++]=v;
        if (scenario==BURST_WRITE||scenario==BURST_READ) {
            if (commands==18) {
                rx_count=scenario==BURST_READ?16:0;
                regs[C790_RAW/4]=0x200;
            }
        } else if (commands==4) {
            if (scenario==NACK) {
                regs[C790_RAW/4]=0x40;
                regs[C790_ABRT/4]=1;
            } else if (scenario==NO_STOP) regs[C790_STATUS/4]=0x21;
            else { rx_count=2; regs[C790_RAW/4]=0x200; }
        }
        return;
    }
    if (o!=C790_MASK) assert(regs[C790_EN_STATUS/4]==0);
    regs[o/4]=v;
}
static void reset(unsigned s)
{
    scenario=s; writes=commands=read_count=rx_count=0;
    memset(regs,0,sizeof(regs)); memset(ctrl,0,sizeof(ctrl)); memset(pads,0,sizeof(pads));
    ctrl[0]=0x85; ctrl[4]=ctrl[5]=0x9f; ctrl[17]=ctrl[18]=31;
    pads[4]=pads[5]=0xd6;
    regs[C790_TYPE/4]=0x44570140;
    regs[C790_STATUS/4]=6;
    regs[C790_CON/4]=0x65; regs[C790_TAR/4]=0x55;
    regs[C790_HCNT/4]=400; regs[C790_LCNT/4]=470;
    regs[C790_MASK/4]=0x48ff;
    if (s==BUSY) regs[C790_ENABLE/4]=1;
    if (s==WRONG_MUX) ctrl[17]=2;
}
int main(void)
{
    const struct c790_io io={rd,wr};
    const enum c790_result expected[]={C790_OK,C790_BUSY,C790_BUSY,
        C790_TRANSFER_ABORT,C790_TRANSFER_TIMEOUT,C790_ENABLE_TIMEOUT,
        C790_BUS_LOW,C790_OK,C790_WRONG_ID};
    for (unsigned s=0;s<sizeof(expected)/sizeof(*expected);++s) {
        reset(s);
        struct c790_report r=c790_chip_id(&io);
        assert(r.result==expected[s]);
        if (s==BUSY||s==WRONG_MUX) { assert(!writes&&!r.touched); continue; }
        assert(r.touched);
        assert(r.restored==(s!=NO_DISABLE));
        assert(ctrl[4]==0x9f&&ctrl[5]==0x9f&&pads[4]==0xd6&&pads[5]==0xd6);
        if (r.restored) {
            assert(regs[C790_CON/4]==0x65&&regs[C790_TAR/4]==0x55);
            assert(regs[C790_HCNT/4]==400&&regs[C790_LCNT/4]==470);
            assert(regs[C790_MASK/4]==0x48ff);
        }
        if (s==GOOD||s==WRONG_ID||s==NO_DISABLE) {
            assert(commands==4&&cmds[0]==0&&cmds[1]==0&&
                   cmds[2]==0x500&&cmds[3]==0x300&&read_count==2);
            assert(r.id==(s==WRONG_ID?0xa501:1));
        }
        if (s==NACK) assert(r.abort_source==1&&r.raw==0x40);
    }
    puts("CM5-U2B: chip ID, address/RESTART/STOP, idle gates, NACK, timeouts, pin and controller restoration passed");
    uint8_t bytes[16], readback[16];
    for (unsigned i=0;i<16;++i) bytes[i]=(uint8_t)(0xa0+i);
    reset(BURST_WRITE);
    struct c790_report r=c790_transfer(&io,0x8c10,bytes,16,0,0);
    assert(r.result==C790_OK&&r.restored&&commands==18);
    assert(cmds[0]==0x8c&&cmds[1]==0x10);
    for (unsigned i=0;i<16;++i)
        assert(cmds[i+2]==(bytes[i]|(i==15?0x200u:0)));
    reset(BURST_READ);
    r=c790_transfer(&io,0x8c10,0,0,readback,16);
    assert(r.result==C790_OK&&r.restored&&commands==18);
    assert(cmds[0]==0x8c&&cmds[1]==0x10);
    for (unsigned i=0;i<16;++i) {
        assert(cmds[i+2]==(i==0?0x500u:i==15?0x300u:0x100u));
        assert(readback[i]==i);
    }
    reset(GOOD);
    r=c790_transfer(&io,0,bytes,17,0,0);
    assert(r.result==C790_CONFIG&&!writes&&!r.touched);
    r=c790_transfer(&io,0,bytes,1,readback,1);
    assert(r.result==C790_CONFIG&&!writes&&!r.touched);
    puts("CM5-U3: bounded 16-byte writes and repeated-START reads passed");

    return 0;
}
