/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Read-only CSI provenance checks; never authorizes DMA.
 */
#ifndef C790_RESTART_AUDIT_H
#define C790_RESTART_AUDIT_H
#include "c790_runtime_capture.h"

struct c790_restart_evidence {
    uint32_t first_lines,second_lines,debug,lo,hi;
};

static inline uint64_t c790_audit_end(const struct c790_frame_report *f,
                                      unsigned off,unsigned lines)
{
    return (0x1000000000ULL+f->base+off+(uint64_t)lines*f->stride-16u)>>4;
}
static inline int c790_audit_delta(uint32_t before,uint32_t after,unsigned lines)
{
    return (((after>>16)-(before>>16))&0xffffu)==1 &&
        ((after-before)&0xffffu)==lines;
}
/* DT arrays decoded individually, avoiding native struct aliasing. */
static inline int c790_audit_cells(const unsigned char *p,unsigned n,
                                   uint32_t *v,unsigned count)
{
    if(!p || n!=count*4u) return 0;
    for(unsigned i=0;i<count;++i) v[i]=c790_dma_be32(p+4*i);
    return 1;
}
static inline int c790_audit_proof(const struct c790_frame_report *f,
    const uint32_t q[25],const uint32_t pair[19],const uint32_t r[61],
    struct c790_restart_evidence *e)
{
    if(f->version!=7 || !c790_frame_export_ok(f)) return 0;
    if(q[0]!=1 || q[1] || q[2]!=1 || q[3]!=1 || q[4]!=1 ||
       q[5]!=1 || q[6]!=1 || q[7]!=1 || !q[8] ||
       !(q[9]&C790_FE_ACK) || (q[9]&C790_ERRORS) ||
       q[10]!=f->run_last_debug || !q[14] || q[14]>f->height ||
       q[15]!=q[14] || !q[16] || q[16]>q[14]*f->stride/4 ||
       q[18] || q[20] || q[21]!=1 || q[22]!=0x142 ||
       q[24]<1 || q[24]>2 ||
       !c790_audit_delta(q[10],q[11],q[14]) ||
       (((uint64_t)q[13]<<32)|q[12])!=c790_audit_end(f,C790_CAP_OFF,q[14]))
        return 0;
    if(pair[0]!=1 || pair[1] || pair[2]!=1 || pair[3]!=1 ||
       pair[4]!=1 || pair[5]!=1 || !pair[6] ||
       !(pair[7]&C790_FE_ACK) || (pair[7]&C790_ERRORS) ||
       pair[8]!=q[11] || pair[9]!=q[23] ||
       pair[12]!=f->height || pair[13]!=pair[12] ||
       !pair[14] || pair[14]>pair[12]*f->stride/4 ||
       pair[15]!=q[19] || pair[16] || pair[17]<1 || pair[17]>2 ||
       pair[18]!=1 || !c790_audit_delta(pair[8],pair[9],pair[12]) ||
       (((uint64_t)pair[11]<<32)|pair[10])!=c790_audit_end(f,C790_FRAME_SLOT2_OFF,pair[12]))
        return 0;
    /* Restart report: original slot hashes and exact final latch. */
    if(r[0]!=1 || r[1] || r[2]!=1 || r[3]!=1 || r[4]!=1 ||
       r[5]!=0x142 ||
       (((uint64_t)r[7]<<32)|r[6])!=((0x1000000000ULL+f->base+C790_CAP_OFF)>>4) ||
       r[14]!=f->run_last_lo || r[15]!=f->run_last_hi ||
       r[20]!=f->run_last_debug || r[8]<1 || r[8]>2 || r[9]<1 || r[9]>2 ||
       r[10]!=f->run_slot0_hash || r[11]!=f->hash || r[12] ||
       (r[49]!=0 && r[49]!=8) || r[50]!=pair[10] || r[51]!=pair[11] ||
       r[52]!=(f->length>>4) || r[53]!=(f->stride>>4) ||
       r[54]!=((f->height<<16)|f->width) ||
       (r[55]&C790_ERRORS) || r[56]!=pair[9]) return 0;
    *e=(struct c790_restart_evidence){q[14],pair[12],pair[9],pair[10],pair[11]};
    return 1;
}
static inline int c790_audit_latch(const struct c790_frame_report *f,
    const struct c790_restart_evidence *e,const struct c790_rt_latch *l)
{
    return (l->ctrl==0 || l->ctrl==8) &&
        l->lo==e->lo && l->hi==e->hi && l->debug==e->debug &&
        l->length==(f->length>>4) && l->stride==(f->stride>>4) &&
        l->size==((f->height<<16)|f->width) &&
        !(l->status&~(C790_CH_MASK|C790_RT_HIST_DISCARD)) &&
        !((l->discard[0]|l->discard[3])&C790_RT_DISCARD_AMOUNT);
}
#endif
