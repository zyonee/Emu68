#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_runtime_audit.h"

static unsigned reads;
static uint32_t rd(uint32_t a)
{
    /* Explicit offset allowlist independent of the production iteration. */
    static const uint32_t offsets[]={
        0x4008,0x4068,0x406c,0x40a4,
        0x402c,0x4030,0x40ac,0x40b0,
        0x4034,0x4038,0x40b4,0x40b8,
        0x403c,0x4040,0x40bc,0x40c0,
        0x40d4,0x40d8,0x410c,0x4110,
        0x40dc,0x40e0,0x4114,0x4118,
        0x40e4,0x40e8,0x411c,0x4120,
        0x40ec,0x40f0,0x4124,0x4128,
        0x40f4,0x40f8,0x412c,0x4130,
        0x40fc,0x4100,0x4134,0x4138,
        0x4104,0x4108,0x413c,0x4140
    };
    assert(reads<sizeof(offsets)/sizeof(offsets[0]));
    assert(a==C790_PCIE2+offsets[reads++]);
    return a-C790_PCIE2;
}
int main(void)
{
    struct c790_pcie_audit a,b;
    c790_pcie_audit_read(&a,rd); assert(reads==44);
    reads=0;c790_pcie_audit_read(&b,rd);
    assert(c790_pcie_audit_same(&a,&b));
    b.bar[9].remap_hi^=1;
    assert(!c790_pcie_audit_same(&a,&b));
    b=a;b.status^=0x10;
    assert(!c790_pcie_audit_same(&a,&b));
    assert(c790_pcie_bar_size(0)==0);
    assert(c790_pcie_bar_size(8)==0x800000ULL);
    assert(c790_pcie_bar_size(21)==0x1000000000ULL);
    for(unsigned i=22;i<28;++i) assert(!c790_pcie_bar_size(i));
    for(unsigned i=28;i<32;++i) assert(c790_pcie_bar_size(i)==(4096ULL<<(i-28)));
    a=(struct c790_pcie_audit){.misc=0xa8263480,.status=0x30,
        .revision=0x500,.bar={{0xfffff01c,0xff,0x00130001,0x10},
                            {0x15,0x10,1,0}}};
    b=a; assert(c790_runtime_mapping_ok(&a,&b));
    b.bar[1].lo^=1; assert(!c790_runtime_mapping_ok(&a,&b));
    a=b; assert(!c790_runtime_mapping_ok(&a,&b));
    a.bar[1].lo=0x15;
    b=a; b.bar[9].remap_hi=1; assert(!c790_runtime_mapping_ok(&a,&b));
    a=b; assert(!c790_runtime_mapping_ok(&a,&b));
    a.bar[9].remap_hi=0; a.status=0x10; b=a;
    assert(!c790_runtime_mapping_ok(&a,&b));
    const uint8_t bytes[]={0x61,0x62,0x63};
    assert(c790_runtime_slot_hash(bytes,3)==0x1a47e90bu);
    assert(c790_runtime_slot_hash(bytes,0)==2166136261u);
    puts("CM5-U9B: shared mapping identity, unstable/invalid mapping rejection and stopped-slot hash passed");
    puts("CM5-U5C: 44 read-only register offsets, window sizes and snapshot consistency passed");
    return 0;
}
