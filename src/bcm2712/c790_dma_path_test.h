/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only one-word DW-AXI-DMAC proof inside the U5D window.
 */
#ifndef C790_DMA_PATH_TEST_H
#define C790_DMA_PATH_TEST_H
#include <stdint.h>
#include "c790_isolation_test.h"

#define C790_PATH_BASE 0x3b000000u
#define C790_PATH_PAGE 0x00100000u
#define C790_PATH_SRC  0x100u
#define C790_PATH_DST  0x200u
#define C790_PATH_EXCLUDED 0x00400000u /* second page at reservation + 5 MiB */
#define C790_PATH_WORD 0x13579bdfu
#define C790_PATH_FILL 0xa55ac33cu
#define C790_PATH_CFG  0x010u
#define C790_PATH_CHEN 0x018u
#define C790_PATH_CH   0x100u /* channel 1, bit 0; never PiStorm channel 8 */
#define C790_PATH_IRQ  0x188u
#define C790_PATH_CLR  0x198u
#define C790_PATH_ERR  0x003f7fe0u
/* Undefined interrupt bits: 2, 15, 22..26. RP1 reads these as ones. */
#define C790_PATH_IRQ_RESERVED 0x07c08004u
#define C790_PATH_IRQ_DEFINED  0xf83f7ffbu
enum { C790_PATH_PASS, C790_PATH_NOT_RUN, C790_PATH_BUSY,
       C790_PATH_DESCRIPTOR, C790_PATH_ENABLE, C790_PATH_TIMEOUT,
       C790_PATH_ERROR, C790_PATH_DATA, C790_PATH_CLEANUP,
       C790_PATH_BLOCKED, C790_PATH_BREACH };
struct c790_path_report {
    uint32_t version,result,src,dst,cfg_before,chen_before,irq_before;
    uint32_t sar_lo,sar_hi,dar_lo,dar_hi,block,ctl_lo,ctl_hi,cfg_lo,cfg_hi;
    uint32_t irq,chen,observed,guard_errors,chen_after,command_after;
};
/* Pre-arm diagnostics, deliberately separate from the path result ABI. */
#define C790_PATH_REG_COUNT 16u
enum { C790_PREARM_NOT_REACHED, C790_PREARM_CFG,
       C790_PREARM_REGS, C790_PREARM_QUIET, C790_PREARM_WINDOW,
       C790_PREARM_BME, C790_PREARM_BME_QUIET, C790_PREARM_BME_WINDOW,
       C790_PREARM_ARMED };
struct c790_path_prearm_report {
    uint32_t version,stage,mismatch,cfg,command;
    uint32_t saved[C790_PATH_REG_COUNT];
    uint32_t expected[C790_PATH_REG_COUNT];
    uint32_t actual[C790_PATH_REG_COUNT];
};
struct c790_path_ops {
    uint32_t (*read)(unsigned);
    void (*write)(unsigned,uint32_t);
    uint32_t (*mem_read)(unsigned);
    void (*mem_write)(unsigned,uint32_t);
    void (*barrier)(void);
};

/* Exact native DT memory cells at platform_init, after mmu_init
 * but before boot relocates the kernel and subtracts its 48 MiB
 * reservation from the upper bank. U5E.2 recorded this cold-boot
 * layout. The later guest-visible lengths are not valid here.
 * Caller must additionally check VC/CMA/PPC/overlay gates. */
static inline int c790_path_memory_layout(const uint32_t *v,unsigned bytes)
{
    return v && bytes==32u &&
           v[0]==0 && v[1]==0x01000000u &&
           v[2]==0 && v[3]==0x39e00000u &&
           v[4]==0 && v[5]==0x42000000u &&
           v[6]==0 && v[7]==0x39600000u;
}

/* Boot-time gate evidence; separate from the unchanged DMA result ABI.
 * UINT32_MAX means the layout gate was never reached (or property absent
 * for a length field). Only the exact observed early boot ranges pass. */
struct c790_path_layout_report {
    uint32_t version, failures, mem_bytes, vc_bytes, cma_bytes;
    uint32_t ppc_property, ppc_enabled;
    uint32_t mem[8], vc[2], cma[2];
};
enum { C790_LAYOUT_MEM=1u, C790_LAYOUT_VC=2u,
       C790_LAYOUT_CMA=4u, C790_LAYOUT_PPC=8u };
