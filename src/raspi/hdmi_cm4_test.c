/* Experimental Emu68 BCM2711 boot audio test. MPL-2.0.
 * Register layout reference: Linux vc4_hdmi_regs.h and bcm2711.dtsi.
 * No video/PHY/clock-tree writes. Firmware must already enable HDMI.
 */
#include <stdint.h>
#include <stdarg.h>
#include "support.h"
#include "devicetree.h"

extern void put_char(uint8_t c);
extern void *framebuffer;
extern uint32_t pitch, fb_width, fb_height, text_x, text_y;
static void diag_char(void *unused, char c)
{
    (void)unused;
    if (!framebuffer || fb_height < 21 || fb_width < 16) return;
    if (text_x >= (fb_width-8)/8) put_char(10);
    if (text_y >= (fb_height-5)/16) return;
    put_char((uint8_t)c);
}
static unsigned live_mode;
static void diag(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (!live_mode) vkprintf_pc(diag_char, 0, fmt, ap);
    va_end(ap);
    if (!live_mode) {
        va_start(ap, fmt);
        vkprintf(fmt, ap);
        va_end(ap);
    }
    if (!live_mode && framebuffer && pitch && fb_height)
        arm_flush_cache((uintptr_t)framebuffer, pitch*fb_height);
}


static uint64_t ticks(void)
{
    uint64_t v;
    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(v));
    return v;
}
static uint64_t frequency(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
}
static uintptr_t peripheral_base(void)
{
    of_node_t *soc = dt_find_node("/soc");
    if (!soc) return 0;
    of_property_t *p = dt_find_property(soc, "ranges");
    if (!p || !p->op_value) return 0;
    /* BCM2711: one bus cell, two parent cells, one size cell. */
    if (dt_get_property_value_u32(soc, "#address-cells", 0, 0) != 1 ||
        dt_get_property_value_u32(soc->on_parent, "#address-cells", 0, 0) != 2 ||
        dt_get_property_value_u32(soc, "#size-cells", 0, 0) != 1) return 0;
    const uint32_t *r = p->op_value;
    for (unsigned i = 0; i + 4 <= p->op_length / 4; i += 4)
        if (BE32(r[i]) == 0x7e000000 && BE32(r[i+1]) == 0 &&
            BE32(r[i+3]) >= 0x00f20100) return BE32(r[i+2]);
    return 0;
}
static int wait_bit(uintptr_t reg, uint32_t mask, int set, uint64_t timeout)
{
    uint64_t start = ticks();
    do {
        if (!!(rd32le(reg) & mask) == set) return 1;
    } while (ticks() - start < timeout);
    return 0;
}
static uint32_t subframe(int32_t sample, unsigned frame)
{
    static const uint8_t status[] = {4,0,0,2,0xdb};
    uint32_t v = ((uint32_t)sample & 0xffffffu) << 4;
    if (frame < 40 && (status[frame/8] & (1u << (frame%8)))) v |= 1u<<30;
    uint32_t p = v;
    p ^= p >> 16; p ^= p >> 8; p ^= p >> 4;
    if ((0x6996u >> (p & 15)) & 1) v |= 1u<<31;
    return v | (frame == 0 ? 15u : 0u);
}
#ifdef PAULA_HDMI
#include "paula_boot.h"
#include "paula/paula_live.h"
#include "paula/paula_mirror.h"
#include "paula/paula_replay.h"
#include "paula/paula_timed_frame.h"
#include "paula_probe.h"
#include "paula/paula_stream.inc"

#endif

