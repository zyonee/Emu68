#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hdmi_audio_probe.h"

struct mock { uint32_t pv, sched, gate; unsigned reads, reports, mai; };
static uint32_t read_reg(void *ctx, uint64_t pa)
{
    struct mock *m = ctx;
    m->reads++;
    assert(pa != UINT64_C(0x107c72001c)); /* No FIFO reads. */
    if (pa == UINT64_C(0x107c410000)) return m->pv;
    assert(m->pv == 1u);
    if (pa == UINT64_C(0x107c7014e8)) return m->sched;
    assert(m->sched == 3u);
    if (pa == UINT64_C(0x107c700008)) return m->gate;
    if (pa >= UINT64_C(0x107c720010) && pa <= UINT64_C(0x107c720020)) {
        assert(!(m->gate & 8u));
        m->mai++;
    }
    return 0u;
}
static void report(void *ctx, const char *name, uint32_t value)
{
    struct mock *m = ctx;
    (void)value;
    assert(strlen(name) <= 24u);
    m->reports++;
}
int main(void)
{
    struct mock tests[] = {
        { .pv = 0 }, { .pv = UINT32_MAX }, { .pv = 1, .sched = 0 },
        { .pv = 1, .sched = UINT32_MAX },
        { .pv = 1, .sched = 3, .gate = 8 },
        { .pv = 1, .sched = 3, .gate = UINT32_MAX },
        { .pv = 1, .sched = 3, .gate = 0 }
    };
    for (unsigned i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        struct mock *m = &tests[i];
        bcm2712_hdmi_audio_probe(read_reg, report, m);
        assert(m->reports <= 22);
        if (i < 2) assert(m->reads == 1);
        else if (i < 4) assert(m->reads == 2);
        else if (i < 6) assert(m->reads == 18 && m->mai == 0);
        else assert(m->reads == 22 && m->mai == 4);
    }
    puts("CM5-C1 probe: 7 read-only cases passed");
    return 0;
}
