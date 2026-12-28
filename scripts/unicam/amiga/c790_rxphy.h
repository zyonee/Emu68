/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * One-shot DPHY bring-up, no DMA, using the documented RP1 CSI host
 * register interface and TC358743 stream control sequence.
 */
#ifndef C790_RXPHY_H
#define C790_RXPHY_H
#include "c790_rxcheck.h"

struct c790_phy_ops {
    uint32_t (*read)(uint32_t);
    void (*write)(uint32_t,uint32_t);
    int (*bread)(uint16_t,unsigned,uint32_t *);
    int (*bwrite)(uint16_t,unsigned,uint32_t);
    void (*delay)(unsigned);
};

struct c790_phy_sample {
    uint32_t rx, stop, status, discard[4];
};
struct c790_phy_report {
    unsigned result, clock_on, bridge_touched, phy_touched, samples, muted;
    uint32_t version, resetn, lanes, shutdown, rstz;
    struct c790_phy_sample sample[6];
};

static int c790_phy_bridge_eq(const struct c790_phy_ops *o,uint16_t reg,
                              unsigned n,uint32_t expected)
{
    uint32_t v;
    return o->bread(reg,n,&v) && v==expected;
}
static int c790_phy_bridge_set(const struct c790_phy_ops *o,uint16_t reg,
                               unsigned n,uint32_t value)
{
    return o->bwrite(reg,n,value) && c790_phy_bridge_eq(o,reg,n,value);
}
/* Mute and disable video/audio buffers. Put clock lane in non-continuous
 * mode. Verify a quiet transmitter across three spaced observations. */
static int c790_phy_mute(const struct c790_phy_ops *o)
{
    uint32_t v;
    unsigned i;
    if (!c790_phy_bridge_set(o,0x857f,1,0xd0) ||
        !c790_phy_bridge_set(o,0x0004,2,0x0e24) ||
        !c790_phy_bridge_set(o,0x0238,4,0)) return 0;
    for (i=0;i<3;++i) {
        o->delay(2);
        if (!o->bread(0x0410,4,&v) || (v&0x200u)) return 0;
    }
    return 1;
}
static void c790_phy_field(const struct c790_phy_ops *o,uint32_t a,
                           uint32_t mask,uint32_t value)
{
    o->write(a,(o->read(a)&~mask)|value);
}
static struct c790_phy_sample c790_phy_sample_read(const struct c790_phy_ops *o)
{
    struct c790_phy_sample s;
    unsigned i;
    s.rx=o->read(0xf3114048u);
    s.stop=o->read(0xf311404cu);
    s.status=o->read(0xf3110000u);
    for (i=0;i<4;++i) s.discard[i]=o->read(0xf3110008u+4u*i);
    return s;
}
/* Optional capture hooks run with the validated PHY still powered.
 * prepare is called while the source is muted; finish always follows
 * any attempted prepare, including failed start or mute. */
struct c790_phy_hooks {
    void *context;
    int (*prepare)(const struct c790_phy_ops *,void *);
    int (*observe)(const struct c790_phy_ops *,void *);
    int (*finish)(const struct c790_phy_ops *,void *);
};

