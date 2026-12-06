/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "amiga/mixer_discovery.h"

int main(void)
{
    const uint32_t words[]=PAULA_MIXER_CAP_VALUES;
    uint8_t bytes[1+sizeof(words)];
    uint8_t *p=bytes+1; /* exercise unaligned FDT cell decoding */
    for (unsigned i=0;i<sizeof(words)/sizeof(*words);++i)
        for (unsigned b=0;b<4;++b)
            p[4*i+b]=(uint8_t)(words[i]>>(24-8*b));
    assert(mixer_capability_matches(p,sizeof(words)));
    assert(!mixer_capability_matches(NULL,sizeof(words)));
    for (unsigned n=0;n<sizeof(words);++n)
        assert(!mixer_capability_matches(p,n));
    assert(!mixer_capability_matches(p,sizeof(words)+1));
    assert(!mixer_capability_matches(p,UINT32_MAX));
    unsigned n=0;
    for (unsigned i=0;i<sizeof(words);++i)
        for (unsigned b=0;b<8;++b) {
            p[i]^=1u<<b;
            assert(!mixer_capability_matches(p,sizeof(words)));
            p[i]^=1u<<b;
            ++n;
        }
    assert(mixer_capability_matches(p,sizeof(words)));
    printf("Capability: valid unaligned data; absent, wrong size and %u single-bit corruptions rejected\n",n);
    return 0;
}
