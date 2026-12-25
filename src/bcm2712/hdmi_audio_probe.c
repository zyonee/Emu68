/* Independent fork: CM5-C1 read-only HDMI0 diagnostic.
 * BCM2712 addresses: bcm2712_hdmi.c and Raspberry Pi Linux bcm2712.dtsi.
 * VC6 register offsets: vc4_hdmi_regs.h (vc6_hdmi_hdmi0_fields).
 * DVP audio gate: clk-bcm2711-dvp.c; bit 3 set disables HDMI0 108 MHz.
 * No packet RAM, FIFO data or clock writes.
 */
#include "hdmi_audio_probe.h"

#define PV0   UINT64_C(0x107c410000)
#define DVP   UINT64_C(0x107c700000)
#define CORE0 UINT64_C(0x107c701400)
#define HD    UINT64_C(0x107c720000)
#define PHY0  UINT64_C(0x107c701d00)
#define RM0   UINT64_C(0x107c702000)

void bcm2712_hdmi_audio_probe(cm5_probe_read_fn read_reg,
                             cm5_probe_report_fn report, void *ctx)
{
    #define READ(name, address) report(ctx, name, read_reg(ctx, address))
    uint32_t pv = read_reg(ctx, PV0);
    report(ctx, "PV0_CONTROL", pv);
    if (!(pv & 1u) || pv == UINT32_MAX) {
        report(ctx, "SKIP_PV0_INACTIVE", 1u);
        return;
    }
    uint32_t sched = read_reg(ctx, CORE0 + 0xe8u);
    report(ctx, "SCHED_CONTROL", sched);
    if ((sched & 3u) != 3u || sched == UINT32_MAX) {
        report(ctx, "SKIP_NOT_ACTIVE_HDMI", 1u);
        return;
    }
    uint32_t gate = read_reg(ctx, DVP + 0x08u);
    report(ctx, "DVP_MISC_CONFIG", gate);
    READ("HD_VID_CTL", HD + 0x44u);
    READ("CORE_HORZA", CORE0 + 0xecu);
    READ("CORE_HORZB", CORE0 + 0xf0u);
    READ("CORE_VERTA0", CORE0 + 0xf4u);
    READ("CORE_VERTB0", CORE0 + 0xf8u);
    READ("DEEP_COLOR_CFG", CORE0 + 0x18cu);
    READ("SCRAMBLER_CTL", CORE0 + 0x1e4u);
    READ("PHY_REFCLK", PHY0 + 0x1cu);
    READ("PHY_VCO_DIV", PHY0 + 0x2cu);
    READ("RM_OFFSET", RM0 + 0x18u);
    READ("PACKET_CONFIG", CORE0 + 0xc4u);
    READ("PACKET_STATUS", CORE0 + 0xccu);
    READ("CRP_CFG", CORE0 + 0xd0u);
    READ("CTS0", CORE0 + 0xd4u);
    READ("CTS1", CORE0 + 0xd8u);
    if ((gate & (1u << 3)) || gate == UINT32_MAX) {
        report(ctx, "SKIP_MAI_CLOCK_OFF", 1u);
        return;
    }
    READ("MAI_CTL", HD + 0x10u);
    READ("MAI_THR", HD + 0x14u);
    READ("MAI_FMT", HD + 0x18u);
    READ("MAI_SMP", HD + 0x20u);
    #undef READ
}
