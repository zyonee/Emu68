/* SPDX-License-Identifier: MIT
 * AI-generated Stage 8F safe replacements for the legacy HUNK commands.
 * Shell only. Build one command per PAULA_CLI_KIND; no argv[0] assumptions.
 */
#include <stdio.h>
#include "paula_host.h"
#ifndef PAULA_CLI_KIND
#error PAULA_CLI_KIND must select a command (0..7)
#endif
#if PAULA_CLI_KIND < 0 || PAULA_CLI_KIND > 7
#error Invalid PAULA_CLI_KIND
#endif
static const char version[] __attribute__((used))="\0$VER: Paula HDMI CLI 1.0 (6.12.2026)";
#if PAULA_CLI_KIND == 5 || PAULA_CLI_KIND == 6
/* Decimal digits only, bounded before multiplication can overflow. */
static int parse_percent(const char *s,uint32_t *value)
{
    uint32_t n=0;
    if (!s || !*s) return 0;
    for (;*s;++s) {
        if (*s<'0' || *s>'9') return 0;
        n=n*10u+(unsigned)(*s-'0');
        if (n>100u) return 0;
    }
    *value=n;
    return 1;
}
#endif
int main(int argc,char **argv)
{
#if PAULA_CLI_KIND == 5 || PAULA_CLI_KIND == 6
    uint32_t percent;
    if (argc!=2 || !parse_percent(argv[1],&percent)) {
        fputs("Expected one decimal percentage (0..100).\n",stderr); return 20;
    }
#else
    (void)argv;
    if (argc!=1) { fputs("This Shell command takes no arguments.\n",stderr); return 20; }
#endif
    if (!host_has_probe()) {
        fputs("Compatible Paula HDMI firmware not detected (requires 8C.1 or later).\n",stderr);
        return 20;
    }
#if PAULA_CLI_KIND == 7
    /* Take the same 128-word snapshot as the legacy tool, then print it.
     * Individual firmware counters remain live, not an atomic snapshot. */
    uint32_t words[PAULA_PROBE_WORDS];
    guest_probe_snapshot(PAULA_GUEST_PROBE,words);
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i)
        if (printf("%08lx\n",(unsigned long)words[i])<0) return 20;
    return (fflush(stdout)==0 && !ferror(stdout))?0:20;
#else
#if PAULA_CLI_KIND <= 4
    int ok=host_mixer_submit(MIX_RECONSTRUCTION,PAULA_CLI_KIND);
#elif PAULA_CLI_KIND == 5
    int ok=host_mixer_submit(MIX_MASTER,percent);
#else
    int ok=host_mixer_submit(MIX_STEREO,percent);
#endif
    if (ok) return 0;
    fputs("Paula renderer unavailable or mixer request rejected.\n",stderr);
    return 20;
#endif
}
