/* SPDX-License-Identifier: MIT */
#ifndef EMU68_PAULA_BOOT_H
#define EMU68_PAULA_BOOT_H
#include <stdint.h>

#define PAULA_BOOT_DEFAULT_CORE 1u
#define PAULA_BOOT_DEFAULT_LATENCY_MS 50u
#define PAULA_ANALOG_A1200 0u
#define PAULA_ANALOG_RAW 1u
#define PAULA_TIMING_FRAME 0u
#define PAULA_TIMING_SUBFRAME 1u

/* Boot-only configuration, published before secondary cores are released.
 * No runtime writers. The HDMI worker reads the same resolved values. */
typedef struct {
    unsigned enabled, core, latency_ms, port, port_auto;
    unsigned volume, stereo, filter, analog, timing;
} paula_boot_config;
typedef struct {
    const void *value;
    uint32_t length;
    unsigned present;
} paula_boot_property;
enum {
    PAULA_BOOT_BAD_ENABLE=1u, PAULA_BOOT_BAD_CORE=2u,
    PAULA_BOOT_BAD_LATENCY=4u, PAULA_BOOT_BAD_PORT=8u,
    PAULA_BOOT_BAD_VOLUME=16u, PAULA_BOOT_BAD_STEREO=32u, PAULA_BOOT_BAD_FILTER=64u,
    PAULA_BOOT_BAD_ANALOG=128u, PAULA_BOOT_BAD_TIMING=256u
};
enum {
    PAULA_CORE_UNAVAILABLE, PAULA_CORE_READY, PAULA_CORE_SERIAL, PAULA_CORE_PPC
};
extern paula_boot_config paula_boot;
unsigned paula_boot_resolve(paula_boot_config *out, paula_boot_property enabled,
                            paula_boot_property core, paula_boot_property latency,
                            paula_boot_property port);
unsigned paula_boot_resolve_mixer(paula_boot_config *out, paula_boot_property volume,
                                  paula_boot_property stereo);
unsigned paula_boot_resolve_filter(paula_boot_config *out, paula_boot_property filter);
unsigned paula_boot_resolve_analog(paula_boot_config *out, paula_boot_property analog);
unsigned paula_boot_resolve_timing(paula_boot_config *out, paula_boot_property timing);
unsigned paula_boot_core_state(const paula_boot_config *cfg, unsigned cpu,
                               int async_log, int ppc_enabled);
/* cfg0/1 are the observed packet-RAM enable bits, not invented hotplug state. */
unsigned paula_boot_port(const paula_boot_config *cfg, int cfg0, int cfg1);
#endif
