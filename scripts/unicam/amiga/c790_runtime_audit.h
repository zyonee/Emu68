/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Read-only post-boot mapping and stopped-slot integrity checks.
 */
#ifndef C790_RUNTIME_AUDIT_H
#define C790_RUNTIME_AUDIT_H
#include "c790_pcie_audit.h"
/* The known broad RP1 aperture must still translate the reserved
 * physical RAM. It is shared, not a runtime DMA authorization. */
static inline int c790_runtime_mapping_ok(const struct c790_pcie_audit *a,
    const struct c790_pcie_audit *b)
{
    if(!c790_pcie_audit_same(a,b) || (a->status&0x30u)!=0x30u ||
       a->revision!=0x500u ||
       a->bar[0].lo!=0xfffff01cu || a->bar[0].hi!=0xffu ||
       a->bar[0].remap_lo!=0x00130001u || a->bar[0].remap_hi!=0x10u ||
       a->bar[1].lo!=0x15u || a->bar[1].hi!=0x10u ||
       a->bar[1].remap_lo!=1u || a->bar[1].remap_hi!=0u ||
       (a->misc&0xf8000000u)!=0xa8000000u) return 0;
    for(unsigned i=2;i<C790_PCIE_BARS;++i)
        if(a->bar[i].lo || a->bar[i].hi ||
           a->bar[i].remap_lo || a->bar[i].remap_hi) return 0;
    return 1;
}
static inline uint32_t c790_runtime_slot_hash(const volatile uint8_t *p,
                                             unsigned length)
{
    uint32_t v=2166136261u;
    for(unsigned i=0;i<length;++i) v=(v^p[i])*16777619u;
    return v;
}
#endif
