/* SPDX-License-Identifier: MIT
 * Host-only mock for the guest-specific resource/Forbid calls. The actual
 * command main and shared ABI checks run unchanged on the host.
 */
#ifndef PAULA_TEST_CLI_MOCK_H
#define PAULA_TEST_CLI_MOCK_H
#define PAULA_GUEST_HOST_H
#include <assert.h>
#include <stdlib.h>
#include "amiga/probe_access.h"
static uint32_t mock_probe[PAULA_PROBE_WORDS];
#define PAULA_GUEST_PROBE mock_probe
static inline int host_has_probe(void)
{
    /* Make a premature compatibility probe fault on a normal host. */
    if (getenv("UNSUPPORTED")) return guest_probe_valid(0,(volatile uint32_t *)1);
    mock_probe[PP_MAGIC]=PAULA_PROBE_MAGIC;
    mock_probe[PP_VERSION]=PAULA_PROBE_VERSION;
    mock_probe[PP_WORDS]=PAULA_PROBE_WORDS;
    mock_probe[PM_MAGIC]=PAULA_MIXER_MAGIC;
    mock_probe[PM_VERSION]=PAULA_MIXER_VERSION;
    mock_probe[PP_FLAGS]=getenv("DISABLED")?0:7;
    mock_probe[PM_REQUEST]=paula_mixer_pack(73,61,4,9);
    if (getenv("BAD_ABI")) mock_probe[PM_VERSION]=0;
    return guest_probe_valid(1,mock_probe);
}
static inline int host_mixer_submit(enum paula_mixer_field f,uint32_t v)
{
    const uint32_t old=mock_probe[PM_REQUEST];
    int ok=guest_mixer_submit(mock_probe,f,v);
    if (!ok) assert(mock_probe[PM_REQUEST]==old);
    else {
        uint32_t expected;
        assert(mixer_edit(old,f,v,&expected) && mock_probe[PM_REQUEST]==expected);
    }
    return ok;
}
#endif
