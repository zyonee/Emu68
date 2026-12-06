/* SPDX-License-Identifier: MIT */
#include "paula_boot.h"
#include "paula_led.h"

#define BOOT_DEFAULT_CELL UINT32_MAX
paula_boot_config paula_boot;

static int cell(paula_boot_property p, uint32_t *out)
{
    if (!p.present) { *out=BOOT_DEFAULT_CELL; return 1; }
    if (p.length!=4 || !p.value) return 0;
    const uint8_t *b=p.value;
    *out=((uint32_t)b[0]<<24)|((uint32_t)b[1]<<16)|((uint32_t)b[2]<<8)|b[3];
    return 1;
}
static int matches(paula_boot_property p, const char *name)
{
    if (!p.value) return 0;
    const char *s=p.value;
    uint32_t i=0;
    while (i<p.length && name[i] && s[i]==name[i]) ++i;
    return i<p.length && i+1u==p.length && name[i]==0 && s[i]==0;
}
unsigned paula_boot_resolve(paula_boot_config *out, paula_boot_property enabled,
                            paula_boot_property core, paula_boot_property latency,
                            paula_boot_property port)
{
    unsigned errors=0;
    uint32_t v;
    *out=(paula_boot_config){0,PAULA_BOOT_DEFAULT_CORE,PAULA_BOOT_DEFAULT_LATENCY_MS,PAULA_HDMI_PORT,1,100,100,PAULA_LED_AUTO,PAULA_ANALOG_A1200,PAULA_TIMING_SUBFRAME};
    /* Raspberry Pi boolean override adds/removes a zero-length property. */
    if (enabled.present) {
        if (enabled.length==0) out->enabled=1;
        else errors|=PAULA_BOOT_BAD_ENABLE;
    }
    if (!cell(core,&v) || (v!=BOOT_DEFAULT_CELL && v!=1 && v!=3)) {
        errors|=PAULA_BOOT_BAD_CORE;
        out->enabled=0; /* Never silently move a requested worker. */
    } else if (v!=BOOT_DEFAULT_CELL) out->core=v;
    if (!cell(latency,&v) || (v!=BOOT_DEFAULT_CELL && v>50))
        errors|=PAULA_BOOT_BAD_LATENCY;
    else if (v!=BOOT_DEFAULT_CELL) out->latency_ms=v;
    if (port.present && !matches(port,"auto")) {
        if (matches(port,"0")) { out->port=0; out->port_auto=0; }
        else if (matches(port,"1")) { out->port=1; out->port_auto=0; }
        else errors|=PAULA_BOOT_BAD_PORT;
    }
    return errors;
}
/* Mixer cells are percentages, not signed values or a sentinel. Missing
 * properties retain the original 100% defaults (including old overlays). */
static unsigned percent(paula_boot_property p, unsigned *out, unsigned error)
{
    uint32_t v;
    *out=100;
    if (!p.present) return 0;
    if (!cell(p,&v) || v>100) return error;
    *out=v;
    return 0;
}
unsigned paula_boot_resolve_mixer(paula_boot_config *out, paula_boot_property volume,
                                  paula_boot_property stereo)
{
    return percent(volume,&out->volume,PAULA_BOOT_BAD_VOLUME) |
           percent(stereo,&out->stereo,PAULA_BOOT_BAD_STEREO);
}
unsigned paula_boot_resolve_filter(paula_boot_config *out, paula_boot_property filter)
{
    out->filter=PAULA_LED_AUTO;
    if (!filter.present || matches(filter,"auto")) return 0;
    if (matches(filter,"off")) out->filter=PAULA_LED_OFF;
    else if (matches(filter,"on")) out->filter=PAULA_LED_ON;
    else return PAULA_BOOT_BAD_FILTER;
    return 0;
}
unsigned paula_boot_resolve_analog(paula_boot_config *out, paula_boot_property analog)
{
    out->analog=PAULA_ANALOG_A1200;
    if (!analog.present || matches(analog,"a1200")) return 0;
    if (matches(analog,"raw")) { out->analog=PAULA_ANALOG_RAW; return 0; }
    return PAULA_BOOT_BAD_ANALOG;
}
unsigned paula_boot_resolve_timing(paula_boot_config *out, paula_boot_property timing)
{
    out->timing=PAULA_TIMING_SUBFRAME;
    if (!timing.present || matches(timing,"subframe")) return 0;
    if (matches(timing,"frame")) { out->timing=PAULA_TIMING_FRAME; return 0; }
    return PAULA_BOOT_BAD_TIMING;
}
unsigned paula_boot_core_state(const paula_boot_config *cfg, unsigned cpu,
                               int async_log, int ppc_enabled)
{
    if (!cfg->enabled || cpu!=cfg->core || (cpu!=1 && cpu!=3))
        return PAULA_CORE_UNAVAILABLE;
    if (cpu==1 && async_log) return PAULA_CORE_SERIAL;
    if (cpu==3 && ppc_enabled) return PAULA_CORE_PPC;
    return PAULA_CORE_READY;
}
unsigned paula_boot_port(const paula_boot_config *cfg, int cfg0, int cfg1)
{
    /* Keep historical auto preference: try the build port first; use the
     * other only if its packet RAM is enabled. Explicit selection is strict. */
    unsigned port=cfg->port;
    if (cfg->port_auto && !(port ? cfg1 : cfg0) && (port ? cfg0 : cfg1)) port^=1u;
    return port;
}
