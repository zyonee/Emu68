/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot frame result, native big-endian DT cells.
 */
#ifndef C790_FRAME_REPORT_H
#define C790_FRAME_REPORT_H
#include <stdint.h>
#include "c790_dma_audit.h"

#define C790_FRAME_SLOT_LEN 0x00170000u
#define C790_FRAME_SLOT2_OFF 0x00280000u
/* Separate bounded guest and native endurance runs. */
#define C790_LIVE_SUSTAINED_FRAMES 1200u
#define C790_NATIVE_SHORT_FRAMES 8u
#define C790_NATIVE_MEDIUM_FRAMES 120u

enum { C790_FRAME_PASS, C790_FRAME_NOT_RUN, C790_FRAME_INIT,
       C790_FRAME_TIMING, C790_FRAME_MEMORY, C790_FRAME_PHY,
       C790_FRAME_EVIDENCE, C790_FRAME_FATAL };
#define C790_BURST_FRAMES 4u
#define C790_RUN_FRAMES 60u
#define C790_ENDURANCE_FRAMES 240u
/* Version 7 retains the same 102-cell layout; it identifies the
 * explicit longer test so a 60-frame result cannot pass as 240. */
static inline unsigned c790_run_target(unsigned version)
{
    /* Version 11 is the native full-rate endurance trial. */
    if(version==11u) return C790_LIVE_SUSTAINED_FRAMES;
    return version==10u?C790_NATIVE_MEDIUM_FRAMES:version==9u?C790_NATIVE_SHORT_FRAMES:version==8u?C790_LIVE_SUSTAINED_FRAMES:version==7u?C790_ENDURANCE_FRAMES:C790_RUN_FRAMES;
}
struct c790_burst_entry {
    uint32_t status,debug,id,rows,changed,hash,tail;
};
struct c790_frame_report {
    uint32_t version,result,base,width,height,stride,length;
    uint32_t link,vi,link_after,vi_after,width_after,height_after;
    uint32_t init_result,phy_result,zero_address,bme_armed,command_after;
    uint32_t muted,stopped,status,debug,frame_id,polls,ack;
    uint32_t changed,guards,hash,active_lo,active_hi,active_ctrl;
    uint32_t rx_after,stop_after;
    uint32_t first_status,first_debug,first_id,first_ack,first_changed;
    uint32_t first_hash,second_attempted,second_armed;
    uint32_t first_rows,second_rows,second_tail_changed,first_tail_changed;
    uint32_t first_end_lo,first_end_hi,second_length_read,second_stride_read;
    uint32_t second_address_kind;
    uint32_t burst_count,burst_attempt,burst_stage,burst_fault;
    struct c790_burst_entry burst[C790_BURST_FRAMES];
    uint32_t run_prepared,run_attempt,run_completed,run_fault;
    uint32_t run_first_debug,run_last_debug,run_last_lo,run_last_hi;
    uint32_t run_elapsed_us,run_min_gap_us,run_max_gap_us;
    uint32_t run_slot0_rows,run_slot0_changed,run_slot0_hash;
    uint32_t run_first_ack_us,run_max_rearm_us;
    uint32_t run_gap_le25,run_gap_le50,run_gap_over50,run_gap_sum_us;
};
static inline uint32_t c790_frame_hash_word(uint32_t hash,uint32_t word)
{
    for(unsigned i=0;i<4;++i) {
        hash=(hash^(word&255u))*16777619u;
        word>>=8;
    }
    return hash;
}
/* Read an unaligned DT property without assuming host byte order. */
static inline int c790_frame_decode(const unsigned char *p,unsigned n,
                                    struct c790_frame_report *r)
{
    uint32_t v[102];
    if(!p || n!=sizeof v || sizeof *r!=sizeof v) return 0;
    for(unsigned i=0;i<102;++i) v[i]=c790_dma_be32(p+4*i);
    /* Keep this shared header independent of hosted libc headers. */
    unsigned char *dst=(unsigned char *)r;
    const unsigned char *src=(const unsigned char *)v;
    for(unsigned i=0;i<sizeof v;++i) dst[i]=src[i];
    return r->version==6 || r->version==7 || r->version==8 || r->version==9 || r->version==10 || r->version==11;
}
/* Every entry after startup must contain the complete geometry. */
static inline int c790_burst_export_ok(const struct c790_frame_report *r)
{
    if(r->burst_count!=C790_BURST_FRAMES || r->burst_attempt!=C790_BURST_FRAMES ||
       r->burst_stage!=4 || r->burst_fault) return 0;
    for(unsigned i=0;i<C790_BURST_FRAMES;++i) {
        const struct c790_burst_entry *e=&r->burst[i];
        if(!(e->status&0x100u) || (e->status&0x00700000u) ||
           !e->rows || e->rows>r->height || (i && e->rows!=r->height) ||
           !e->changed || e->changed>r->length/4u || e->tail) return 0;
    }
    return 1;
}
static inline int c790_run_export_ok(const struct c790_frame_report *r)
{
    if(!r->height || r->height>601u || !r->stride || r->stride>2400u)
        return 0;
    const uint64_t end=(0x1000000000ULL+r->base+C790_FRAME_SLOT2_OFF+
        (uint64_t)r->height*r->stride-16u)>>4;
    const unsigned target=c790_run_target(r->version);
    return r->run_prepared==1 && r->run_attempt==target &&
        r->run_completed==target && !r->run_fault &&
        r->run_first_debug==r->burst[3].debug &&
        (r->run_last_debug>>16)==(((r->run_first_debug>>16)+target)&
                                   (r->version>=7?0xffffu:UINT32_MAX)) &&
        (r->run_last_debug&0xffffu)==(((r->run_first_debug&0xffffu)+target*r->height)&
                                      (r->version>=7?0xffffu:UINT32_MAX)) &&
        r->run_last_lo==(uint32_t)end && r->run_last_hi==(uint32_t)(end>>32) &&
        r->run_elapsed_us && r->run_min_gap_us && r->run_first_ack_us &&
        r->run_gap_le25<target && r->run_gap_le50<target &&
        r->run_gap_over50<target &&
        r->run_gap_le25+r->run_gap_le50+r->run_gap_over50==target-1u &&
        r->run_gap_sum_us<=r->run_elapsed_us &&
        r->run_first_ack_us<=r->run_elapsed_us-r->run_gap_sum_us &&
        r->run_max_gap_us>=r->run_min_gap_us &&
        r->run_slot0_rows==r->height && r->second_rows==r->height &&
        r->run_slot0_changed && r->changed &&
        r->run_slot0_changed<=r->length/4u && r->changed<=r->length/4u;
}
static inline int c790_frame_export_ok(const struct c790_frame_report *r)
{
    return (r->version==6 || r->version==7) && r->result==C790_FRAME_PASS && c790_burst_export_ok(r) && c790_run_export_ok(r) &&
       r->base==0x3b000000u && r->length==C790_FRAME_SLOT_LEN &&
       ((r->width==720u && (r->height==576u || r->height==577u)) ||
        (r->width==800u && (r->height==600u || r->height==601u))) &&
       r->stride==((r->width*3u+15u)&~15u) && !(r->vi&1u) &&
       r->width_after==r->width && r->height_after==r->height &&
       r->vi_after==r->vi && (r->link&0x87u)==0x87u &&
       (r->link_after&0x87u)==0x87u &&
       r->bme_armed==1 && r->command_after==0x142u &&
       !r->phy_result && r->muted==1 && r->stopped==1 && r->ack==1 &&
       (r->status&0x100u) && !(r->status&0x00700000u) &&
       r->first_ack==1 && r->second_attempted==1 && r->second_armed==1 &&
       r->second_address_kind>=1 && r->second_address_kind<=3 &&
       r->second_length_read==(r->length>>4) &&
       r->second_stride_read==(r->stride>>4) &&
       (r->second_address_kind!=3 || r->first_rows==(r->first_debug&0xffffu)) &&
       r->changed && r->changed<=r->length/4u && !r->guards &&
       r->first_rows<=r->height && r->second_rows<=r->height &&
       !r->first_tail_changed && !r->second_tail_changed;
}
#endif
