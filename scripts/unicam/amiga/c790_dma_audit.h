/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Read-only layout validation for the explicitly reserved test buffer.
 * This is not sufficient authorization to enable DMA.
 */
#ifndef C790_DMA_AUDIT_H
#define C790_DMA_AUDIT_H
#include <stdint.h>
#include <stddef.h>

#define C790_DMA_SIZE 0x00800000u
#define C790_DMA_LIMIT 0x3c000000u
#define C790_DMA_ALIGN 0x00200000u

static inline uint32_t c790_dma_be32(const unsigned char *p)
{
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
           ((uint32_t)p[2]<<8)|p[3];
}

static inline uint64_t c790_dma_cells(const unsigned char *p,unsigned n)
{
    uint64_t v=0;
    while(n--) { v=(v<<32)|c790_dma_be32(p); p+=4; }
    return v;
}

static inline int c790_dma_bounds(uint32_t base,uint32_t size)
{
    return size==C790_DMA_SIZE && base>=0x01200000u &&
           !(base&(C790_DMA_ALIGN-1u)) &&
           base<=C790_DMA_LIMIT-size;
}

/* Return 1 only for a valid list of nonoverlapping guest memory ranges
 * relative to the reservation and its preceding 2 MiB guard hole.
 * Reject malformed cells and overflow; require at least one RAM range. */
static inline int c790_dma_memory_disjoint(const unsigned char *p,size_t n,
                                  unsigned ac,unsigned sc,uint32_t base)
{
    size_t entry=4u*(ac+sc);
    uint64_t guard=(uint64_t)base-C790_DMA_ALIGN;
    uint64_t limit=(uint64_t)base+C790_DMA_SIZE;
    if(!c790_dma_bounds(base,C790_DMA_SIZE)||!p||!n||
       ac<1||ac>2||sc<1||sc>2||n%entry) return 0;
    while(n) {
        uint64_t a=c790_dma_cells(p,ac);
        uint64_t s=c790_dma_cells(p+4u*ac,sc);
        if(!s||s>UINT64_MAX-a||(a<limit&&a+s>guard)) return 0;
        p+=entry; n-=entry;
    }
    return 1;
}

static inline int c790_dma_other_disjoint(uint32_t base,
                                  const unsigned char *p,size_t n)
{
    uint64_t a,s;
    if(!p) return n==0;
    if(n!=8) return 0;
    a=c790_dma_be32(p); s=c790_dma_be32(p+4);
    if(!a||!s||a+s>0x40000000ULL) return 0;
    return a+s<=base || a>=(uint64_t)base+C790_DMA_SIZE;
}
#endif
