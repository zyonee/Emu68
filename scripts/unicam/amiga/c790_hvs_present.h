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
#include "c790_frame_report.h"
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
#define C790_PRESENT_OFFSET_B (C790_PRESENT_OFFSET+C790_FRAME_SLOT_LEN)
#define C790_PRESENT_ADDR_B (0x3b000000u+C790_PRESENT_OFFSET_B)
#define C790_PRESENT_WORDS 9u
#define C790_PRESENT_MAX_BYTES (800u*601u*3u)
#define C790_PRESENT_SOURCE (0x3b000000u+C790_FRAME_SLOT2_OFF)
#if C790_PRESENT_OFFSET < 0x00400000u || C790_PRESENT_OFFSET_B+C790_PRESENT_MAX_BYTES > C790_DMA_SIZE || C790_PRESENT_MAX_BYTES > C790_FRAME_SLOT_LEN || C790_FRAME_SLOT2_OFF+C790_FRAME_SLOT_LEN > C790_PRESENT_OFFSET
#error Test image must remain in the upper reserved region, disjoint from the source
#endif

static inline int c790_present_extents(unsigned a,unsigned b)
{
    return a<=C790_PRESENT_MAX_BYTES && b<=C790_PRESENT_MAX_BYTES &&
        !(a&3u) && !(b&3u) && (!b || a==b);
}

static inline int c790_present_scratch_word(unsigned i,unsigned a,unsigned b)
{
    return (i>=C790_PRESENT_OFFSET && i<C790_PRESENT_OFFSET+a) ||
        (i>=C790_PRESENT_OFFSET_B && i<C790_PRESENT_OFFSET_B+b);
}

struct c790_present_io {
    uint32_t (*read)(uint32_t);
    void (*write)(uint32_t,uint32_t);
    uint32_t vcbase,vcsize;
};
struct c790_present_image {
    unsigned width,height,pitch;
};
static inline int c790_present_frame_layout(const struct c790_present_image *im)
{
    return im && ((im->width==720u && (im->height==576u || im->height==577u)) ||
                  (im->width==800u && (im->height==600u || im->height==601u))) &&
        im->pitch==im->width*3u;
}
static inline int c790_present_layout(const struct c790_present_image *im)
{
    return c790_present_frame_layout(im) ||
        (im && im->width==C790_PRESENT_W && im->height==C790_PRESENT_H &&
         im->pitch==C790_PRESENT_PITCH);
}
struct c790_present_copy {
    uint32_t slot_hash,active_hash,dest_hash;
    unsigned nonzero_words,tail_errors,mismatch,touched;
};
enum { C790_PRESENT_COPY_OK,C790_PRESENT_COPY_LAYOUT,C790_PRESENT_COPY_HASH,
       C790_PRESENT_COPY_BLACK,C790_PRESENT_COPY_READBACK };

/* Compute a full-slot FNV-1a hash exactly as the native boot report does.
 * Black is a legitimate capture, but not visual scanout evidence.
 * Refuse before touching the destination if black, mismatched or dirty tail.
 * Copy only active packed BGR, then independently compare every word and
 * the active hash. Never write into a source slot or padding. */
static inline unsigned c790_present_copy_frame_to(const struct c790_present_io *io,
    const struct c790_present_image *im,uint32_t expected,uint32_t dest,struct c790_present_copy *r)
{
    if(!r) return C790_PRESENT_COPY_LAYOUT;
    *r=(struct c790_present_copy){0};
    if(!io || !io->read || !io->write || !c790_present_frame_layout(im) ||
       (dest!=C790_PRESENT_ADDR && dest!=C790_PRESENT_ADDR_B))
        return C790_PRESENT_COPY_LAYOUT;
    const unsigned bytes=im->pitch*im->height;
    r->slot_hash=2166136261u;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4u) {
        uint32_t v=io->read(C790_PRESENT_SOURCE+i);
        r->slot_hash=c790_frame_hash_word(r->slot_hash,v);
        if(i<bytes) {
            if(v) ++r->nonzero_words;
            if(i+4u==bytes) r->active_hash=r->slot_hash;
        } else if(v!=C790_CAP_FILL) ++r->tail_errors;
    }
    if(r->slot_hash!=expected || r->tail_errors) return C790_PRESENT_COPY_HASH;
    if(!r->nonzero_words) return C790_PRESENT_COPY_BLACK;
    if(dest==C790_PRESENT_ADDR_B)
        for(unsigned i=0;i<bytes;i+=4u)
            if(io->read(dest+i)!=C790_CAP_FILL) return C790_PRESENT_COPY_READBACK;
    r->touched=1;
    for(unsigned i=0;i<bytes;i+=4u)
        io->write(dest+i,io->read(C790_PRESENT_SOURCE+i));
    r->dest_hash=2166136261u;
    uint32_t source=2166136261u;
    for(unsigned i=0;i<bytes;i+=4u) {
        uint32_t a=io->read(C790_PRESENT_SOURCE+i),b=io->read(dest+i);
        source=c790_frame_hash_word(source,a);
        r->dest_hash=c790_frame_hash_word(r->dest_hash,b);
        if(a!=b) ++r->mismatch;
    }
    return r->mismatch || source!=r->active_hash || r->dest_hash!=r->active_hash?
        C790_PRESENT_COPY_READBACK:C790_PRESENT_COPY_OK;
}
static inline unsigned c790_present_copy_frame(const struct c790_present_io *io,
    const struct c790_present_image *im,uint32_t expected,struct c790_present_copy *r)
{
    return c790_present_copy_frame_to(io,im,expected,C790_PRESENT_ADDR,r);
}

