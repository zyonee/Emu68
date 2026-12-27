/* SPDX-License-Identifier: MIT
 * Shared guest capability discovery, extracted from Stage 8C.1.
 */
#ifndef PAULA_GUEST_HOST_H
#define PAULA_GUEST_HOST_H
#include <exec/types.h>
#include <proto/exec.h>
#include "mixer_discovery.h"
#include "probe_access.h"
/* The resource's public SFD declares A0/A1 arguments and six-byte vectors:
 * OpenKey -6, CloseKey -12, FindProperty -24, GetPropLen -36,
 * GetPropValue -48. Use the existing ROM resource without requiring its SDK.
 * GCC's Amiga register ABI returns values in D0; A0/A1/D1 are scratch.
 */
#define DT_CALL(offset, base, arg0, arg1) ({ \
    register APTR dt_a6 __asm__("a6")=(base); \
    register APTR dt_a0 __asm__("a0")=(APTR)(arg0); \
    register APTR dt_a1 __asm__("a1")=(APTR)(arg1); \
    register ULONG dt_d0 __asm__("d0"); \
    __asm__ volatile("jsr %%a6@(" #offset ":W)" \
        : "=r"(dt_d0), "+r"(dt_a0), "+r"(dt_a1) \
        : "r"(dt_a6) : "d1", "cc", "memory"); \
    dt_d0; \
})
static inline int host_advertises_capability(const char *name,
                                            int (*matches)(const void *,uint32_t))
{
    APTR base=OpenResource("devicetree.resource");
    if (!base) return 0;
    APTR key=(APTR)DT_CALL(-6,base,"/emu68",NULL);
    if (!key) return 0;
    APTR property=(APTR)DT_CALL(-24,base,key,name);
    int supported=0;
    if (property) {
        ULONG length=DT_CALL(-36,base,property,NULL);
        const void *value=(const void *)DT_CALL(-48,base,property,NULL);
        supported=matches(value,length);
    }
    (void)DT_CALL(-12,base,key,NULL);
    return supported;
}
#undef DT_CALL
static inline int host_advertises_mixer(void)
{
    return host_advertises_capability(PAULA_MIXER_CAP_PROPERTY,mixer_capability_matches);
}
static inline int host_advertises_cm5_capture(void)
{
    return host_advertises_capability(PAULA_CM5_CAPTURE_CAP_PROPERTY,cm5_capture_capability_matches);
}
#define PAULA_GUEST_PROBE ((volatile uint32_t *)PAULA_PROBE_BASE)
static inline int host_has_probe(void)
{
    return guest_probe_valid(host_advertises_mixer(),PAULA_GUEST_PROBE);
}
static inline int host_mixer_submit(enum paula_mixer_field field,uint32_t value)
{
    int ok;
    Forbid();
    ok=guest_mixer_submit(PAULA_GUEST_PROBE,field,value);
    Permit();
    return ok;
}
#endif
