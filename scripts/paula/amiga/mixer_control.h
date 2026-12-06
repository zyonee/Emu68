/* SPDX-License-Identifier: MIT
 * AI-generated Stage 8C guest mixer logic. See documentation/paula.md.
 * Shared by the AmigaOS GUI and host-side tests of the existing v5 ABI.
 */
#ifndef PAULA_GUEST_MIXER_CONTROL_H
#define PAULA_GUEST_MIXER_CONTROL_H
#include "paula_probe.h"
enum paula_mixer_field {
    MIX_MASTER, MIX_STEREO, MIX_RECONSTRUCTION,
    MIX_MUTE0, MIX_MUTE1, MIX_MUTE2, MIX_MUTE3, MIX_DEFAULTS
};
static inline unsigned mixer_mode(uint32_t word)
{
    switch (word & PM_INTERP_MASK) {
    case PM_LINEAR: return 1;
    case PM_CUBIC: return 2;
    case PM_SINC: return 3;
    case PM_BLEP: return 4;
    default: return 0;
    }
}
static inline int mixer_running(uint32_t flags)
{
    const uint32_t needed=PP_FLAG_ARMED|PP_FLAG_HDMI_READY|PP_FLAG_RENDERING;
    return (flags&needed)==needed && !(flags&(PP_FLAG_CAPTURE_FAILED|PP_FLAG_MAI_FAILED));
}
/* Edit exactly one field of a fresh request. Never publish malformed values.
 * MIX_DEFAULTS uses the complete boot defaults word rather than constants.
 */
static inline int mixer_edit(uint32_t current, enum paula_mixer_field field,
                             uint32_t value, uint32_t *result)
{
    if (!result || !paula_mixer_valid(current)) return 0;
    uint32_t next=current;
    switch (field) {
    case MIX_MASTER:
        if (value>100) return 0;
        next=(current&~127u)|value;
        break;
    case MIX_STEREO:
        if (value>100) return 0;
        next=(current&~(127u<<7))|(value<<7);
        break;
    case MIX_RECONSTRUCTION:
        if (value>4) return 0;
        next=(current&~PM_INTERP_MASK)|
             (paula_mixer_pack(0,0,value,0)&PM_INTERP_MASK);
        break;
    case MIX_MUTE0: case MIX_MUTE1: case MIX_MUTE2: case MIX_MUTE3: {
        if (value>1) return 0;
        uint32_t mask=1u<<(15u+(unsigned)(field-MIX_MUTE0));
        next=(current&~mask)|(value?mask:0u);
        break;
    }
    case MIX_DEFAULTS:
        next=value;
        break;
    default: return 0;
    }
    if (!paula_mixer_valid(next)) return 0;
    *result=next;
    return 1;
}
#endif
