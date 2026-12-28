/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Read-only RP1 CSI0 preflight; offsets from Raspberry Pi Linux rp1-cfe
 * and clk-rp1 drivers. No clock, mux, reset, interrupt or DMA writes.
 */
#ifndef C790_RXCHECK_H
#define C790_RXCHECK_H
#include <stdint.h>

struct c790_rx_snapshot {
    uint32_t sys[3], mipi[3], mux, irq_enable, irq_status;
    uint32_t phy[7], csi[7];
    unsigned level; /* 0: clocks only; 1: mux only; 2: receiver read */
};

static int c790_clock_active(const uint32_t r[3])
{
    return r[0] != UINT32_MAX && (r[0] & (1u<<11)) &&
           r[1] && r[1] != UINT32_MAX &&
           r[2] && r[2] != UINT32_MAX;
}

static struct c790_rx_snapshot c790_rxcheck(uint32_t (*read)(uint32_t))
{
    static const uint32_t clocks[] = {0x14,0x18,0x20,0xc4,0xc8,0xd0};
    static const uint32_t phy[] = {0,4,8,0x40,0x44,0x48,0x4c};
    static const uint32_t csi[] = {0,0x20,0x24,0x28,0x68,0xa8,0xe8};
    struct c790_rx_snapshot r = {0};
    unsigned i;
    for (i=0;i<3;++i) {
        r.sys[i]=read(0xf3018000u+clocks[i]);
        r.mipi[i]=read(0xf3018000u+clocks[i+3]);
    }
    if (!c790_clock_active(r.sys)||!c790_clock_active(r.mipi))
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
#endif