static void run_test(int live)
{
    uintptr_t base = peripheral_base();
    if (!base) { diag("[HDMI-TEST] BCM2711 mapping unavailable\n"); return; }
    unsigned port = PAULA_HDMI_PORT;
#ifdef PAULA_HDMI
    if (live) {
        if (!paula_boot.enabled) return;
        if (paula_boot.port_auto) {
            port=paula_boot_port(&paula_boot,
                !!(rd32le(base+0xf00700+0xbc)&(1u<<16)),
                !!(rd32le(base+0xf00700+0x5000+0xbc)&(1u<<16)));
        } else port=paula_boot.port;
    }
#else
    (void)live;
#endif
    uintptr_t hdmi = base + 0xf00700 + port * 0x5000;
    uintptr_t ram = base + 0xf01b00 + port * 0x5000 + 0x90;
    uintptr_t mai = base + 0xf20010 + port * 0x20;
    uint64_t hz = frequency();
    if (!hz) { diag("[HDMI-TEST] timer unavailable\n"); return; }
    diag("[HDMI-TEST] mapped base=%08x timer=%u\n", (unsigned)base, (unsigned)hz);
    for (unsigned port=0;port<2;port++) {
        uintptr_t h=base+0xf00700+port*0x5000;
        uintptr_t a=base+0xf20010+port*0x20;
        diag("Port %u: cfg=%08x status=%08x MAI=%08x\n", port, rd32le(h+0xbc), rd32le(h+0xc4), rd32le(a));
    }
    uint32_t cfg = rd32le(hdmi+0xbc);
    uint32_t ctl = rd32le(mai);
    diag("[HDMI-TEST] port=%u cfg=%08x ctl=%08x smp=%08x CTS=%08x\n", port, cfg, ctl, rd32le(mai+16), rd32le(hdmi+0xcc));
    if (!(cfg & (1u<<16)) || (ctl & 8u)) { diag("[HDMI-TEST] packet RAM disabled or audio busy; skipped\n"); return; }
    /* Explicit clocks: do not infer TMDS from framebuffer dimensions. */
    uint32_t cts = PAULA_HDMI_TMDS_HZ / 1000u;
    uint32_t n = PAULA_HDMI_AUDIO_HZ / 48000u;
    uint32_t m = 1;
    if (PAULA_HDMI_AUDIO_HZ % 48000u) { n = PAULA_HDMI_AUDIO_HZ / 12000u; m = 4; }
    if (!n || n > 0xffffffu || !cts || cts > 0xfffffu || (uint64_t)n*48000u != (uint64_t)PAULA_HDMI_AUDIO_HZ*m) { diag("[HDMI-TEST] unsupported clock ratio\n"); return; }
    uint32_t old[8] = {rd32le(mai+4),rd32le(mai+8),rd32le(mai+16),rd32le(hdmi+0x9c),rd32le(hdmi+0xa0),rd32le(hdmi+0xb8),rd32le(hdmi+0xc8),rd32le(hdmi+0xcc)};
    uint32_t oldcts1 = rd32le(hdmi+0xd0), packet[9];
    wr32le(hdmi+0xbc,cfg & ~16u);
    if (!wait_bit(hdmi+0xc4,16,0,hz/10)) { wr32le(hdmi+0xbc,cfg); diag("[HDMI-TEST] packet disable timeout\n"); return; }
    for (unsigned i=0;i<9;i++) packet[i]=rd32le(ram+4*i);
    wr32le(mai, 1u|512u|32768u|6u);
    wr32le(mai+16,(n<<8)|(m-1));
    wr32le(mai+8,(9u<<8)|(2u<<16));
    wr32le(mai+4,0x10101010u);
    wr32le(hdmi+0x9c,0x10);
    wr32le(hdmi+0xa0, (3u<<26)|3u);
    wr32le(hdmi+0xb8,(1u<<24)|(1u<<29)|(15u<<10)|3u);
    wr32le(hdmi+0xc8,(1u<<24)|6144u);
    wr32le(hdmi+0xcc,cts); wr32le(hdmi+0xd0,cts);
    wr32le(ram,0x000a0184); wr32le(ram+4,0x00000170);
    for(unsigned i=2;i<9;i++) wr32le(ram+4*i,0);
    wr32le(hdmi+0xbc,cfg|16u);
    unsigned frames=0;
    diag("[HDMI-TEST] N=%u M=%u CTS=%u\n", n,m,cts);
    if (wait_bit(hdmi+0xc4,16,1,hz/10)) {
        wr32le(mai,0x3028u);
#ifdef PAULA_HDMI
        if (live) {
            cm4_render(mai, hz);
        } else
#endif
        {
        uint64_t start=ticks();
        for (;frames<144000 && ticks()-start<4*hz;frames++) {
            /* 1 kHz triangle, about -30 dBFS; identical stereo channels. */
            unsigned phase=frames%48;
            int32_t sample=((int32_t)(phase<24?phase:48-phase)-12)*20000;
            uint32_t word=subframe(sample,frames%192);
            if (!wait_bit(mai,1u<<11,0,hz/100)) break;
            wr32le(mai+12,word);
            if (!wait_bit(mai,1u<<11,0,hz/100)) break;
            wr32le(mai+12,word);
        }
        }
    }
    else diag("[HDMI-TEST] packet enable timeout\n");
    diag("[HDMI-TEST] final MAI=%08x packet=%08x\n", rd32le(mai),rd32le(hdmi+0xc4));
    wr32le(mai,1u|512u); wr32le(mai,0);
    wr32le(hdmi+0xbc,cfg & ~16u);
    if (wait_bit(hdmi+0xc4,16,0,hz/10)) {
        for(unsigned i=0;i<9;i++) wr32le(ram+4*i,packet[i]);
        wr32le(hdmi+0xbc,cfg);
    }
    wr32le(mai+4,old[0]); wr32le(mai+8,old[1]); wr32le(mai+16,old[2]);
    wr32le(hdmi+0x9c,old[3]); wr32le(hdmi+0xa0,old[4]); wr32le(hdmi+0xb8,old[5]);
    wr32le(hdmi+0xc8,old[6]); wr32le(hdmi+0xcc,old[7]); wr32le(hdmi+0xd0,oldcts1);
    diag("[HDMI-TEST] submitted %u frames; continuing boot\n",frames);
}

void hdmi_cm4_test(void)
{
    text_x=0; text_y=0;
    diag("HDMI diagnostic stage 2.1\n");
    run_test(0);
    diag("Photograph this screen - boot resumes in 8 seconds\n");
    uint64_t hz=frequency(), start=ticks();
    while (hz && ticks()-start<8*hz) __asm__ volatile("yield");
}

#ifdef PAULA_HDMI
void hdmi_cm4_live(void)
{
    live_mode=1;
    run_test(1);
    paula_probe_flag(PP_FLAG_RENDERING|PP_FLAG_HDMI_READY,0);
    paula_probe_flag(PP_FLAG_MAI_FAILED,1);
}
#endif
