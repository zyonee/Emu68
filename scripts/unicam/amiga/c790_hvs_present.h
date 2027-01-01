/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Diagnostic only: a unity BGR888 plane in VideoCore.card's D0 blank
 * slot. Never write the channel head, timing, UPM configuration or RTG list.
 * Layout follows upstream VC7_InitHVS, VC7_SetSwitch and
 * vc7_rebuild_rtg_dlist. Not a driver ownership protocol.
 */
#ifndef C790_HVS_PRESENT_H
#define C790_HVS_PRESENT_H
#include "c790_hvs_owner.h"
#include "c790_capture.h"
#define C790_PRESENT_VERSION 0x2454u
#define C790_PRESENT_HEAD (C790_HVS_BASE+0x110u)
#define C790_PRESENT_CTRL (C790_HVS_BASE+0x100u)
#define C790_PRESENT_STATUS (C790_HVS_BASE+0x118u)
#define C790_PRESENT_RTG (C790_HVS_BASE+0x4800u)
#define C790_PRESENT_BLANK (C790_HVS_BASE+0x4a00u)
#define C790_PRESENT_END 0x80000000u
#define C790_PRESENT_CTL 0x480cc005u
#define C790_PRESENT_W 640u
#define C790_PRESENT_H 480u
#define C790_PRESENT_PITCH (C790_PRESENT_W*3u)
#define C790_PRESENT_BYTES (C790_PRESENT_PITCH*C790_PRESENT_H)
#define C790_PRESENT_OFFSET 0x00410000u
#define C790_PRESENT_ADDR (0x3b000000u+C790_PRESENT_OFFSET)
#define C790_PRESENT_WORDS 9u
#if C790_PRESENT_OFFSET < 0x00400000u || C790_PRESENT_OFFSET+C790_PRESENT_BYTES > C790_DMA_SIZE
#error Test pattern must remain in the upper reserved region
#endif

struct c790_present_io {
    uint32_t (*read)(uint32_t);
    void (*write)(uint32_t,uint32_t);
    uint32_t vcbase,vcsize;
};
struct c790_present_state {
    uint32_t saved[C790_PRESENT_WORDS],plane[C790_PRESENT_WORDS];
    unsigned touched,attempted,published;
};

static inline uint32_t c790_present_word(unsigned offset)
{
    /* Byte order B,G,R; the 80-pixel bars are 240-byte aligned. */
    const unsigned bar=(offset%C790_PRESENT_PITCH)/240u;
    const unsigned phase=offset%3u;
    static const unsigned rgb[8]={7,6,3,2,5,4,1,0};
    uint32_t v=0;
    for(unsigned b=0;b<4;++b)
        if(rgb[bar]&(1u<<((phase+b)%3u))) v|=255u<<(8u*b);
    return v;
}

static inline int c790_present_mode(const struct c790_present_io *io)
{
    return io->read(C790_HVS_BASE)==C790_PRESENT_VERSION &&
        (io->read(C790_PRESENT_CTRL)&0x1fff1fffu)==((1919u<<16)|1079u);
}
static inline int c790_present_rtg(const struct c790_present_io *io)
{
    if(!c790_present_mode(io) || io->read(C790_PRESENT_HEAD)!=C790_HVS_RTG_HEAD ||
       io->read(C790_PRESENT_RTG)!=0x480cc007u ||
       io->read(C790_PRESENT_RTG+4u)!=0 ||
       io->read(C790_PRESENT_RTG+12u)!=((1079u<<16)|1919u) ||
       io->read(C790_PRESENT_RTG+20u)!=0) return 0;
    const uint32_t addr=io->read(C790_PRESENT_RTG+24u);
    const uint32_t pitch=io->read(C790_PRESENT_RTG+28u);
    const uint64_t end=(uint64_t)addr+(uint64_t)pitch*1079u+1920u*4u;
    return pitch>=1920u*4u && pitch<=32768u && !(pitch&3u) &&
        io->vcsize && addr>=io->vcbase && end<=(uint64_t)io->vcbase+io->vcsize &&
        io->read(C790_PRESENT_HEAD)==C790_HVS_RTG_HEAD;
}