static inline uint32_t c790_path_layout_failures(
    const struct c790_path_layout_report *r)
{
    uint32_t fail=0;
    if(!c790_path_memory_layout(r->mem,r->mem_bytes))
        fail|=C790_LAYOUT_MEM;
    if(r->vc_bytes!=8u || r->vc[0]!=0x3c000000u || r->vc[1]!=0x01000000u)
        fail|=C790_LAYOUT_VC;
    if(r->cma_bytes!=8u || r->cma[0]!=0x3ba00000u || r->cma[1]!=0x00400000u)
        fail|=C790_LAYOUT_CMA;
    if(r->ppc_property || r->ppc_enabled)
        fail|=C790_LAYOUT_PPC;
    return fail;
}

/* Return 1 only when it is safe for the outer rehearsal to restore BAR2.
 * DMA only starts with the verified narrow aperture and exact descriptor.
 * A timeout/error or inability to prove stopped is fatal: keep the
 * narrow window and disable BME, and require a cold power cycle. */
static inline int c790_path_run_ex(const struct c790_iso_ops *iso,
                                const struct c790_path_ops *o,
                                struct c790_path_report *r,
                                struct c790_path_prearm_report *d, unsigned mode)
{
    const unsigned regs[]={0x100,0x104,0x108,0x10c,0x110,0x114,
                           0x118,0x11c,0x120,0x124,0x128,0x12c,
                           0x180,0x184,0x190,0x194};
    const uint32_t src=C790_PATH_BASE+C790_PATH_PAGE+C790_PATH_SRC;
    const unsigned excluded=mode==1u;
    const unsigned dst_off=C790_PATH_DST+(excluded?C790_PATH_EXCLUDED:0u);
    const uint32_t dst=C790_PATH_BASE+C790_PATH_PAGE+dst_off;
    const unsigned size_code=mode?7u:8u;
    /* Single-block memory-to-memory, no LLP or hardware handshake,
     * fixed one-beat bursts and 32-bit source/destination widths. */
    const uint32_t values[]={src,0x10,dst,0x10,0,0,
                             0x1250,0x8040,0,0x18,0,0,
                             C790_PATH_ERR|2u,0,0,0};
    uint32_t *saved=d->saved;
    const unsigned n=sizeof regs/sizeof regs[0];
    const uint16_t cmd=iso->command();
    const struct c790_iso_window w=c790_iso_read(iso);
    unsigned i;
    int safe=1,armed=0;
    d->version=2;
    r->version=1; r->result=C790_PATH_NOT_RUN;
    r->src=src; r->dst=dst;
    if((cmd&6u)!=2u || w.lo!=(C790_PATH_BASE|size_code) || w.hi!=0x10u ||
       w.rlo!=0x3b000001u || w.rhi || (w.misc>>27)!=size_code ||
       !iso->quiet()) return 1;
    r->cfg_before=o->read(C790_PATH_CFG);
    r->chen_before=o->read(C790_PATH_CHEN);
    r->irq_before=o->read(C790_PATH_IRQ);
    if((r->cfg_before&~3u) || r->chen_before ||
       (r->irq_before&C790_PATH_IRQ_DEFINED)) {
        r->result=C790_PATH_BUSY;
        return 1;
    }
    /* Completely initialize each reserved scratch page. The negative
     * destination is in the second page, outside only the reduced
     * PCIe window, not outside the original reservation. */
    for(i=0;i<4096;i+=4)
        o->mem_write(i,i==C790_PATH_SRC?C790_PATH_WORD:C790_PATH_FILL);
    if(excluded)
        for(i=0;i<4096;i+=4) o->mem_write(C790_PATH_EXCLUDED+i,C790_PATH_FILL);
    o->barrier();
    for(i=0;i<4096;i+=4)
        if(o->mem_read(i)!=(i==C790_PATH_SRC?C790_PATH_WORD:C790_PATH_FILL)) {
            r->result=C790_PATH_DATA;
            return 1;
        }
    if(excluded)
        for(i=0;i<4096;i+=4)
            if(o->mem_read(C790_PATH_EXCLUDED+i)!=C790_PATH_FILL) {
                r->result=C790_PATH_DATA;
                return 1;
            }
    r->result=C790_PATH_DESCRIPTOR;
    o->write(C790_PATH_CFG,1u); /* controller on, global IRQ off */
    d->stage=C790_PREARM_CFG;
    d->cfg=o->read(C790_PATH_CFG);
    if(d->cfg!=1u) goto restore_cfg;
    /* Disabled-controller IRQ enable reads were all ones on RP1.
     * Save the actual enabled, idle channel state, before our writes.
     * Interrupt registers are 32-bit; never access their upper words. */
    if(!iso->quiet() || o->read(C790_PATH_CHEN) ||
       (o->read(C790_PATH_IRQ)&C790_PATH_IRQ_DEFINED)) {
        r->result=C790_PATH_BUSY;
        goto restore_cfg;
    }
    for(i=0;i<n;++i) {
        if(i==13 || i==15) continue;
        saved[i]=o->read(regs[i]);
        d->expected[i]=values[i];
        if(i==12 || i==14)
            d->expected[i]|=saved[i]&C790_PATH_IRQ_RESERVED;
    }
    /* Mask channel IRQ before changing descriptor. */
    o->write(0x190,0);
    for(i=0;i<n;++i)
        if(i!=13 && i!=15) o->write(regs[i],values[i]);
    o->barrier();
    r->sar_lo=o->read(0x100); r->sar_hi=o->read(0x104);
    r->dar_lo=o->read(0x108); r->dar_hi=o->read(0x10c);
    r->block=o->read(0x110); r->ctl_lo=o->read(0x118);
    r->ctl_hi=o->read(0x11c); r->cfg_lo=o->read(0x120);
    r->cfg_hi=o->read(0x124);
    d->stage=C790_PREARM_REGS;
    for(i=0;i<n;++i) {
        if(i==13 || i==15) continue;
        d->actual[i]=o->read(regs[i]);
        if(d->actual[i]!=d->expected[i]) d->mismatch|=1u<<i;
    }
    if(d->mismatch) goto cleanup;
    d->stage=C790_PREARM_QUIET;
    if(!iso->quiet() || o->read(C790_PATH_CFG)!=1u ||
       (o->read(C790_PATH_IRQ)&C790_PATH_IRQ_DEFINED)) goto cleanup;
    d->stage=C790_PREARM_WINDOW;
    if(!c790_iso_equal(c790_iso_read(iso),w)) goto cleanup;

