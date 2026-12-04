/* SPDX-License-Identifier: MIT */
#ifndef EMU68_PAULA_CAPTURE_H
#define EMU68_PAULA_CAPTURE_H
#include "paula_mirror.h"
/* Observe completed CPU writes in big-endian bus order. Odd accesses are
 * conservatively ignored for custom registers: byte lane behaviour on
 * PiStorm32 is not yet validated. No extra physical transactions. */
static inline void paula_capture_access(uint32_t address, uint64_t hi,
                                        uint64_t lo, unsigned size)
{
    if (size != 1 && size != 2 && size != 4 && size != 8 && size != 16) return;
    if (address < PAULA_MIRROR_CHIP_LIMIT) paula_mirror_write(address,hi,lo,size);
    if (address < 0xdff000u || address >= 0xdff200u) return;
    if (size == 1 || (address & 1u)) return;
    for (unsigned i=0; i<size; i+=2) {
        unsigned shift = (size == 16 ? 8u : size) - 2u - (i & 7u);
        uint64_t part = i >= 8 ? lo : hi;
        paula_mirror_capture(address+i, (uint16_t)(part >> (shift*8u)),2);
    }
#ifndef PAULA_HDMI
    /* No renderer yet: drain the diagnostic queue on the producer core. */
    paula_mirror_event event;
    while (paula_mirror_peek(&event)) paula_mirror_pop();
#endif
}
#endif