static inline int c790_present_begin(const struct c790_present_io *io,
    struct c790_present_state *s)
{
    *s=(struct c790_present_state){0};
    if(!c790_present_rtg(io)) return 0;
    for(unsigned i=0;i<C790_PRESENT_WORDS;++i)
        s->saved[i]=io->read(C790_PRESENT_BLANK+4u*i);
    if(s->saved[0]!=C790_PRESENT_END || !c790_present_rtg(io)) return 0;
    s->plane[0]=C790_PRESENT_CTL;
    s->plane[1]=(300u<<16)|640u;
    s->plane[2]=0xfff0u;
    s->plane[3]=((C790_PRESENT_H-1u)<<16)|(C790_PRESENT_W-1u);
    s->plane[4]=0xc0c0c0c0u;
    s->plane[5]=0; /* same UPM slot as RTG; mutually exclusive plane lists */
    s->plane[6]=C790_PRESENT_ADDR;
    s->plane[7]=C790_PRESENT_PITCH;
    s->plane[8]=C790_PRESENT_END;
    /* END stays first until all body words including final END are
     * verified. No task switch during this short transaction. */
    for(unsigned i=8;i>0;--i) {
        if(io->read(C790_PRESENT_HEAD)!=C790_HVS_RTG_HEAD ||
           io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END ||
           io->read(C790_PRESENT_BLANK+4u*i)!=s->saved[i]) return 0;
        s->touched|=1u<<i;
        io->write(C790_PRESENT_BLANK+4u*i,s->plane[i]);
        if(io->read(C790_PRESENT_BLANK+4u*i)!=s->plane[i]) return 0;
    }
    if(!c790_present_rtg(io) || io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END) return 0;
    s->attempted=1;
    s->touched|=1u;
    io->write(C790_PRESENT_BLANK,s->plane[0]);
    s->published=io->read(C790_PRESENT_BLANK)==s->plane[0];
    return s->published && c790_present_rtg(io);
}

static inline int c790_present_selected(const struct c790_present_io *io,
    const struct c790_present_state *s)
{
    if(!s->published || !c790_present_mode(io) ||
       io->read(C790_PRESENT_HEAD)!=C790_HVS_BLANK_HEAD) return 0;
    for(unsigned i=0;i<C790_PRESENT_WORDS;++i)
        if(i!=4 && io->read(C790_PRESENT_BLANK+i*4u)!=s->plane[i]) return 0;
    return io->read(C790_PRESENT_HEAD)==C790_HVS_BLANK_HEAD;
}

/* Requires RTG selected at four successive frame-counter advances and
 * the caller preventing task switches during restoration. If an
 * unexpected writer changed an immutable list word, preserve the
 * scratch reservation rather than overwriting unknown ownership. */
static inline int c790_present_restore(const struct c790_present_io *io,
    const struct c790_present_state *s,unsigned drained)
{
    if(!s->touched) return 1;
    if(drained<4u || !c790_present_rtg(io)) return 0;
    for(unsigned i=0;i<C790_PRESENT_WORDS;++i) {
        const uint32_t word=io->read(C790_PRESENT_BLANK+i*4u);
        if(i==4 && s->attempted) continue; /* HVS context writeback */
        if(word!=s->saved[i] && (!(s->touched&(1u<<i)) || word!=s->plane[i]))
            return 0;
    }
    /* Withdraw VALID first; only then restore the dormant body. */
    if(io->read(C790_PRESENT_HEAD)!=C790_HVS_RTG_HEAD) return 0;
    io->write(C790_PRESENT_BLANK,C790_PRESENT_END);
    if(io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END) return 0;
    for(unsigned i=1;i<C790_PRESENT_WORDS;++i) if(s->touched&(1u<<i)) {
        if(io->read(C790_PRESENT_HEAD)!=C790_HVS_RTG_HEAD) return 0;
        io->write(C790_PRESENT_BLANK+i*4u,s->saved[i]);
        if(io->read(C790_PRESENT_BLANK+i*4u)!=s->saved[i]) return 0;
    }
    for(unsigned i=0;i<C790_PRESENT_WORDS;++i)
        if(io->read(C790_PRESENT_BLANK+i*4u)!=s->saved[i]) return 0;
    return c790_present_rtg(io);
}
#endif
