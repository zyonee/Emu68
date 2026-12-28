/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * RP1 CSI0 preflight; offsets from Raspberry Pi Linux rp1-cfe and
 * clk-rp1 drivers. No reset, interrupt or DMA writes.
 */
#ifndef C790_RXCHECK_H
#define C790_RXCHECK_H
#include <stdint.h>

struct c790_rx_snapshot {
    uint32_t sys[3], mipi[3], mux, irq_enable, irq_status;
    uint32_t phy[7], csi[7];
    unsigned level; /* 0: clocks only; 1: mux only; 2: receiver read */
};

/* Linux clk-rp1 tests bit 11 for clock enable. The CM5 readback
 * also sets bit 28 while enabled (U4B.2 hardware log). Its meaning
 * is not established by that source, so allow only that extra bit
 * and keep the exact xosc/divider/selector qualification. */
static int c790_mipi_ctrl_enabled(uint32_t ctrl)
{
    return (ctrl & ~0x10000000u)==0x800u;
}

static int c790_clock_active(const uint32_t r[3])
{
    return c790_mipi_ctrl_enabled(r[0]) &&
           r[1]==1u && r[2]==1u;
}

/* The RP1 system clock is critical and always enabled in hardware.
 * Validate the observed PLL_SYS source, without testing bit 11. */
static int c790_sys_active(const uint32_t r[3])
{
    return r[0]==2u && r[1]==1u && r[2]==4u;
}

static struct c790_rx_snapshot c790_read_clocks(uint32_t (*read)(uint32_t))
{
    static const uint32_t clocks[] = {0x14,0x18,0x20,0xc4,0xc8,0xd0};
    struct c790_rx_snapshot r = {0};
    unsigned i;
    for (i=0;i<3;++i) {
        r.sys[i]=read(0xf3018000u+clocks[i]);
        r.mipi[i]=read(0xf3018000u+clocks[i+3]);
    }
    return r;
}
static struct c790_rx_snapshot c790_rxcheck(uint32_t (*read)(uint32_t))
{
    static const uint32_t phy[] = {0,4,8,0x40,0x44,0x48,0x4c};
    static const uint32_t csi[] = {0,0x20,0x24,0x28,0x68,0xa8,0xe8};
    struct c790_rx_snapshot r = c790_read_clocks(read);
    unsigned i;
    if (!c790_sys_active(r.sys)||!c790_clock_active(r.mipi))
        return r;
    r.mux=read(0xf3120004u);
    r.level=1;
    /* Do not inspect the shared DSI host unless already muxed to CSI. */
    if (r.mux==UINT32_MAX || !(r.mux&1u)) return r;
    r.irq_enable=read(0xf312002cu);
    r.irq_status=read(0xf3120034u);
    for (i=0;i<7;++i) {
        r.phy[i]=read(0xf3114000u+phy[i]);
        r.csi[i]=read(0xf3110000u+csi[i]);
    }
    r.level=2;
    return r;
}
enum c790_rx_result {
    C790_RX_OK, C790_RX_PRECONDITION, C790_RX_CLOCK,
    C790_RX_MUX, C790_RX_BUSY, C790_RX_SNAPSHOT, C790_RX_RESTORE
};
struct c790_rx_trial {
    struct c790_rx_snapshot before, active;
    uint32_t mux_before, irq_before, clock_after, mux_after;
    uint32_t clock_first, clock_last, div_enabled, sel_enabled;
    uint32_t div_after, sel_after;
    unsigned clock_polls, clock_failure, clock_restore_attempted; /* 1=CTRL, 2=DIV/SEL */
    unsigned clock_touched, mux_touched, restored;
    enum c790_rx_result result;
};

static int c790_rx_poll(uint32_t (*read)(uint32_t),uint32_t reg,uint32_t expected)
{
    unsigned i;
    for (i=0;i<256;++i)
        if (read(reg)==expected) return 1;
    return 0;
}

/* Requires exact known idle clock state and disabled CSI0/DSI0 DT nodes.
 * Caller excludes task switches. Never touches live DMA or reset controls. */
static inline struct c790_rx_trial c790_rx_trial_run(uint32_t (*read)(uint32_t),
                                              void (*write)(uint32_t,uint32_t))
{
    const uint32_t clock=0xf30180c4u, mux=0xf3120004u, irq=0xf312002cu;
    struct c790_rx_trial r={0};
    r.before=c790_read_clocks(read);
    r.result=C790_RX_PRECONDITION;
    if (!c790_sys_active(r.before.sys) ||
        r.before.mipi[0]!=0 || r.before.mipi[1]!=1 || r.before.mipi[2]!=1)
        return r;
    r.clock_touched=1;
    write(clock,0x800);
    /* Preserve actual readbacks even if the enable attempt is rejected. */
    for (r.clock_polls=1;r.clock_polls<=256;++r.clock_polls) {
        r.clock_last=read(clock);
        if (r.clock_polls==1) r.clock_first=r.clock_last;
        if (c790_mipi_ctrl_enabled(r.clock_last)) break;
    }
    if (r.clock_polls>256) r.clock_polls=256;
    r.div_enabled=read(0xf30180c8u);
    r.sel_enabled=read(0xf30180d0u);
    if (!c790_mipi_ctrl_enabled(r.clock_last)) {
        r.clock_failure=1;
        r.result=C790_RX_CLOCK;
        goto cleanup;
    }
    if (r.div_enabled!=1 || r.sel_enabled!=1) {
        r.clock_failure=2;
        r.result=C790_RX_CLOCK;
        goto cleanup;
    }
    r.mux_before=read(mux);
    if (r.mux_before>1) {
        r.result=C790_RX_MUX;
        goto cleanup;
    }
    r.irq_before=read(irq);
    if (r.irq_before!=0) {
        r.result=C790_RX_BUSY;
        goto cleanup;
    }
    if (r.mux_before==0) {
        r.mux_touched=1;
        write(mux,1);
        if (!c790_rx_poll(read,mux,1)) {
            r.result=C790_RX_MUX;
            goto cleanup;
        }
    }
    r.active=c790_rxcheck(read);
    r.result=C790_RX_SNAPSHOT;
    if (r.active.level==2 && r.active.phy[0]!=0 &&
        r.active.phy[0]!=UINT32_MAX && r.active.irq_enable==0)
        r.result=C790_RX_OK;
cleanup:
    if (r.mux_touched) {
        write(mux,r.mux_before);
        if (!c790_rx_poll(read,mux,r.mux_before)) {
            r.mux_after=read(mux);
            r.clock_after=read(clock);
            r.result=C790_RX_RESTORE;
            return r; /* leave clock on if mux restoration failed */
        }
        r.mux_after=read(mux);
    }
    r.clock_restore_attempted=1;
    write(clock,0);
    r.restored=c790_rx_poll(read,clock,0);
    r.clock_after=read(clock);
    r.div_after=read(0xf30180c8u);
    r.sel_after=read(0xf30180d0u);
    if (!r.restored || r.clock_after!=0 ||
        r.div_after!=r.before.mipi[1] || r.sel_after!=r.before.mipi[2]) {
        r.restored=0;
        r.result=C790_RX_RESTORE;
    }
    return r;
}
#endif