    r->result=C790_PATH_ENABLE;
    d->stage=C790_PREARM_BME;
    iso->set_command(cmd|4u);
    d->command=iso->command();
    if(d->command!=(cmd|4u)) goto cleanup;
    d->stage=C790_PREARM_BME_QUIET;
    if(!iso->quiet() || o->read(C790_PATH_CFG)!=1u ||
       (o->read(C790_PATH_IRQ)&C790_PATH_IRQ_DEFINED)) goto cleanup;
    d->stage=C790_PREARM_BME_WINDOW;
    if(!c790_iso_equal(c790_iso_read(iso),w)) goto cleanup;
    d->stage=C790_PREARM_ARMED;
    armed=1;
    o->write(C790_PATH_CHEN,0x101u); /* exactly one enable */
    o->barrier();
    r->result=C790_PATH_TIMEOUT;
    safe=0; /* must see positive completion AND no enabled channel */
    for(i=0;i<1000;++i) {
        r->irq=o->read(C790_PATH_IRQ);
        r->chen=o->read(C790_PATH_CHEN);
        if(r->irq&C790_PATH_ERR) { r->result=C790_PATH_ERROR; break; }
        if((r->irq&2u) && !(r->chen&0xffu)) {
            r->result=C790_PATH_PASS; safe=1; break;
        }
        iso->delay(10);
    }

cleanup:
    /* Stop before any possible aperture expansion. Never wait without
     * a bound, and never retry a failed DMA transfer. */
    o->write(C790_PATH_CHEN,0x100u);
    for(i=0;i<100;++i) {
        if(!(o->read(C790_PATH_CHEN)&0xffu)) break;
        iso->delay(10);
    }
    r->chen_after=o->read(C790_PATH_CHEN);
    iso->set_command(cmd);
    r->command_after=iso->command();
    if(r->command_after!=cmd || (r->chen_after&0xffu)) safe=0;
    for(i=0;i<100;++i) {
        if(iso->quiet()) break;
        iso->delay(10);
    }
    if(i==100) safe=0;
    iso->delay(1000);
    if(!iso->quiet()) safe=0;
    if(armed && (o->read(C790_PATH_IRQ)&C790_PATH_ERR)) {
        r->result=C790_PATH_ERROR;
        safe=0;
    }
    if(!safe) {
        if(r->result==C790_PATH_PASS) r->result=C790_PATH_CLEANUP;
        return 0;
    }
    o->barrier();
    r->observed=o->mem_read(dst_off);
    if(r->result==C790_PATH_PASS) {
        for(i=0;i<4096;i+=4) {
            uint32_t expect=(i==C790_PATH_SRC||(!excluded && i==C790_PATH_DST))?
                C790_PATH_WORD:C790_PATH_FILL;
            if(o->mem_read(i)!=expect) ++r->guard_errors;
        }
        if(excluded) {
            for(i=0;i<4096;i+=4)
                if(o->mem_read(C790_PATH_EXCLUDED+i)!=C790_PATH_FILL)
                    ++r->guard_errors;
            r->result=r->guard_errors?C790_PATH_BREACH:C790_PATH_BLOCKED;
        } else if(r->guard_errors) r->result=C790_PATH_DATA;
    }
    o->write(C790_PATH_CLR,C790_PATH_IRQ_DEFINED);
    /* Restore and verify while enabled, stopped, and BME disabled.
     * Never write undefined interrupt bits or unimplemented upper words. */
    for(i=0;i<n;++i) {
        if(i==13 || i==15) continue;
        o->write(regs[i],(i==12 || i==14)?
                 saved[i]&C790_PATH_IRQ_DEFINED:saved[i]);
    }
    o->barrier();
    if((o->read(C790_PATH_IRQ)&C790_PATH_IRQ_DEFINED) || !iso->quiet() ||
       o->read(C790_PATH_CFG)!=1u) {
        r->result=C790_PATH_CLEANUP;
        return 0;
    }
    for(i=0;i<n;++i) {
        if(i==13 || i==15) continue;
        if(o->read(regs[i])!=saved[i]) {
            r->result=C790_PATH_CLEANUP;
            return 0;
        }
    }

restore_cfg:
    /* Also used on an early rejection, before any descriptor was changed.
     * Do not touch channel registers in that case. */
    if(!iso->quiet() || iso->command()!=cmd) {
        r->result=C790_PATH_CLEANUP;
        return 0;
    }
    o->write(C790_PATH_CFG,r->cfg_before);
    o->barrier();
    if(o->read(C790_PATH_CFG)!=r->cfg_before || !iso->quiet()) {
        r->result=C790_PATH_CLEANUP;
        return 0;
    }
    return 1;
}
/* The existing positive test keeps the original eight-MiB contract. */
static inline int c790_path_run(const struct c790_iso_ops *iso,
    const struct c790_path_ops *o,struct c790_path_report *r,
    struct c790_path_prearm_report *d)
{
    return c790_path_run_ex(iso,o,r,d,0);
}