/* Exact PAL geometry already qualified on this hardware. Start with a
 * visibly different gray plane which remains immutable throughout DMA. */
#define C790_OVERLAP_W 720u
#define C790_OVERLAP_H 577u
#define C790_OVERLAP_PITCH (C790_OVERLAP_W*3u)
#define C790_OVERLAP_BYTES (C790_OVERLAP_PITCH*C790_OVERLAP_H)
#define C790_OVERLAP_GRAY 0x60606060u
static inline int c790_present_overlap_layout(const struct c790_present_image *im)
{
    return im && im->width==C790_OVERLAP_W && im->height==C790_OVERLAP_H &&
        im->pitch==C790_OVERLAP_PITCH;
}
static inline int c790_present_gray(const struct c790_present_io *io)
{
    if(!io || !io->read) return 0;
    for(unsigned i=0;i<C790_OVERLAP_BYTES;i+=4u)
        if(io->read(C790_PRESENT_ADDR+i)!=C790_OVERLAP_GRAY) return 0;
    return 1;
}
static inline int c790_present_gray_prepare(const struct c790_present_io *io)
{
    if(!io || !io->read || !io->write) return 0;
    for(unsigned i=0;i<C790_OVERLAP_BYTES;i+=4u)
        if(io->read(C790_PRESENT_ADDR+i)!=C790_CAP_FILL) return 0;
    for(unsigned i=0;i<C790_OVERLAP_BYTES;i+=4u)
        io->write(C790_PRESENT_ADDR+i,C790_OVERLAP_GRAY);
    return c790_present_gray(io);
}
static inline int c790_present_live_frame_check(const struct c790_present_io *io,uint32_t expected)
{
    if(!io || !io->read || !c790_present_gray(io)) return 0;
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<C790_OVERLAP_BYTES;i+=4u) {
        uint32_t src=io->read(C790_PRESENT_SOURCE+i);
        if(src!=io->read(C790_PRESENT_ADDR_B+i)) return 0;
        hash=c790_frame_hash_word(hash,src);
    }
    return hash==expected;
}

/* An independent visible alternate buffer, not a second capture. The
 * complement of each packed BGR word is diagnostic only. Both buffers
 * remain immutable while HVS may read either of them. */
struct c790_present_pair {
    uint32_t normal_hash,alternate_hash;
    unsigned mismatch,touched;
};

static inline int c790_present_pair_check(const struct c790_present_io *io,
    const struct c790_present_image *im,uint32_t expected,
    struct c790_present_pair *r)
{
    if(!r || !io || !io->read || !c790_present_frame_layout(im)) return 0;
    r->normal_hash=r->alternate_hash=2166136261u;
    r->mismatch=0;
    for(unsigned i=0;i<im->pitch*im->height;i+=4u) {
        const uint32_t a=io->read(C790_PRESENT_ADDR+i);
        const uint32_t b=io->read(C790_PRESENT_ADDR_B+i);
        const uint32_t src=io->read(C790_PRESENT_SOURCE+i);
        if(a!=src || b!=~src) ++r->mismatch;
        r->normal_hash=c790_frame_hash_word(r->normal_hash,a);
        r->alternate_hash=c790_frame_hash_word(r->alternate_hash,b);
    }
    return !r->mismatch && r->normal_hash==expected;
}

static inline int c790_present_pair_prepare(const struct c790_present_io *io,
    const struct c790_present_image *im,uint32_t expected,
    struct c790_present_pair *r)
{
    if(!r) return 0;
    *r=(struct c790_present_pair){0};
    if(!io || !io->read || !io->write || !c790_present_frame_layout(im)) return 0;
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<im->pitch*im->height;i+=4u) {
        const uint32_t a=io->read(C790_PRESENT_ADDR+i);
        if(a!=io->read(C790_PRESENT_SOURCE+i) ||
           io->read(C790_PRESENT_ADDR_B+i)!=C790_CAP_FILL) return 0;
        hash=c790_frame_hash_word(hash,a);
    }
    if(hash!=expected) return 0;
    r->touched=1;
    for(unsigned i=0;i<im->pitch*im->height;i+=4u)
        io->write(C790_PRESENT_ADDR_B+i,~io->read(C790_PRESENT_ADDR+i));
    return c790_present_pair_check(io,im,expected,r);
}

