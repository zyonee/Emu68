/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * BCM2712 PCIe2 read-only inbound-window inventory. No DMA authorization.
 */
#ifndef C790_PCIE_AUDIT_H
#define C790_PCIE_AUDIT_H
#include <stdint.h>
#define C790_PCIE2 0xf6120000u
#define C790_PCIE_BARS 10u

struct c790_pcie_bar {
    uint32_t lo,hi,remap_lo,remap_hi;
};
struct c790_pcie_audit {
    uint32_t misc,status,revision,ubus;
    struct c790_pcie_bar bar[C790_PCIE_BARS];
};

/* BCM2712 inbound size encodings, see Linux pcie-brcmstb.c.
 * Zero is disabled; 22..27 are not supported sizes. */
static inline uint64_t c790_pcie_bar_size(uint32_t lo)
{
    unsigned v=lo&31u;
    if(v>=1 && v<=21) return 1ULL<<(v+15);
    if(v>=28 && v<=31) return 1ULL<<(v-28+12);
    return 0;
}
static inline void c790_pcie_audit_read(struct c790_pcie_audit *a,
                                        uint32_t (*rd)(uint32_t))
{
    unsigned i;
    a->misc=rd(C790_PCIE2+0x4008u);
    a->status=rd(C790_PCIE2+0x4068u);
    a->revision=rd(C790_PCIE2+0x406cu);
    a->ubus=rd(C790_PCIE2+0x40a4u);
    for(i=0;i<C790_PCIE_BARS;++i) {
        uint32_t cfg=i<3?0x402cu+8u*i:0x40d4u+8u*(i-3);
        uint32_t rem=i<3?0x40acu+8u*i:0x410cu+8u*(i-3);
        a->bar[i].lo=rd(C790_PCIE2+cfg);
        a->bar[i].hi=rd(C790_PCIE2+cfg+4);
        a->bar[i].remap_lo=rd(C790_PCIE2+rem);
        a->bar[i].remap_hi=rd(C790_PCIE2+rem+4);
    }
}
static inline int c790_pcie_audit_same(const struct c790_pcie_audit *a,
                                       const struct c790_pcie_audit *b)
{
    unsigned i;
    if(a->misc!=b->misc || a->revision!=b->revision ||
       a->ubus!=b->ubus || (a->status&0x30u)!=(b->status&0x30u)) return 0;
    for(i=0;i<C790_PCIE_BARS;++i)
        if(a->bar[i].lo!=b->bar[i].lo || a->bar[i].hi!=b->bar[i].hi ||
           a->bar[i].remap_lo!=b->bar[i].remap_lo ||
           a->bar[i].remap_hi!=b->bar[i].remap_hi) return 0;
    return 1;
}
#endif
