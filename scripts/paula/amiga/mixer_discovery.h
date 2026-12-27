/* SPDX-License-Identifier: MIT
 * AI-generated Stage 8C.1 capability check. See documentation/paula.md.
 * Device-tree values are big-endian and need not be naturally aligned.
 */
#ifndef PAULA_GUEST_MIXER_DISCOVERY_H
#define PAULA_GUEST_MIXER_DISCOVERY_H
#include "paula_probe.h"
static inline int capability_matches(const void *data, uint32_t length,
                                     const uint32_t *expected, unsigned words)
{
    const uint8_t *p=data;
    if (!p || length!=words*4u) return 0;
    for (unsigned i=0;i<words;++i) {
        uint32_t word=((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
                      ((uint32_t)p[2]<<8)|p[3];
        if (word!=expected[i]) return 0;
        p+=4;
    }
    return 1;
}

static inline int mixer_capability_matches(const void *data, uint32_t length)
{
    const uint32_t expected[]=PAULA_MIXER_CAP_VALUES;
    return capability_matches(data,length,expected,sizeof(expected)/sizeof(*expected));
}
static inline int cm5_capture_capability_matches(const void *data, uint32_t length)
{
    const uint32_t expected[]=PAULA_CM5_CAPTURE_CAP_VALUES;
    return capability_matches(data,length,expected,sizeof(expected)/sizeof(*expected));
}
#endif
