/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only bridge identification and temporary CSI clock claim. No CSI DMA.
 */
#ifndef C790_BOOT_PREFLIGHT_H
#define C790_BOOT_PREFLIGHT_H
#include "c790_isolation_test.h"
#include "../../scripts/unicam/amiga/c790_i2c_probe.h"
#include "../../scripts/unicam/amiga/c790_rxcheck.h"

enum { C790_BOOT_PASS, C790_BOOT_NOT_RUN, C790_BOOT_DT,
       C790_BOOT_CLOCK, C790_BOOT_BRIDGE, C790_BOOT_RX,
       C790_BOOT_RESTORE, C790_BOOT_ISOLATION };
struct c790_boot_report {
    uint32_t version,result,command_before,command_after;
    uint32_t sys[3],mipi[3];
    uint32_t i2c_result,id,i2c_touched,i2c_restored,i2c_raw,i2c_abort;
    uint32_t rx_result,rx_touched,rx_restored,mux_before,mux_after;
    uint32_t clock_active,clock_after,phy_version,irq_enable;
    uint32_t channel[4];
};

/* Caller has completed the one-word DMA path test and validated DT.
 * Return zero only if state restoration or isolation cannot be confirmed.
 * All I2C/clock accesses occur with endpoint BME disabled. */
static inline int c790_boot_preflight(const struct c790_iso_ops *iso,
    const struct c790_io *io, struct c790_boot_report *r)
{
    const struct c790_iso_window w=c790_iso_read(iso);
    r->version=1;
    r->i2c_result=r->rx_result=UINT32_MAX;
    r->result=C790_BOOT_ISOLATION;
    r->command_before=iso->command();
    if((r->command_before&6u)!=2u || w.lo!=0x3b000008u ||
       w.hi!=0x10u || w.rlo!=0x3b000001u || w.rhi ||
       (w.misc>>27)!=8u || !iso->quiet()) return 0;
    struct c790_rx_snapshot s=c790_read_clocks(io->read);
    for(unsigned i=0;i<3;++i) {
        r->sys[i]=s.sys[i]; r->mipi[i]=s.mipi[i];
    }
    r->result=C790_BOOT_CLOCK;
    if(!c790_sys_active(s.sys) || s.mipi[0]!=0 ||
       s.mipi[1]!=1 || s.mipi[2]!=1) goto done;

    struct c790_report id=c790_chip_id(io);
    r->i2c_result=id.result; r->id=id.id;
    r->i2c_touched=id.touched; r->i2c_restored=id.restored;
    r->i2c_raw=id.raw; r->i2c_abort=id.abort_source;
    r->result=C790_BOOT_BRIDGE;
    if(id.touched && !id.restored) goto fatal;
    if(id.result!=C790_OK || !id.restored) goto done;

    if(iso->command()!=r->command_before || !iso->quiet() ||
       !c790_iso_equal(c790_iso_read(iso),w)) goto fatal;

    struct c790_rx_trial rx=c790_rx_trial_run(io->read,io->write);
    r->rx_result=rx.result; r->rx_touched=rx.clock_touched;
    r->rx_restored=rx.restored; r->mux_before=rx.mux_before;
    r->mux_after=rx.mux_touched?rx.mux_after:rx.mux_before;
    r->clock_active=rx.clock_last; r->clock_after=rx.clock_after;
    r->phy_version=rx.active.phy[0]; r->irq_enable=rx.active.irq_enable;
    for(unsigned i=0;i<4;++i) r->channel[i]=rx.active.csi[3+i];
    if(rx.result==C790_RX_RESTORE || (rx.clock_touched && !rx.restored))
        goto fatal;
    r->result=C790_BOOT_RX;
    if(rx.result==C790_RX_OK && rx.restored && r->mux_before==1 &&
       rx.active.phy[0]==0x3132302au && rx.active.phy[1]==3 &&
       !rx.active.phy[2] && !rx.active.phy[3] && !rx.active.phy[4] &&
       !rx.active.irq_enable && !rx.active.csi[1] && !rx.active.csi[2] &&
       r->channel[0]==0x08020000u && r->channel[1]==0x08020000u &&
       r->channel[2]==0x08020000u && r->channel[3]==0x08020000u)
        r->result=C790_BOOT_PASS;
done:
    r->command_after=iso->command();
    if(r->command_after!=r->command_before || !iso->quiet() ||
       !c790_iso_equal(c790_iso_read(iso),w)) goto fatal;
    return 1;
fatal:
    r->result=C790_BOOT_RESTORE;
    return 0;
}
#endif
