#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_dma_audit.h"
static void be(unsigned char *p,uint32_t v)
{
    p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v;
}
int main(void)
{
    unsigned char mem[32]={0},other[8]={0};
    uint32_t b=0x3b000000;
    assert(c790_dma_bounds(b,C790_DMA_SIZE));
    assert(!c790_dma_bounds(0,C790_DMA_SIZE));
    assert(!c790_dma_bounds(b+1,C790_DMA_SIZE));
    assert(!c790_dma_bounds(0x3be00000,C790_DMA_SIZE));
    assert(!c790_dma_bounds(b,0x200000));
    /* two 64-bit ranges, the first ends at the lower guard boundary */
    be(mem+4,0x01000000); be(mem+12,b-0x200000-0x01000000);
    be(mem+20,0x42000000); be(mem+28,0x10000000);
    assert(c790_dma_memory_disjoint(mem,sizeof(mem),2,2,b));
    assert(!c790_dma_memory_disjoint(mem,31,2,2,b));
    assert(!c790_dma_memory_disjoint(mem,32,0,0,b));
    be(mem+12,b-0x200000-0x01000000+1);
    assert(!c790_dma_memory_disjoint(mem,32,2,2,b));
    be(mem+4,b); be(mem+12,1);
    assert(!c790_dma_memory_disjoint(mem,32,2,2,b));
    be(mem,0xffffffff); be(mem+4,0xffffffff); be(mem+12,2);
    assert(!c790_dma_memory_disjoint(mem,32,2,2,b));
    be(other,0x3c000000); be(other+4,0x01000000);
    assert(c790_dma_other_disjoint(b,other,8));
    be(other,b+1);
    assert(!c790_dma_other_disjoint(b,other,8));
    assert(!c790_dma_other_disjoint(b,other,7));
    assert(c790_dma_other_disjoint(b,NULL,0));
    puts("CM5-U5A: buffer bounds, RAM guard, overlap and malformed ranges passed");
}
