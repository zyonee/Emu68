/* CM5-P3.1: actual probe bank, early records survive later mixer init. */
#include <assert.h>
#include <stdio.h>
#include "paula_boot_diag.h"

int main(void)
{
    cm5_boot_begin(CM5_BF_PPC|CM5_BF_REQUESTED);
    cm5_boot_flag(CM5_BF_ALLOWED|CM5_BF_CPU2_ATTEMPT|CM5_BF_CPU2_ACK|
                  CM5_BF_CPU3_ATTEMPT);
    cm5_boot_rc(PP_CM5_BOOT_CPU3_RC,(uint32_t)-4);
    cm5_boot_note(CM5_B_REQUIRED_NOT_READY);
    paula_probe_set(PP_DMA_SYNC_GROUPS,123);
    assert(paula_probe_init_mixer("blep",5,100,100));
    assert(paula_probe_get(PP_DMA_SYNC_GROUPS)==0);
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
    assert(paula_probe_get(PP_CM5_BOOT_MAGIC)==CM5_BOOT_SIGNATURE);
    assert(paula_probe_get(PP_CM5_BOOT_STAGE)==CM5_B_REQUIRED_NOT_READY);
    assert(paula_probe_get(PP_CM5_BOOT_FLAGS)==63u);
    assert(paula_probe_get(PP_CM5_BOOT_CPU3_RC)==(uint32_t)-4);
    uint64_t val=0;
    assert(paula_probe_bus_read(&val,0,4,PAULA_PROBE_BASE+PP_CM5_BOOT_STAGE*4u));
    assert(val==CM5_B_REQUIRED_NOT_READY);
    assert(paula_probe_bus_write(99,4,PAULA_PROBE_BASE+PP_CM5_BOOT_STAGE*4u));
    assert(paula_probe_get(PP_CM5_BOOT_STAGE)==CM5_B_REQUIRED_NOT_READY);
    cm5_boot_flag(CM5_BF_RESET_DISARM);
    /* Late CPU3 milestones must not overwrite previously latched CPU0 flags. */
    cm5_boot_flag(CM5_BF_CPU3_TIMED_WAIT);
    cm5_boot_flag(CM5_BF_CPU3_ENTRY|CM5_BF_CPU3_INIT_BEGIN);
    cm5_boot_flag(CM5_BF_CPU3_INIT_DONE|CM5_BF_CPU3_RELEASED);
    cm5_boot_flag(CM5_BF_RESET_EXTENDED_WAIT | CM5_BF_RESET_PPC_TIMEOUT_CLEANUP);
    paula_cm5_probe_reset_runtime();
    assert(paula_probe_get(PP_CM5_BOOT_FLAGS)==(63u|CM5_BF_RESET_DISARM|
        CM5_BF_CPU3_TIMED_WAIT|CM5_BF_CPU3_ENTRY|CM5_BF_CPU3_INIT_BEGIN|
        CM5_BF_CPU3_INIT_DONE|CM5_BF_CPU3_RELEASED|
        CM5_BF_RESET_EXTENDED_WAIT|CM5_BF_RESET_PPC_TIMEOUT_CLEANUP));
    assert(paula_probe_get(PP_CM5_BOOT_CPU3_RC)==(uint32_t)-4);
#else
    assert(!paula_probe_get(PP_CM5_BOOT_MAGIC));
    assert(!paula_probe_get(PP_CM5_BOOT_FLAGS));
#endif
    puts("CM5-P3.1: probe startup evidence, init/reset preservation and read-only isolation passed");
    return 0;
}
