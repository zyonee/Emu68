/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "amiga/probe_access.h"
int main(void)
{
    uint32_t p[PAULA_PROBE_WORDS]={0}, copy[PAULA_PROBE_WORDS];
    /* Inaccessible address: no capability means no probe access. */
    assert(!guest_probe_valid(0,(volatile uint32_t *)1));
    assert(!guest_probe_valid(1,NULL));
    assert(!guest_probe_valid(1,p));
    p[PP_MAGIC]=PAULA_PROBE_MAGIC;
    p[PP_VERSION]=PAULA_PROBE_VERSION;
    p[PP_WORDS]=PAULA_PROBE_WORDS;
    p[PM_MAGIC]=PAULA_MIXER_MAGIC;
    p[PM_VERSION]=PAULA_MIXER_VERSION;
    assert(guest_probe_valid(1,p));
    const unsigned fields[]={PP_MAGIC,PP_VERSION,PP_WORDS,PM_MAGIC,PM_VERSION};
    for (unsigned i=0;i<5;++i) {
        unsigned field=fields[i];
        for (unsigned bit=0;bit<32;++bit) {
            p[field]^=1u<<bit; assert(!guest_probe_valid(1,p)); p[field]^=1u<<bit;
        }
    }
    const uint32_t initial=paula_mixer_pack(73,61,4,9);
    p[PM_REQUEST]=p[PM_DEFAULTS]=initial;
    for (unsigned flags=0;flags<64;++flags) {
        p[PP_FLAGS]=flags; p[PM_REQUEST]=initial;
        int ok=mixer_running(flags);
        assert(guest_mixer_submit(p,MIX_MASTER,15)==ok);
        assert(p[PM_REQUEST]==(ok?paula_mixer_pack(15,61,4,9):initial));
    }
    p[PP_FLAGS]=7;
    p[PM_REQUEST]=initial;
    assert(guest_mixer_submit(p,MIX_STEREO,0));
    assert(p[PM_REQUEST]==paula_mixer_pack(73,0,4,9));
    for (unsigned mode=0;mode<5;++mode) {
        assert(guest_mixer_submit(p,MIX_RECONSTRUCTION,mode));
        assert(p[PM_REQUEST]==paula_mixer_pack(73,0,mode,9));
    }
    assert(!guest_mixer_submit(p,MIX_MASTER,101));
    assert(guest_mixer_submit(p,MIX_DEFAULTS,0));
    assert(p[PM_REQUEST]==initial && !p[PM_APPLIED]);
    p[PM_REQUEST]=0;
    assert(!guest_mixer_submit(p,MIX_MASTER,0) && !p[PM_REQUEST]);
    guest_probe_snapshot(p,copy);
    assert(!memcmp(p,copy,sizeof p));
    puts("Guest probe: missing capability, 160 corrupt ABI bits, renderer flags, field edits and read-only snapshots passed");
}
