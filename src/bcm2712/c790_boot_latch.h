/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only muted CSI descriptor trial. No endpoint bus mastering.
 */
#ifndef C790_BOOT_LATCH_H
#define C790_BOOT_LATCH_H
#include "c790_isolation_test.h"
#include "../../scripts/unicam/amiga/c790_bridge.h"
#include "../../scripts/unicam/amiga/c790_capture.h"

enum { C790_LATCH_PASS, C790_LATCH_NOT_RUN, C790_LATCH_INIT,
       C790_LATCH_ADDRESS, C790_LATCH_PHY, C790_LATCH_RESTORE,
       C790_LATCH_ISOLATION };
struct c790_latch_report {
    uint32_t version,result,command_before,command_after;
    uint32_t init_result,init_reg,init_completed,phy_result,phy_touched,muted;
    uint32_t expected_lo,expected_hi,active_lo,active_hi,active_ctrl;
    uint32_t idle_lo,idle_hi,idle_ctrl,zero_idle,armed,stopped,stop_ctrl;
    uint32_t quiet_samples,programmed[6],quiet[3][7];
    uint32_t link,video_status,width,height;
};
struct c790_latch_context {
    struct c790_capture capture;
    unsigned exact;
};
/* Always reject continuation into transmitter start, even with exact
 * descriptor readback. The existing PHY runner then mutes and stops. */
static inline int c790_latch_prepare(const struct c790_phy_ops *o,void *arg)
{
    struct c790_latch_context *c=arg;
    struct c790_capture quiet={0};
    if(!c790_capture_quiet(o,&quiet)) return 0;
    o->delay(1);
    if(!c790_capture_quiet(o,&quiet)) return 0;
    c->exact=c790_capture_prepare(o,&c->capture);
    return 0;
}
static inline int c790_latch_observe(const struct c790_phy_ops *o,void *arg)
{
    (void)o; (void)arg;
    return 0;
}
static inline int c790_latch_finish(const struct c790_phy_ops *o,void *arg)
{
    struct c790_latch_context *c=arg;
    return c790_capture_finish(o,&c->capture);
}
static inline int c790_latch_isolated(const struct c790_iso_ops *iso,
                                      struct c790_iso_window w,uint16_t cmd)
{
    return (cmd&6u)==2u && iso->command()==cmd &&
        w.lo==0x3b000008u && w.hi==0x10u && w.rlo==0x3b000001u &&
        !w.rhi && (w.misc>>27)==8u &&
        c790_iso_equal(c790_iso_read(iso),w) && iso->quiet();
}
/* Test the same encoded address and 800x601 fixture as U5B.2, even if
 * the pre-guest HDMI timing is unavailable. No payload or RAM is accessed.
 * A later capture must independently validate the actual input geometry. */
static inline int c790_boot_latch(const struct c790_iso_ops *iso,
    const struct c790_bridge_ops *bridge,const struct c790_phy_ops *phy,
    struct c790_latch_report *r)
{
    const struct c790_iso_window w=c790_iso_read(iso);
    uint16_t cmd=iso->command();
    r->version=1; r->command_before=cmd;
    r->result=C790_LATCH_ISOLATION;
    if(!c790_latch_isolated(iso,w,cmd)) return 0;
    struct c790_latch_context c={0};
    c.capture.base=0x3b000000u;
    if(!c790_capture_geometry(&c.capture,800,601,0)) return 0;
    r->expected_lo=c.capture.addr_lo; r->expected_hi=c.capture.addr_hi;
    struct c790_init_report init=c790_bridge_init(bridge);
    r->init_result=init.result; r->init_reg=init.reg; r->init_completed=init.completed;
    r->result=C790_LATCH_INIT;
    if(init.result!=C790_INIT_OK) {
        /* Partial bridge programming may leave the transmitter enabled. */
        if(init.bridge_changed && !c790_phy_mute(phy)) goto fatal;
        goto done;
    }
    /* Observational only: the Amiga may not yet be supplying stable HDMI. */
    if(!phy->bread(0x8520,1,&r->link) ||
       !phy->bread(0x8522,1,&r->video_status) ||
       !phy->bread(0x8582,2,&r->width) ||
       !phy->bread(0x8588,2,&r->height)) goto mute;
    if(!c790_latch_isolated(iso,w,cmd)) goto fatal;
    const struct c790_phy_hooks hooks={&c,c790_latch_prepare,
                                         c790_latch_observe,c790_latch_finish};
    struct c790_phy_report p=c790_phy_run_ex(phy,&hooks);
    r->phy_result=p.result; r->phy_touched=p.phy_touched; r->muted=p.muted;
    r->active_lo=c.capture.programmed[5]; r->active_hi=c.capture.active_hi;
    r->active_ctrl=c.capture.active_ctrl; r->idle_lo=c.capture.idle[1];
    r->idle_hi=c.capture.idle[2]; r->idle_ctrl=c.capture.idle[0];
    r->zero_idle=c.capture.zero_idle; r->armed=c.capture.armed;
    r->stopped=c.capture.stopped; r->stop_ctrl=c.capture.ctrl_after;
    r->quiet_samples=c.capture.quiet_samples;
    for(unsigned i=0;i<6;++i) r->programmed[i]=c.capture.programmed[i];
    for(unsigned i=0;i<3;++i)
        for(unsigned j=0;j<7;++j) r->quiet[i][j]=c.capture.quiet[i][j];

    if(p.result==8 || p.result==11 || (c.capture.touched && !c.capture.stopped))
        goto fatal;
    /* Never expand the aperture with an enabled CSI channel. MMIO must
     * only be read while the receiver clock is still enabled. */
    if(p.phy_touched) {
        if(!p.muted || phy->read(0xf312002cu) || phy->read(0xf3110020u))
            goto fatal;
        for(unsigned i=0;i<4;++i)
            if(phy->read(C790_CSI+0x28u+0x40u*i)&1u) goto fatal;
        if(!c790_capture_quiet(phy,&(struct c790_capture){0})) goto fatal;
    }
    r->result=C790_LATCH_PHY;
    if(p.result==9 && c.capture.armed && c.capture.stopped && p.muted)
        r->result=c.exact?C790_LATCH_PASS:C790_LATCH_ADDRESS;
    /* Failure prior to the PHY's mute step still needs bridge shutdown. */
    if(!p.muted) goto mute;
    goto done;
mute:
    if(!c790_phy_mute(phy)) goto fatal;
    r->muted=1;
done:
    r->command_after=iso->command();
    if(!c790_latch_isolated(iso,w,cmd)) goto fatal;
    return 1;
fatal:
    r->result=C790_LATCH_RESTORE;
    return 0;
}
#endif
