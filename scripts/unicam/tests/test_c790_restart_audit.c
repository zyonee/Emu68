#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_restart_audit.h"
int main(void) {
    uint32_t f[]={0x00000007u,0x00000000u,0x3b000000u,0x00000320u,0x00000259u,0x00000960u,0x00170000u,0x0000008fu,0x00000000u,0x0000008fu,0x00000000u,0x00000320u,0x00000259u,0x00000000u,0x00000000u,0x00000000u,0x00000001u,0x00000142u,0x00000001u,0x00000001u,0x01800111u,0x00f43b9eu,0xa8ff0000u,0x00000001u,0x00000001u,0x00058098u,0x00000000u,0xe158c3e5u,0x03b1aa81u,0x00000001u,0x2000b201u,0x00010000u,0x00010001u,0x01800111u,0x00010123u,0xb2330000u,0x00000001u,0x0002aa08u,0x5479a5a5u,0x00000001u,0x00000001u,0x00000123u,0x00000259u,0x00000000u,0x00000000u,0x03b1aa81u,0x00000001u,0x00017000u,0x00000096u,0x00000003u,0x00000004u,0x00000004u,0x00000004u,0x00000000u,0x01800111u,0x00010123u,0xb2330000u,0x00000123u,0x0002aa08u,0x5479a5a5u,0x00000000u,0x01800111u,0x0002037cu,0x62440000u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x01800111u,0x000305d5u,0xf9960000u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x01800111u,0x0004082eu,0x84460000u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x00000001u,0x000000f0u,0x000000f0u,0x00000000u,0x0004082eu,0x00f43b9eu,0x03b3e025u,0x00000001u,0x005bebf6u,0x00004ec6u,0x0000755au,0x00000259u,0x00058098u,0xe158c3e5u,0x00007156u,0x00000015u,0x00000078u,0x00000077u,0x00000000u,0x005b7a28u};
    uint32_t q[]={0x00000001u,0x00000000u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x00000343u,0x01800111u,0x00f43b9eu,0x00f53cabu,0x03b19d9du,0x00000001u,0x0000010du,0x0000010du,0x00027678u,0x3f615365u,0x00000000u,0xe158c3e5u,0x00000000u,0x00000001u,0x00000142u,0x00f63f04u,0x00000002u};
    uint32_t pair[]={0x00000001u,0x00000000u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x0000095cu,0x01800111u,0x00f53cabu,0x00f63f04u,0x03b3e025u,0x00000001u,0x00000259u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x00000002u,0x00000001u};
    uint32_t r[]={0x00000001u,0x00000000u,0x00000001u,0x00000001u,0x00000001u,0x00000142u,0x03b10000u,0x00000001u,0x00000002u,0x00000002u,0xe158c3e5u,0xe158c3e5u,0x00000000u,0x00000000u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800111u,0x00f43b9eu,0x00000000u,0x240cf9f4u,0x36000182u,0x00000000u,0x00000000u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800000u,0x00f43b9eu,0x00000000u,0x240cf9f4u,0x36000182u,0x00000000u,0x2000b201u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800000u,0x00f43b9eu,0x00000000u,0x240cf9f4u,0x36000182u,0x00000000u,0x00000000u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800111u,0x00f63f04u,0x00000000u,0x240cfa62u,0x36000185u,0x00000000u};
    struct c790_frame_report frame;
    unsigned char *dst=(unsigned char *)&frame,*src=(unsigned char *)f;
    for(unsigned i=0;i<sizeof frame;++i) dst[i]=src[i];
    struct c790_restart_evidence e;
    assert(c790_audit_proof(&frame,q,pair,r,&e));
    assert(e.first_lines==269 && e.second_lines==601 && e.debug==0x00f63f04);
    struct c790_rt_latch l={.lo=e.lo,.hi=e.hi,.debug=e.debug,
        .length=frame.length>>4,.stride=frame.stride>>4,
        .size=(frame.height<<16)|frame.width,.status=0x01800111};
    assert(c790_audit_latch(&frame,&e,&l));
    ++l.debug;assert(!c790_audit_latch(&frame,&e,&l));--l.debug;
    ++l.lo;assert(!c790_audit_latch(&frame,&e,&l));--l.lo;
    l.ctrl=1;assert(!c790_audit_latch(&frame,&e,&l));l.ctrl=0;
    l.status|=C790_ERRORS;assert(!c790_audit_latch(&frame,&e,&l));l.status=0x01800111;
    l.discard[0]=1;assert(!c790_audit_latch(&frame,&e,&l));
    unsigned qi[]={1,4,5,10,11,12,14,15,18,20,21,22,23};
    for(unsigned i=0;i<sizeof qi/sizeof *qi;++i) {
        unsigned j=qi[i];q[j]^=1;assert(!c790_audit_proof(&frame,q,pair,r,&e));q[j]^=1;
    }
    unsigned pi[]={1,4,5,8,9,10,12,13,15,16,18};
    for(unsigned i=0;i<sizeof pi/sizeof *pi;++i) {
        unsigned j=pi[i];pair[j]^=1;assert(!c790_audit_proof(&frame,q,pair,r,&e));pair[j]^=1;
    }
    unsigned ri[]={1,4,5,10,11,12,50,51,52,53,54,56};
    for(unsigned i=0;i<sizeof ri/sizeof *ri;++i) {
        unsigned j=ri[i];r[j]^=1;assert(!c790_audit_proof(&frame,q,pair,r,&e));r[j]^=1;
    }
    puts("CM5-U11A: actual 800x601 U10D evidence, tampered proof, live latch, pointer, control and error rejection passed");
    return 0;
}
