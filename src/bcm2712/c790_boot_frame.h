/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only one-shot CSI capture inside the same-boot tested aperture.
 */
#ifndef C790_BOOT_FRAME_H
#define C790_BOOT_FRAME_H
#include "c790_boot_latch.h"
#include "c790_dma_path_test.h"

#include "../../scripts/unicam/amiga/c790_frame_report.h"

struct c790_frame_mem {
    uint32_t (*read)(unsigned);
    void (*write)(unsigned,uint32_t);
    void (*barrier)(void);
};
struct c790_frame_context {
    const struct c790_iso_ops *iso;
    struct c790_iso_window window;
    uint16_t cmd;
    struct c790_capture capture;
    unsigned bme_armed;
};
static inline int c790_frame_window(struct c790_frame_context *c,unsigned master)
{
    struct c790_iso_window w=c->window;
    return (c->cmd&6u)==2u && w.lo==0x3b000007u && w.hi==0x10u &&
        w.rlo==0x3b000001u && !w.rhi && (w.misc>>27)==7u &&
        c->iso->command()==(c->cmd|(master?4u:0u)) &&
        c790_iso_equal(c790_iso_read(c->iso),w) && c->iso->quiet();
}
static inline int c790_frame_prepare(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    struct c790_capture q={0};
    if(!c790_frame_window(c,0) || !c790_capture_quiet(o,&q)) return 0;
    o->delay(1);
    if(!c790_capture_quiet(o,&q) ||
       !c790_capture_prepare_ex(o,&c->capture,1) ||
       !c790_frame_window(c,0)) return 0;
    /* Check physical quiescence again even for exact address readback. */
    if(!c790_capture_quiet(o,&q) || o->read(C790_CSI+0x20u) ||
       o->read(0xf312002cu)) return 0;
    for(unsigned i=1;i<4;++i)
        if(o->read(C790_CSI+0x28u+0x40u*i)&1u) return 0;
    c->iso->set_command(c->cmd|4u);
    c->bme_armed=1; /* attempted, finish must disable even on mismatch */
    return c790_frame_window(c,1);
}
static inline int c790_frame_observe(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    /* One descriptor, AUTO_ARM off; never resubmit a buffer. */
    return c790_capture_observe(o,&c->capture);
}
static inline int c790_frame_finish(const struct c790_phy_ops *o,void *arg)
{
    struct c790_frame_context *c=arg;
    int stopped=c790_capture_finish(o,&c->capture);
    c->iso->set_command(c->cmd);
    for(unsigned i=0;i<100;++i) {
        if(c->iso->quiet()) break;
        c->iso->delay(10);
    }
    c->iso->delay(1000);
    return stopped && c790_frame_window(c,0);
}
static inline void c790_frame_scan(const struct c790_frame_mem *m,
                                   struct c790_frame_report *r)
{
    r->hash=2166136261u;
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4) {
        const uint32_t word=m->read(i);
        if(i>=C790_CAP_OFF && i<C790_CAP_OFF+C790_CAP_LEN) {
            if(word!=C790_CAP_FILL) ++r->changed;
            r->hash=c790_frame_hash_word(r->hash,word);
        } else if(word!=C790_CAP_FILL) ++r->guards;
    }
}
static inline int c790_frame_timing(const struct c790_phy_ops *p,
    uint32_t *link,uint32_t *vi,uint32_t *w,uint32_t *h)
{
    return p->bread(0x8520,1,link) && p->bread(0x8522,1,vi) &&
        p->bread(0x8582,2,w) && p->bread(0x8588,2,h) &&
        (*link&0x87u)==0x87u;
}
/* Caller must have verified the exact DT, positive controls and negative
 * sentinel during this boot, and must not restore BAR2 after return 0. */
