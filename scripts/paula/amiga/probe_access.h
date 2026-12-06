/* SPDX-License-Identifier: MIT
 * AI-generated Stage 8F shared guest probe access; see documentation/paula.md.
 * Discovery MUST precede all reads from the fork-specific address.
 */
#ifndef PAULA_GUEST_PROBE_ACCESS_H
#define PAULA_GUEST_PROBE_ACCESS_H
#include "mixer_control.h"
static inline int guest_probe_valid(int advertised, volatile uint32_t *probe)
{
    return advertised && probe &&
        probe[PP_MAGIC]==PAULA_PROBE_MAGIC &&
        probe[PP_VERSION]==PAULA_PROBE_VERSION &&
        probe[PP_WORDS]==PAULA_PROBE_WORDS &&
        probe[PM_MAGIC]==PAULA_MIXER_MAGIC &&
        probe[PM_VERSION]==PAULA_MIXER_VERSION;
}
/* Caller has established compatibility and forbidden guest task switching.
 * Success means accepted, not necessarily adopted by the audio worker yet. */
static inline int guest_mixer_submit(volatile uint32_t *probe,
                                    enum paula_mixer_field field,uint32_t value)
{
    uint32_t next;
    if (!mixer_running(probe[PP_FLAGS])) return 0;
    if (field==MIX_DEFAULTS) value=probe[PM_DEFAULTS];
    if (!mixer_edit(probe[PM_REQUEST],field,value,&next)) return 0;
    probe[PM_REQUEST]=next;
    return probe[PM_REQUEST]==next;
}
static inline void guest_probe_snapshot(volatile uint32_t *probe,uint32_t *out)
{
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i) out[i]=probe[i];
}
#endif