/* Both addresses remain in the original reserved RAM; only the PCIe
 * decode is reduced. Do not retry or reopen on uncertain completion. */
static inline int c790_path_negative(const struct c790_iso_ops *iso,
    const struct c790_path_ops *o,struct c790_path_report *r,
    struct c790_path_prearm_report *d)
{
    struct c790_iso_window w=c790_iso_read(iso), n=w;
    r->version=1; r->result=C790_PATH_NOT_RUN;
    if((iso->command()&6u)!=2u || w.lo!=0x3b000008u ||
       w.hi!=0x10u || w.rlo!=0x3b000001u || w.rhi ||
       (w.misc>>27)!=8u || !iso->quiet()) return 0;
    n.lo=C790_PATH_BASE|7u;
    n.misc=(n.misc&~C790_ISO_SIZE_MASK)|(7u<<27);
    if(!c790_iso_program(iso,n)) return 0;
    /* Outer isolation runner restores the original mapping only after
     * the exact same stopped/quiet/descriptor restoration gates. */
    const uint16_t cmd=iso->command();
    /* Positive control under the SAME reduced decode, not merely
     * the preceding eight-MiB test. No negative launch on failure. */
    if(!c790_path_run_ex(iso,o,r,d,2)) return 0;
    if(r->result!=C790_PATH_PASS) return iso->command()==cmd &&
        iso->quiet() && c790_iso_equal(c790_iso_read(iso),n);
    *r=(struct c790_path_report){0};
    *d=(struct c790_path_prearm_report){0};
    return c790_path_run_ex(iso,o,r,d,1) && iso->command()==cmd &&
        iso->quiet() && c790_iso_equal(c790_iso_read(iso),n);
}
#endif