static inline int c790_boot_frame(const struct c790_iso_ops *iso,
    const struct c790_bridge_ops *b,const struct c790_phy_ops *p,
    const struct c790_frame_mem *m,struct c790_frame_report *r)
{
    struct c790_frame_context c={.iso=iso,.window=c790_iso_read(iso),
                                 .cmd=iso->command()};
    r->version=1; r->base=0x3b000000u; r->length=C790_CAP_LEN;
    c.capture.base=r->base;
    if(!c790_frame_window(&c,0)) goto fatal;
    struct c790_init_report init=c790_bridge_init(b);
    r->init_result=init.result; r->result=C790_FRAME_INIT;
    if(init.result!=C790_INIT_OK) {
        if(init.bridge_changed && !c790_phy_mute(p)) goto fatal;
        goto done;
    }
    r->result=C790_FRAME_TIMING;
    if(!c790_frame_timing(p,&r->link,&r->vi,&r->width,&r->height))
        goto mute;
    p->delay(2);
    if(!c790_frame_timing(p,&r->link_after,&r->vi_after,
                          &r->width_after,&r->height_after) ||
       r->vi!=r->vi_after || r->width!=r->width_after ||
       r->height!=r->height_after ||
       !c790_capture_geometry(&c.capture,r->width,r->height,r->vi))
        goto mute;
    r->stride=c.capture.stride;
    if(!c790_frame_window(&c,0)) goto fatal;
    r->result=C790_FRAME_MEMORY;
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4) m->write(i,C790_CAP_FILL);
    m->barrier();
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4)
        if(m->read(i)!=C790_CAP_FILL) goto mute;
    const struct c790_phy_hooks hooks={&c,c790_frame_prepare,
                                         c790_frame_observe,c790_frame_finish};
    struct c790_phy_report phy=c790_phy_run_ex(p,&hooks);
    r->phy_result=phy.result; r->muted=phy.muted;
    r->zero_address=c.capture.zero_idle && !c.capture.programmed[5] &&
        !c.capture.active_hi;
    r->bme_armed=c.bme_armed; r->stopped=c.capture.stopped;
    r->status=c.capture.status; r->debug=c.capture.debug;
    r->frame_id=c.capture.frame_id; r->polls=c.capture.polls; r->ack=c.capture.ack;
    r->active_lo=c.capture.programmed[5]; r->active_hi=c.capture.active_hi;
    r->active_ctrl=c.capture.active_ctrl;
    if(phy.result==8 || phy.result==11 ||
       (c.capture.touched && !c.capture.stopped) ||
       (c.bme_armed && !phy.muted)) goto fatal;
    if(phy.phy_touched) {
        if(!phy.muted || p->read(C790_CSI+0x20u) || p->read(0xf312002cu))
            goto fatal;
        for(unsigned i=0;i<4;++i)
            if(p->read(C790_CSI+0x28u+0x40u*i)&1u) goto fatal;
        r->rx_after=p->read(0xf3114048u);
        r->stop_after=p->read(0xf311404cu);
        if(r->rx_after!=0x10000u || r->stop_after!=0x10001u) goto fatal;
    }
    if(!c790_frame_window(&c,0)) goto fatal;
    r->result=C790_FRAME_PHY;
    if(!phy.muted) goto mute;
    if(!c.bme_armed) goto done;
    m->barrier();
    c790_frame_scan(m,r);
    if(r->guards || (r->changed && (!r->ack || (r->status&C790_ERRORS)))) goto fatal;
    r->result=C790_FRAME_EVIDENCE;
    if(!c790_frame_timing(p,&r->link_after,&r->vi_after,
                          &r->width_after,&r->height_after)) goto done;
    if(!phy.result && c.capture.ack && !(r->status&C790_ERRORS) &&
       r->changed && r->width_after==r->width &&
       r->height_after==r->height && r->vi_after==r->vi)
        r->result=C790_FRAME_PASS;
    goto done;
mute:
    if(!c790_phy_mute(p)) goto fatal;
    r->muted=1;
done:
    r->command_after=iso->command();
    if(!c790_frame_window(&c,0)) goto fatal;
    return 1;
fatal:
    iso->set_command(c.cmd);
    r->command_after=iso->command();
    r->result=C790_FRAME_FATAL;
    return 0;
}
#endif