struct c790_present_state {
    uint32_t saved[C790_PRESENT_WORDS],plane[C790_PRESENT_WORDS];
    unsigned touched,attempted,published,flip_attempted;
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
    struct c790_present_state *s,const struct c790_present_image *im)
{
    *s=(struct c790_present_state){0};
    if(!c790_present_layout(im) || !c790_present_rtg(io)) return 0;
    for(unsigned i=0;i<C790_PRESENT_WORDS;++i)
        s->saved[i]=io->read(C790_PRESENT_BLANK+4u*i);
    if(s->saved[0]!=C790_PRESENT_END || !c790_present_rtg(io)) return 0;
    s->plane[0]=C790_PRESENT_CTL;
    s->plane[1]=(((1080u-im->height)/2u)<<16)|((1920u-im->width)/2u);
    s->plane[2]=0xfff0u;
    s->plane[3]=((im->height-1u)<<16)|(im->width-1u);
    s->plane[4]=0xc0c0c0c0u;
    s->plane[5]=0; /* same UPM slot as RTG; mutually exclusive plane lists */
    s->plane[6]=C790_PRESENT_ADDR;
    s->plane[7]=im->pitch;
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

/* Read-only observation of the known A plane during capture. The
 * caller supplies the receiver active flag and DEBUG readback from
 * the ordinary mapping gates. Once ownership is lost it cannot be
 * reacquired inside the transaction. Count only consecutive active
 * observations, never infer an exact vblank or simultaneous cycle. */
struct c790_present_watch {
    const struct c790_present_io *io;
    const struct c790_present_state *state;
    int (*front)(void *);
    void *context;
    unsigned samples,active_samples,active_advances,rx_changes;
    unsigned prior_active,last_frame,failed;
    uint32_t last_debug;
};
static inline int c790_present_watch_sample(struct c790_present_watch *w,
    unsigned active,uint32_t debug)
{
    if(!w || w->failed) return 0;
    if(!w->io || !w->io->read || !w->state || !w->front || !w->front(w->context) ||
       w->state->plane[6]!=C790_PRESENT_ADDR ||
       !c790_present_selected(w->io,w->state)) {
        w->failed=1;
        return 0;
    }
    const unsigned f=(w->io->read(C790_PRESENT_STATUS)>>16)&63u;
    if(!w->front(w->context) || !c790_present_selected(w->io,w->state)) {
        w->failed=1;
        return 0;
    }
    ++w->samples;
    if(active) {
        ++w->active_samples;
        if(w->prior_active) {
            if(f!=w->last_frame) ++w->active_advances;
            if(debug!=w->last_debug) ++w->rx_changes;
        }
    }
    w->prior_active=active;w->last_frame=f;w->last_debug=debug;
    return 1;
}
static inline int c790_present_watch_proven(const struct c790_present_watch *w)
{
    return w && !w->failed && w->active_samples>=2u &&
        w->active_advances && w->rx_changes;
}

/* Only one aligned source-address word is changed. Both known
 * addresses must already contain immutable verified frames of identical
 * geometry. Neither head nor context nor source memory is written.
 * An observed frame advance is a pacing signal, not exact vblank. */
static inline int c790_present_flip(const struct c790_present_io *io,
    struct c790_present_state *s,uint32_t next)
{
    if(!s || !io || !io->read || !io->write ||
       (next!=C790_PRESENT_ADDR && next!=C790_PRESENT_ADDR_B) ||
       (s->plane[6]!=C790_PRESENT_ADDR && s->plane[6]!=C790_PRESENT_ADDR_B) ||
       next==s->plane[6] || !c790_present_selected(io,s)) return 0;
    const uint32_t old=s->plane[6];
    if(io->read(C790_PRESENT_HEAD)!=C790_HVS_BLANK_HEAD ||
       io->read(C790_PRESENT_BLANK+24u)!=old) return 0;
    s->flip_attempted=1;
    io->write(C790_PRESENT_BLANK+24u,next);
    const uint32_t got=io->read(C790_PRESENT_BLANK+24u);
    if(got!=next) return 0;
    s->plane[6]=next;
    return c790_present_selected(io,s);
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
        if(i==6 && s->flip_attempted &&
           (word==C790_PRESENT_ADDR || word==C790_PRESENT_ADDR_B)) continue;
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