static inline struct c790_phy_report c790_phy_run_ex(const struct c790_phy_ops *o,
                                                     const struct c790_phy_hooks *hooks)
{
    const uint32_t clock=0xf30180c4u,p=0xf3114000u;
    struct c790_phy_report r={0};
    struct c790_rx_snapshot s=c790_read_clocks(o->read);
    unsigned i,prepared=0;
    /* Only the exact validated board/profile. The programmed PLL profile
     * nominally yields 822 Mb/s with its 27 MHz reference. */
    r.result=1;
    if (!c790_sys_active(s.sys)||s.mipi[0]!=0||s.mipi[1]!=1||s.mipi[2]!=1||
        !c790_phy_bridge_eq(o,0,2,0)||
        !c790_phy_bridge_eq(o,0x20,2,0x8111)||
        !c790_phy_bridge_eq(o,0x22,2,0x0213)||
        !c790_phy_bridge_eq(o,0x0004,2,0x0e27)||
        !c790_phy_bridge_eq(o,0x0144,4,0)||
        !c790_phy_bridge_eq(o,0x0148,4,1)||
        !c790_phy_bridge_eq(o,0x014c,4,1)||
        !c790_phy_bridge_eq(o,0x0150,4,1)) return r;

    r.result=2;
    r.clock_on=1; /* attempted, even if the write fails */
    o->write(clock,0x800);
    for(i=0;i<256;++i) if(c790_mipi_ctrl_enabled(o->read(clock))) break;
    if(i==256) goto early;
    s=c790_read_clocks(o->read);
    if(!c790_sys_active(s.sys)||!c790_clock_active(s.mipi)) goto early;
    /* U4B.3 found this mux already selected. Never change DSI ownership. */
    if(o->read(0xf3120004u)!=1||o->read(0xf312002cu)!=0) goto early;
    s=c790_rxcheck(o->read);
    r.version=s.phy[0];
    r.result=3;
    if(s.level!=2||s.phy[0]!=0x3132302au||s.phy[1]!=3||
       s.phy[2]!=0||s.phy[3]!=0||s.phy[4]!=0||
       s.irq_enable!=0||s.csi[1]!=0||s.csi[2]!=0) goto early;
    for(i=3;i<7;++i) if(s.csi[i]!=0x08020000u) goto early;

    r.result=4;
    r.bridge_touched=1;
    if(!c790_phy_mute(o)) goto finish;
    r.muted=1;
    /* Follow RP1 DesignWare host reset/test-port order. Use full DOS
     * ticks for delays, and never write any CSI DMA or IRQ registers. */
    r.phy_touched=1;
    o->write(p+8,0);
    o->write(p+4,0); /* one lane */
    o->write(p+0x44,0);
    o->write(p+0x40,0);
    c790_phy_field(o,p+0x50,2,2);
    c790_phy_field(o,p+0x54,0x10000,0);
    c790_phy_field(o,p+0x50,1,1);
    o->delay(1);
    c790_phy_field(o,p+0x50,1,0);
    o->delay(1);
    /* 800..849 Mb/s range: test address 0x44, value 0x52. */
    c790_phy_field(o,p+0x50,2,2);
    c790_phy_field(o,p+0x54,0x10000,0);
    c790_phy_field(o,p+0x54,0xff,0x44);
    c790_phy_field(o,p+0x54,0x10000,0x10000);
    c790_phy_field(o,p+0x50,2,0);
    c790_phy_field(o,p+0x54,0x10000,0);
    c790_phy_field(o,p+0x54,0xff,0x52);
    c790_phy_field(o,p+0x50,2,2);
    o->delay(1);
    o->write(p+0x40,1);
    o->delay(1);
    o->write(p+0x44,1);
    o->write(p+8,0xffffffffu);
    o->delay(2);
    r.resetn=o->read(p+8); r.lanes=o->read(p+4);
    r.shutdown=o->read(p+0x40); r.rstz=o->read(p+0x44);
    r.result=5;
    if(!(r.resetn&1)||
        r.lanes!=0||r.shutdown!=1||r.rstz!=1) goto finish;
    r.sample[r.samples++]=c790_phy_sample_read(o);
    /* Recheck every inactive channel before allowing the transmitter. */
    if(o->read(0xf312002cu)||o->read(0xf3110020u)) goto finish;
    for(i=0;i<4;++i)
        if(o->read(0xf3110028u+0x40u*i)!=0x08020000u) goto finish;
    if(hooks) {
        prepared=1;
        r.result=9;
        if(!hooks->prepare(o,hooks->context)) goto finish;
    }
    r.result=6;
    r.muted=0;
    if(!c790_phy_bridge_set(o,0x0238,4,1)||
       !c790_phy_bridge_set(o,0x857f,1,0xc0)||
       !c790_phy_bridge_set(o,0x0004,2,0x0e27)) goto finish;
    if(hooks) {
        r.result=10;
        if(!hooks->observe(o,hooks->context)) goto finish;
    } else for(i=0;i<5;++i) {
        o->delay(5);
        r.sample[r.samples++]=c790_phy_sample_read(o);
    }
    r.result=0; /* sequence completed, packet evidence is separate */
finish:
    if(r.bridge_touched) {
        r.muted=c790_phy_mute(o);
        if(!r.muted) r.result=7;
    }
    if(prepared && !hooks->finish(o,hooks->context)) r.result=11;
    /* Leave receiver and clock alone after touching the PHY. Reset in
     * mid-packet can strand the RP1 IDI/AXI interface. Cold boot required. */
    if(r.phy_touched) return r;
early:
    o->write(clock,0);
    if(c790_rx_poll(o->read,clock,0)) r.clock_on=0;
    else r.result=8;
    return r;
}
static inline struct c790_phy_report c790_phy_run(const struct c790_phy_ops *o)
{
    return c790_phy_run_ex(o,0);
}
#endif
