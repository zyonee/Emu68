/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Boot-only PCIe2 aperture programming rehearsal. No DMA or CSI writes.
 */
#ifndef C790_ISOLATION_TEST_H
#define C790_ISOLATION_TEST_H
#include <stdint.h>

enum {
    C790_ISO_PASS, C790_ISO_PRECONDITION, C790_ISO_MASTER,
    C790_ISO_BUSY, C790_ISO_READBACK, C790_ISO_RESTORE_FATAL
};
enum {
    C790_ISO_MISC=0x4008, C790_ISO_LO=0x4034, C790_ISO_HI=0x4038,
    C790_ISO_RLO=0x40b4, C790_ISO_RHI=0x40b8
};
#define C790_ISO_SIZE_MASK 0xf8000000u
#define C790_ISO_MASTER_BIT 4u
struct c790_iso_ops {
    uint32_t (*read)(unsigned);
    void (*write)(unsigned,uint32_t);
    uint16_t (*command)(void);
    void (*set_command)(uint16_t);
    int (*quiet)(void);
    void (*delay)(unsigned);
};
struct c790_iso_window { uint32_t lo,hi,rlo,rhi,misc; };
struct c790_iso_report {
    uint32_t version,result,base,command_before,command_disabled,command_after;
    uint32_t dmac_before;
    struct c790_iso_window before,narrow,after;
};

static inline struct c790_iso_window c790_iso_read(const struct c790_iso_ops *o)
{
    struct c790_iso_window w;
    w.lo=o->read(C790_ISO_LO); w.hi=o->read(C790_ISO_HI);
    w.rlo=o->read(C790_ISO_RLO); w.rhi=o->read(C790_ISO_RHI);
    w.misc=o->read(C790_ISO_MISC);
    return w;
}
static inline int c790_iso_equal(struct c790_iso_window a,struct c790_iso_window b)
{
    return a.lo==b.lo && a.hi==b.hi && a.rlo==b.rlo &&
           a.rhi==b.rhi && a.misc==b.misc;
}
/* Only write the two size fields with decode disabled while changing base.
 * Read back the disabled window before touching the remap. A failure is
 * treated as an uncertain aperture and requires restoration, never DMA. */
static inline int c790_iso_program(const struct c790_iso_ops *o,
                                    struct c790_iso_window w)
{
    if(o->command()&C790_ISO_MASTER_BIT) return 0;
    uint32_t lo=o->read(C790_ISO_LO);
    uint32_t misc=o->read(C790_ISO_MISC);
    o->write(C790_ISO_LO,lo&~31u);
    o->write(C790_ISO_MISC,misc&~C790_ISO_SIZE_MASK);
    if((o->read(C790_ISO_LO)&31u) ||
       (o->read(C790_ISO_MISC)&C790_ISO_SIZE_MASK)) return 0;
    o->write(C790_ISO_RLO,w.rlo&~1u);
    o->write(C790_ISO_RHI,w.rhi);
    o->write(C790_ISO_HI,w.hi);
    o->write(C790_ISO_LO,w.lo&~31u);
    o->write(C790_ISO_RLO,w.rlo);
    o->write(C790_ISO_MISC,w.misc);
    o->write(C790_ISO_LO,w.lo);
    return !(o->command()&C790_ISO_MASTER_BIT) &&
           c790_iso_equal(c790_iso_read(o),w);
}

static inline void c790_iso_run_with(const struct c790_iso_ops *o,
                                 struct c790_iso_report *r,
                                 int (*inside)(const struct c790_iso_ops *))
{
    struct c790_iso_window target;
    unsigned i;
    r->result=C790_ISO_PRECONDITION;
    r->before=c790_iso_read(o);
    r->command_before=o->command();
    /* The only hardware/reservation layout audited in U5C. Preserve
     * the same mapping for addresses inside the new 8 MiB aperture. */
    if(r->base!=0x3b000000u || r->before.lo!=21u ||
       r->before.hi!=0x10u || r->before.rlo!=1u || r->before.rhi ||
       (r->before.misc>>27)!=21u ||
       (r->command_before&6u)!=6u || !o->quiet()) return;

    r->result=C790_ISO_MASTER;
    o->set_command((uint16_t)(r->command_before&~C790_ISO_MASTER_BIT));
    r->command_disabled=o->command();
    if(r->command_disabled!=(r->command_before&~C790_ISO_MASTER_BIT))
        goto restore_command;

    /* BME remains disabled throughout both programming operations.
     * Drain check is bounded; no running RP1 clients are permitted.
     * This is a readback rehearsal, not proof of DMA isolation. */
    r->result=C790_ISO_BUSY;
    for(i=0;i<100;++i) {
        if(o->quiet()) break;
        o->delay(10);
    }
    if(i==100) goto restore_command;
    o->delay(1000);
    if(!o->quiet()) goto restore_command;

    target=r->before;
    target.lo=r->base|8u;
    target.rlo=r->base|1u;
    target.misc=(target.misc&~C790_ISO_SIZE_MASK)|(8u<<27);
    r->result=C790_ISO_READBACK;
    if(c790_iso_program(o,target)) r->result=C790_ISO_PASS;
    r->narrow=c790_iso_read(o);
    if(r->result==C790_ISO_PASS && inside && !inside(o)) {
        r->result=C790_ISO_RESTORE_FATAL;
        return; /* never expand the window after an uncertain DMA */
    }
    /* Restore even after an unsuccessful or partial programming attempt.
     * Never re-enable endpoint bus mastering on an uncertain aperture. */
    if(!c790_iso_program(o,r->before)) {
        r->after=c790_iso_read(o);
        r->result=C790_ISO_RESTORE_FATAL;
        return;
    }
    r->after=c790_iso_read(o);

restore_command:
    o->set_command((uint16_t)r->command_before);
    r->command_after=o->command();
    if(r->command_after!=r->command_before)
        r->result=C790_ISO_RESTORE_FATAL;
}
static inline void c790_iso_run(const struct c790_iso_ops *o,
                                 struct c790_iso_report *r)
{
    c790_iso_run_with(o,r,0);
}
#endif
