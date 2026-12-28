#ifndef BCM2712_PAULA_BOOT_DIAG_H
#define BCM2712_PAULA_BOOT_DIAG_H
/* CPU0 records decisions; CPU3 publishes independent atomic progress flags. */
#include "paula_probe.h"

#ifdef CM5_PAULA_PPC_EXPERIMENTAL
static inline void cm5_boot_note(unsigned stage)
{ paula_probe_set(PP_CM5_BOOT_STAGE,stage); }
static inline void cm5_boot_flag(unsigned bits)
{ paula_cm5_boot_flags_or(bits); }
static inline void cm5_boot_rc(unsigned slot,uint32_t rc)
{ paula_probe_set(slot,rc); }
static inline void cm5_boot_begin(unsigned flags)
{
    paula_probe_set(PP_CM5_BOOT_MAGIC,CM5_BOOT_SIGNATURE);
    cm5_boot_flag(flags);
    cm5_boot_note(CM5_B_CONFIG);
}
#else
#define cm5_boot_note(stage) ((void)0)
#define cm5_boot_flag(bits) ((void)0)
#define cm5_boot_rc(slot,rc) ((void)0)
#define cm5_boot_begin(flags) ((void)0)
#endif
#endif
