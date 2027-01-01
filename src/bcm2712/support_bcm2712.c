/*
    Copyright © 2025-2026 Claude Schwarz <claude.schwarz@gmail.com>
    Copyright © Emu68 contributors, see AUTHORS

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

/*
 * support_rpi5.c - Minimal-Invasive Raspberry Pi 5 (BCM2712 + RP1) Platform Layer for Emu68
 *
 * - Endian-safe (`-mbig-endian` / `SCTLR_EL1.EE = 1`) MMIO & SRAM mailbox access via `rd32le`/`wr32le`/`LE32`
 * - Protects `BL31` (`0x00000000..0x0007FFFF`) and uses `0x3E000000..0x3E1FFFFF` uncached for SWD + DMA
 * - Streams all `kprintf` + `0xdeadbeef` output live into the SWD telemetry buffer at `0x3E000000`
 * - Boosts Cortex-A76 to 2.4 GHz via BCM2712 VPU mailbox (`0x107C013880`)
 * - Brings up BCM2712 PCIe2 Gen2 x4 + RP1 Southbridge (`0x20001927`), sets Pi 5 fan to 50% speed,
 *   initializes RP1 Cortex-M3 `PROC_PIO0` firmware mailbox, and provides `DW-AXI-DMAC` helpers
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include "A64.h"
#include "config.h"
#include "devicetree.h"
#include "EmuLogo.h"
#include "globals.h"
#include "mmu.h"
#include "tlsf.h"
#include "version.h"
#ifdef PISTORM
#include "ps_protocol.h"
#endif
#include "bcm2712_rp1.h"
#include "support.h"
#include "support_rpi.h"
#include "logo/logo_emu68.h"
#include "logo/logo_ppc.h"
#include "logo/logo_pistorm.h"
#ifdef CM5_HDMI_PROBE
#include "hdmi_audio_probe.h"
#endif
#if defined(CM5_HDMI_TONE) || defined(CM5_HDMI_PCM_TEST)
#include "hdmi_audio_tone.h"
#endif
#ifdef CM5_HDMI_RUNTIME_TEST
#include "hdmi_audio_runtime.h"
#endif


/* VC7 boot splash framebuffer globals (referenced by generic RasPi/PPC code) */
void    *framebuffer = NULL;
uint32_t pitch       = 0;
uint32_t fb_width    = 0;
uint32_t fb_height   = 0;
/* Record only a verified mailbox allocation for the opt-in preview. */
static uint32_t c790_fb_pa,c790_fb_bytes,c790_fb_pitch,c790_fb_w,c790_fb_h;
static void *c790_fb_va;

extern const uint32_t topaz8_charloc[];
extern const uint8_t  topaz8_chardata[];

static int               g_serial_up         = 0;
static int               g_rp1_pio_fw_failed = 0;
static volatile uint32_t g_print_owner       = 0; /* 0 = free, (cpu_id + 1) = held */

static inline uint32_t bcm2712_cur_cpu_tag(void) {
    uint64_t mpidr;
    __asm__ volatile("mrs %0, MPIDR_EL1" : "=r"(mpidr));
    return (uint32_t)((((mpidr >> 8) | mpidr) & 3ULL) + 1ULL);
}

static inline bool bcm2712_print_lock_acquire(void) {
    uint32_t me = bcm2712_cur_cpu_tag();
    if (__atomic_load_n(&g_print_owner, __ATOMIC_RELAXED) == me) {
        return false; /* Reentrant call (e.g. exception handler) on same CPU */
    }
    uint32_t expected = 0;
    while (!__atomic_compare_exchange_n(&g_print_owner, &expected, me, false,
                                        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
        expected = 0;
        __asm__ volatile("yield");
    }
    return true;
}

static inline void bcm2712_print_lock_release(bool acquired) {
    if (acquired) {
        __atomic_store_n(&g_print_owner, 0u, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * 1. SWD Telemetry Logger (@ PA 0x3E000000 / Uncached VA 0xffffffb03e000000)
 * ========================================================================= */
void bcm2712_early_init(void) {
    uint32_t opt_flags = rd32le(BCM2712_TELEMETRY_VA + 0x10u);
    memset((void *)BCM2712_TELEMETRY_VA, 0, 0x10000u);
    wr32le(BCM2712_TELEMETRY_VA + 0x00u, BCM2712_TELE_MAGIC_RUNNING);
    wr32le(BCM2712_TELEMETRY_VA + 0x04u, 0x10u);
    wr32le(BCM2712_TELEMETRY_VA + 0x08u, 0u);
    wr32le(BCM2712_TELEMETRY_VA + 0x10u, opt_flags);
    dsb();
    g_serial_up = 1;
}

static inline void bcm2712_uart10_putc(char c) {
    /* BCM2712 Debug UART10 (PL011 @ 0x10_7D00_1000): active when `uart_2ndstage=1` in config.txt */
    if ((rd32le(BCM2712_BCM2712_UART10_VA + 0x30u) & 0x0101u) == 0x0101u) { /* UARTEN | TXE */
        for (uint32_t sp = 0; sp < 4000u; sp++) {
            if ((rd32le(BCM2712_BCM2712_UART10_VA + 0x18u) & (1u << 5)) == 0u) { /* !TXFF */
                wr32le(BCM2712_BCM2712_UART10_VA + 0x00u, (uint32_t)(uint8_t)c);
                break;
            }
        }
    }
}

void bcm2712_tele_putc(char c) {
    if (!g_serial_up) return;
    uint32_t pos = rd32le(BCM2712_TELEMETRY_VA + 0x08u);
    if (pos + 1u < BCM2712_TELE_LOG_CAP) {
        volatile uint8_t *log_buf = (volatile uint8_t *)(BCM2712_TELEMETRY_VA + BCM2712_TELE_LOG_OFF);
        log_buf[pos]      = (uint8_t)c;
        log_buf[pos + 1u] = 0u;
        wr32le(BCM2712_TELEMETRY_VA + 0x08u, pos + 1u);
    }
    if (c == '\n') bcm2712_uart10_putc('\r');
    bcm2712_uart10_putc(c);
}

#ifdef CM5_BOOT_TRACE
#include "boot_trace.h"
static void bcm2712_boot_trace_putc(char chr);
#endif

static void bcm2712_putc_cb(void *io_base, char chr) {
    (void)io_base;
    bcm2712_tele_putc(chr);
#ifdef CM5_BOOT_TRACE
    bcm2712_boot_trace_putc(chr);
#endif
}

void put_char(uint8_t c) {
    (void)c;
}

void serial_writer(void) {
    for (;;) {
        __asm__ volatile("wfe");
    }
}

void setup_serial(void) {
    g_serial_up = 1;
}

bool is_serial_up(void) {
    return g_serial_up != 0;
}

void __printf_chk(int flag, const char *restrict format, ...) {
    (void)flag;
    va_list v;
    va_start(v, format);
    bool acq = bcm2712_print_lock_acquire();
    vkprintf_pc(bcm2712_putc_cb, NULL, format, v);
    bcm2712_print_lock_release(acq);
    va_end(v);
}

void __fprintf_chk(void *stream, int flag, const char *restrict format, ...) {
    (void)stream;
    (void)flag;
    va_list v;
    va_start(v, format);
    bool acq = bcm2712_print_lock_acquire();
    vkprintf_pc(bcm2712_putc_cb, NULL, format, v);
    bcm2712_print_lock_release(acq);
    va_end(v);
}

void kprintf(const char *restrict format, ...) {
    va_list v;
    va_start(v, format);
    bool acq = bcm2712_print_lock_acquire();
    vkprintf_pc(bcm2712_putc_cb, NULL, format, v);
    bcm2712_print_lock_release(acq);
    va_end(v);
}

void vkprintf(const char *restrict format, va_list args) {
    bool acq = bcm2712_print_lock_acquire();
    vkprintf_pc(bcm2712_putc_cb, NULL, format, args);
    bcm2712_print_lock_release(acq);
}

/* =========================================================================
 * 2. BCM2712 VPU Property Mailbox (@ PA 0x107C013880) — 2.4 GHz CPU Boost
 * ========================================================================= */
#define MBOX0_READ_VA               (BCM2712_BCM2712_MBOX_VA + 0x00ULL)
#define MBOX0_STATUS_VA             (BCM2712_BCM2712_MBOX_VA + 0x18ULL)
#define MBOX1_WRITE_VA              (BCM2712_BCM2712_MBOX_VA + 0x20ULL)
#define MBOX1_STATUS_VA             (BCM2712_BCM2712_MBOX_VA + 0x38ULL)
#define MBOX_STATUS_FULL            0x80000000u
#define MBOX_STATUS_EMPTY           0x40000000u
#define MBOX_CH_PROP                8u

bool bcm2712_vpu_mbox_call(void) {
    uint32_t bus_addr = ((uint32_t)BCM2712_VPU_PROP_PHYS & ~0xC0000000u) | 0xC0000000u;
    dsb();

    for (int i = 0; i < 16; i++) {
        if (rd32le(MBOX0_STATUS_VA) & MBOX_STATUS_EMPTY) break;
        (void)rd32le(MBOX0_READ_VA);
    }
    for (int i = 0; i < 100000; i++) {
        if ((rd32le(MBOX1_STATUS_VA) & MBOX_STATUS_FULL) == 0u) break;
        bcm2712_udelay(1);
    }
    wr32le(MBOX1_WRITE_VA, (bus_addr & ~0xFu) | MBOX_CH_PROP);
    dsb();

    for (int i = 0; i < 200000; i++) {
        if ((rd32le(MBOX0_STATUS_VA) & MBOX_STATUS_EMPTY) == 0u) {
            uint32_t r = rd32le(MBOX0_READ_VA);
            if ((r & 0xFu) == MBOX_CH_PROP) {
                dsb();
                return (rd32le(BCM2712_VPU_PROP_VA + 4u) == 0x80000000u);
            }
        }
        bcm2712_udelay(1);
    }
    return false;
}

static uint32_t bcm2712_vpu_get_clock_hz(uint32_t tag, uint32_t clk_id) {
    wr32le(BCM2712_VPU_PROP_VA +  0u, 8u * 4u);
    wr32le(BCM2712_VPU_PROP_VA +  4u, 0u);
    wr32le(BCM2712_VPU_PROP_VA +  8u, tag);
    wr32le(BCM2712_VPU_PROP_VA + 12u, 8u);
    wr32le(BCM2712_VPU_PROP_VA + 16u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + 20u, clk_id);
    wr32le(BCM2712_VPU_PROP_VA + 24u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + 28u, 0u);
    if (!bcm2712_vpu_mbox_call()) return 0u;
    return rd32le(BCM2712_VPU_PROP_VA + 24u);
}

uint32_t bcm2712_vpu_boost_arm_clock(void) {
    uint32_t max_hz = bcm2712_vpu_get_clock_hz(0x00030004u, 3u);
    if (max_hz == 0u) max_hz = 2400000000u;

    uint32_t meas = 0u;
    for (int attempt = 0; attempt < 5; attempt++) {
        wr32le(BCM2712_VPU_PROP_VA +  0u, 9u * 4u);
        wr32le(BCM2712_VPU_PROP_VA +  4u, 0u);
        wr32le(BCM2712_VPU_PROP_VA +  8u, 0x00038002u); /* SET_CLOCK_RATE */
        wr32le(BCM2712_VPU_PROP_VA + 12u, 12u);
        wr32le(BCM2712_VPU_PROP_VA + 16u, 0u);
        wr32le(BCM2712_VPU_PROP_VA + 20u, 3u);          /* CLOCK_ID_ARM */
        wr32le(BCM2712_VPU_PROP_VA + 24u, max_hz);
        wr32le(BCM2712_VPU_PROP_VA + 28u, 0u);
        wr32le(BCM2712_VPU_PROP_VA + 32u, 0u);
        (void)bcm2712_vpu_mbox_call();
        bcm2712_udelay(attempt == 0 ? 1000u : 50000u);
        meas = bcm2712_vpu_get_clock_hz(0x00030047u, 3u);
        if (meas >= (max_hz > 100000000u ? max_hz - 100000000u : max_hz)) break;
    }
    return meas ? meas : max_hz;
}

/* =========================================================================
 * 2a. BCM2712 VPU Property Mailbox Boot Splash (Emu68 + PiStorm Logo)
 * ========================================================================= */
struct Size get_display_size(void) {
    struct Size sz = { 0, 0 };
    wr32le(BCM2712_VPU_PROP_VA +  0u, 8u * 4u);
    wr32le(BCM2712_VPU_PROP_VA +  4u, 0u);
    wr32le(BCM2712_VPU_PROP_VA +  8u, 0x00040003u); /* GET_PHYSICAL_WIDTH_HEIGHT */
    wr32le(BCM2712_VPU_PROP_VA + 12u, 8u);
    wr32le(BCM2712_VPU_PROP_VA + 16u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + 20u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + 24u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + 28u, 0u);
    if (!bcm2712_vpu_mbox_call()) return sz;
    sz.width  = rd32le(BCM2712_VPU_PROP_VA + 20u);
    sz.height = rd32le(BCM2712_VPU_PROP_VA + 24u);
    return sz;
}

void init_display(struct Size dimensions, void **fb_out, uint32_t *pitch_out) {
    c790_fb_va=NULL;
    if (fb_out)    *fb_out    = NULL;
    if (pitch_out) *pitch_out = 0;
    if (dimensions.width == 0 || dimensions.height == 0) return;

    uint32_t c = 1u;
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);

    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0x00048003u); /* SET_PHYSICAL_WIDTH_HEIGHT */
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 8u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, dimensions.width);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, dimensions.height);

    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0x00048004u); /* SET_VIRTUAL_WIDTH_HEIGHT */
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 8u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, dimensions.width);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, dimensions.height);

    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0x00048005u); /* SET_DEPTH (16-bit RGB565) */
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 4u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 16u);

    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0x00040001u); /* ALLOCATE_BUFFER */
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 8u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);
    uint32_t pos_base = c;
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 64u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);

    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0x00040008u); /* GET_PITCH */
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 4u);
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);
    uint32_t pos_pitch = c;
    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);

    wr32le(BCM2712_VPU_PROP_VA + (c++) * 4u, 0u);          /* END TAG */
    wr32le(BCM2712_VPU_PROP_VA + 0u, c * 4u);

    if (!bcm2712_vpu_mbox_call()) return;

    uint32_t bus_base = rd32le(BCM2712_VPU_PROP_VA + pos_base * 4u);
    uint32_t fb_pitch = rd32le(BCM2712_VPU_PROP_VA + pos_pitch * 4u);
    if (bus_base == 0u || fb_pitch == 0u) return;

    uint32_t pa = bus_base & ~0xC0000000u;
    void *va = (void *)(uintptr_t)BCM2712_PA_TO_UNCACHED_KVA(pa);
    kprintf("[BOOT] Display %ux%u, FB bus=0x%08x pa=0x%08x pitch=%u\n",
            dimensions.width, dimensions.height, bus_base, pa, fb_pitch);

    if (rd32le(BCM2712_VPU_PROP_VA+16u)==0x80000008u &&
        rd32le(BCM2712_VPU_PROP_VA+36u)==0x80000008u &&
        rd32le(BCM2712_VPU_PROP_VA+56u)==0x80000004u &&
        rd32le(BCM2712_VPU_PROP_VA+20u)==dimensions.width &&
        rd32le(BCM2712_VPU_PROP_VA+24u)==dimensions.height &&
        rd32le(BCM2712_VPU_PROP_VA+40u)==dimensions.width &&
        rd32le(BCM2712_VPU_PROP_VA+44u)==dimensions.height &&
        rd32le(BCM2712_VPU_PROP_VA+60u)==16u &&
        rd32le(BCM2712_VPU_PROP_VA+4u*(pos_base-1u))==0x80000008u &&
        rd32le(BCM2712_VPU_PROP_VA+4u*(pos_pitch-1u))==0x80000004u) {
        c790_fb_pa=pa;
        c790_fb_bytes=rd32le(BCM2712_VPU_PROP_VA+4u*(pos_base+1u));
        c790_fb_pitch=fb_pitch;
        c790_fb_w=dimensions.width;c790_fb_h=dimensions.height;
        c790_fb_va=va;
    }
    if (fb_out)    *fb_out    = va;
    if (pitch_out) *pitch_out = fb_pitch;
}

static enum LogoTheme g_logo_theme = GRAY;
static uint32_t g_text_x = 0;
static uint32_t g_text_y = 0;

static uint16_t bcm2712_map_color(uint8_t gray) {
    int r = gray, g = gray, b = gray;
    if (g_logo_theme == BLACK) {
        g = ((120 - (int)gray) * 5) / 4;
        if (g < 0) g = 0;
        if (g > 255) g = 255;
        return (uint16_t)((g >> 3) | ((g >> 2) << 5) | ((g >> 3) << 11));
    }
    if (g_logo_theme != GRAY) {
        int gi = 240 - (int)gray;
        switch (g_logo_theme) {
            case CLAY:   r = -385 + ((gi *  902) >> 8); g = -171 + ((gi *  434) >> 8); b =  -71 + ((gi *  211) >> 8); break;
            case REGAL:  r = -456 + ((gi * 1030) >> 8); g = -271 + ((gi *  668) >> 8); b =   69 + ((gi *   11) >> 8); break;
            case REEF:   r = -540 + ((gi * 1191) >> 8); g =  -97 + ((gi *  334) >> 8); b =  -18 + ((gi *  167) >> 8); break;
            case ORCHID: r = -229 + ((gi *  584) >> 8); g = -473 + ((gi * 1069) >> 8); b = -302 + ((gi *  768) >> 8); break;
            case DUNE:   r = -426 + ((gi * 1007) >> 8); g = -315 + ((gi *  796) >> 8); b = -173 + ((gi *  518) >> 8); break;
            case EMBER:  r = -432 + ((gi *  996) >> 8); g = -239 + ((gi *  584) >> 8); b = -239 + ((gi *  584) >> 8); break;
            case MOSS:   r =  806 + ((gi * -1197) / 256); g = 684 + ((gi * -941) / 256); b = 708 + ((gi * -1002) / 256); break;
            case BONE:   r = -510 + ((gi * 1152) >> 8); g = -492 + ((gi * 1113) >> 8); b = -439 + ((gi * 1007) >> 8); break;
            case PURPLE: r = -330 + ((gi *  848) >> 8); g = -343 + ((gi *  768) >> 8); b =  -91 + ((gi *  341) >> 8); break;
            case WB13:   r = -665 + ((gi * 1419) >> 8); g =  -48 + ((gi *  284) >> 8); b =  613 + ((gi * -946) / 256); break;
            case WB20i:  r =  -75 + ((gi *  378) >> 8); g =   47 + ((gi *  189) >> 8); b =  232 + ((gi *  -95) / 256); break;
            case WB20:   r =  347 + ((gi * -378) / 256); g = 259 + ((gi * -189) / 256); b = 126 + ((gi *   95) >> 8); break;
            default: break;
        }
        if (r < 0) r = 0; else if (r > 255) r = 255;
        if (g < 0) g = 0; else if (g > 255) g = 255;
        if (b < 0) b = 0; else if (b > 255) b = 255;
    }
    return (uint16_t)((b >> 3) | ((g >> 2) << 5) | ((r >> 3) << 11));
}

static void bcm2712_fb_putc(void *unused, char ch) {
    (void)unused;
    uint8_t c = (uint8_t)ch;
    if (!framebuffer || !pitch) return;
    if (c == 10) {
        g_text_x = 0;
        g_text_y++;
        return;
    }
    if (c < 32) return;
    uint16_t *pos = (uint16_t *)((uintptr_t)framebuffer + (g_text_y * 16u + 5u) * pitch);
    pos += 4u + g_text_x * 8u;
    uint32_t loc = (topaz8_charloc[c - 32] >> 16) >> 3;
    const uint8_t *data = &topaz8_chardata[loc];
    const uint16_t color = LE16(bcm2712_map_color(40));
    for (int y = 0; y < 16; y++) {
        uint8_t byte = *data;
        for (int x = 0; x < 8; x++) {
            if (byte & (0x80u >> x)) pos[x] = color;
        }
        if (y & 1) data += 192;
        pos += pitch / 2u;
    }
    g_text_x++;
}

#ifdef CM5_BOOT_TRACE
/* Keep the existing logger and bus operations intact. The optional screen
 * sink is restricted to CPU0, the original splash geometry, and 30 seconds
 * (90 for the explicit native endurance trial) or 256 numbered lines. No additional GPU mailbox calls are made. */
static struct cm5_trace_cursor g_boot_trace;
static void *g_trace_fb;
static uint32_t g_trace_pitch, g_trace_width, g_trace_height;
static uint64_t g_trace_start, g_trace_ticks;

static void cm5_trace_clear_row(void *ctx, unsigned row)
{
    (void)ctx;
    const uint16_t bg = LE16(bcm2712_map_color(235));
    for (unsigned y = 0; y < 16u; ++y) {
        uint16_t *p = (uint16_t *)((uintptr_t)g_trace_fb +
                                 (row * 16u + 5u + y) * g_trace_pitch);
        for (unsigned x = 0; x < 640u; ++x)
            p[x] = bg;
    }
}

static void cm5_trace_draw_glyph(void *ctx, unsigned row, unsigned col, char ch)
{
    (void)ctx;
    g_text_x = col;
    g_text_y = row;
    bcm2712_fb_putc(NULL, ch);
}

static void bcm2712_boot_trace_putc(char chr)
{
    if (!g_trace_fb || bcm2712_cur_cpu_tag() != 1u)
        return;
    if (framebuffer != g_trace_fb || pitch != g_trace_pitch ||
        fb_width != g_trace_width || fb_height != g_trace_height ||
        bcm2712_cntpct() - g_trace_start >= g_trace_ticks) {
        g_trace_fb = NULL;
        return;
    }
    cm5_trace_putc(&g_boot_trace, chr, cm5_trace_clear_row,
                   cm5_trace_draw_glyph, NULL);
    if (chr == '\n')
        dsb();
}

static void bcm2712_boot_trace_start(bool native_endurance)
{
    if (!framebuffer || fb_width < 640u || fb_height < 480u ||
        pitch < fb_width * 2u || (pitch & 1u))
        return;

    bool acquired = bcm2712_print_lock_acquire();
    g_trace_fb = framebuffer;
    g_trace_pitch = pitch;
    g_trace_width = fb_width;
    g_trace_height = fb_height;
    g_boot_trace = (struct cm5_trace_cursor){0};
    g_trace_start = bcm2712_cntpct();
    g_trace_ticks = (uint64_t)bcm2712_cntfrq() * (native_endurance ? 90u : 30u);

    for (unsigned row = 0; row <= CM5_TRACE_ROWS; ++row)
        cm5_trace_clear_row(NULL, row);
    const char *title = native_endurance ?
        "CM5 BOOT TRACE - CPU0 - 90s / 256 lines - highest number is newest" :
        "CM5 BOOT TRACE - CPU0 - 30s / 256 lines - highest number is newest";
    for (unsigned i = 0; title[i]; ++i)
        cm5_trace_draw_glyph(NULL, 0, i, title[i]);

    /* Replay a short tail of the existing telemetry, including messages
     * from before the splash existed. Ignore a truncated first line. */
    uint32_t end = rd32le(BCM2712_TELEMETRY_VA + 0x08u);
    if (end > BCM2712_TELE_LOG_CAP)
        end = BCM2712_TELE_LOG_CAP;
    volatile const uint8_t *log = (volatile const uint8_t *)
        (BCM2712_TELEMETRY_VA + BCM2712_TELE_LOG_OFF);
    uint32_t begin = end > 1000u ? end - 1000u : 0u;
    if (begin) {
        while (begin < end && log[begin++] != '\n') {}
    }
    for (uint32_t i = begin; i < end; ++i)
        bcm2712_boot_trace_putc((char)log[i]);
    bcm2712_boot_trace_putc('\n');
    const char *ready = "[TRACE] Splash ready; live CPU0 log follows\n";
    for (const char *p = ready; *p; ++p)
        bcm2712_boot_trace_putc(*p);
    dsb();
    bcm2712_print_lock_release(acquired);
}
#endif

static struct EmuLogo *bcm2712_rle_decode(uint8_t *logo_rle, uint32_t length) {
    uint32_t w = 0, h = 0;
    uint8_t *p = logo_rle;
    while (1) {
        w = (w << 7) | (*p & 0x7fu);
        if ((*p++ & 0x80u) == 0u) break;
    }
    while (1) {
        h = (h << 7) | (*p & 0x7fu);
        if ((*p++ & 0x80u) == 0u) break;
    }
    uint32_t hdr = (uint32_t)(p - logo_rle);
    if (hdr >= length) return NULL;
    logo_rle = p;
    length  -= hdr;

    uint32_t total = w * h;
    struct EmuLogo *logo = (struct EmuLogo *)tlsf_malloc(tlsf, sizeof(struct EmuLogo) + total);
    if (!logo) return NULL;
    logo->el_Width  = w;
    logo->el_Height = h;
    logo->el_Data   = (uint8_t *)((uintptr_t)logo + sizeof(struct EmuLogo));

    uint32_t pos = 0, outpos = 0;
    while (pos < length && outpos < total) {
        unsigned char c = logo_rle[pos++];
        int diff = (c & 0x40u) ? 1 : 0;
        uint32_t count = c & 0x3fu;
        while ((c & 0x80u) && pos < length) {
            count <<= 7;
            c = logo_rle[pos++];
            count |= c & 0x7fu;
        }
        if (diff) {
            for (uint32_t i = 0; i < count && pos < length && outpos < total; i++) {
                logo->el_Data[outpos++] = logo_rle[pos++];
            }
        } else {
            if (pos >= length) break;
            uint8_t pix = logo_rle[pos++];
            for (uint32_t i = 0; i < count && outpos < total; i++) {
                logo->el_Data[outpos++] = pix;
            }
        }
    }
    return logo;
}

static void bcm2712_draw_logo(struct EmuLogo *logo, uint32_t start_x, uint32_t start_y) {
    if (!logo || !framebuffer || !pitch) return;
    uint32_t pix_cnt = logo->el_Width * logo->el_Height;
    uint32_t x = 0;
    uint8_t *data = logo->el_Data;
    uint16_t *buff = (uint16_t *)((uintptr_t)framebuffer + pitch * start_y) + start_x;
    while (pix_cnt--) {
        buff[x++] = LE16(bcm2712_map_color(*data++));
        if (x >= logo->el_Width) {
            buff += pitch / 2u;
            x = 0;
        }
    }
}

extern bool bcm2712_hdmi0_get_overlay_mode(uint32_t *w_out, uint32_t *h_out, uint32_t *refresh_out, bool *dvi_out);
extern bool bcm2712_hdmi0_apply_mode(uint32_t w, uint32_t h, uint32_t refresh, bool dvi);

static bool c790_fb_verified(void);
static void bcm2712_display_logo(bool early) {
    uint32_t ov_w = 0u, ov_h = 0u, ov_r = 60u;
    bool ov_dvi = false;
    bool use_overlay = bcm2712_hdmi0_get_overlay_mode(&ov_w, &ov_h, &ov_r, &ov_dvi);

    struct Size sz = (use_overlay && ov_w && ov_h) ? (struct Size){ ov_w, ov_h } : get_display_size();
    if (sz.width == 0 || sz.height == 0) {
        kprintf("[BOOT] No HDMI display detected, skipping splash screen\n");
        return;
    }

    of_node_t *e = dt_find_node("/emu68");
    if (e) {
        of_property_t *prop = dt_find_property(e, "logo-color");
        if (prop && prop->op_value) {
            g_logo_theme = (enum LogoTheme)(*(uint32_t *)prop->op_value);
        }
    }

    /* Cap VPU boot-splash framebuffer to <= 1920x1080 (16bpp): requesting a
     * larger framebuffer (e.g. 1920x1200 = 4.6 MiB) via VPU ALLOCATE_BUFFER
     * can lock up the BCM2712 VPU firmware mailbox. The HVS scales cleanly. */
    if (sz.width > 1920u || sz.height > 1080u) {
        sz.width  = 1280u;
        sz.height = 720u;
    }

    fb_width  = sz.width;
    fb_height = sz.height;
    init_display(sz, &framebuffer, &pitch);
    if (early && !c790_fb_verified()) return;
    if (!framebuffer || !pitch) {
        if (use_overlay) {
            (void)bcm2712_hdmi0_apply_mode(ov_w, ov_h, ov_r, ov_dvi);
        }
        return;
    }

    struct EmuLogo *emu68logo = bcm2712_rle_decode(logo_emu68, logo_emu68_len);
    if (!emu68logo) {
        if (use_overlay) {
            (void)bcm2712_hdmi0_apply_mode(ov_w, ov_h, ov_r, ov_dvi);
        }
        return;
    }

    /* Clear entire screen to background color from top-left pixel of logo */
    uint16_t bg = LE16(bcm2712_map_color(emu68logo->el_Data[0]));
    for (uint32_t y = 0; y < sz.height; y++) {
        uint16_t *row = (uint16_t *)((uintptr_t)framebuffer + y * pitch);
        for (uint32_t x = 0; x < sz.width; x++) row[x] = bg;
    }

    uint32_t start_x = (sz.width  > emu68logo->el_Width)  ? (sz.width  - emu68logo->el_Width)  / 2u : 0u;
    uint32_t start_y = (sz.height > emu68logo->el_Height) ? (sz.height - emu68logo->el_Height) / 2u : 0u;

    g_text_y = (fb_height > 21u) ? (fb_height - 16u - 5u) / 16u : 0u;
    uint32_t ver_len = (uint32_t)strlen(&VERSION_STRING[6]);
#ifdef PISTORM
    struct EmuLogo *pistormlogo = bcm2712_rle_decode(logo_pistorm, logo_pistorm_len);
    if (pistormlogo && start_y > (pistormlogo->el_Height + 10u) / 2u) {
        start_y -= (pistormlogo->el_Height + 10u) / 2u;
    }
    const char *board_prefix = "PiStorm32lite, ";
    ver_len += (uint32_t)strlen(board_prefix);
#endif
    g_text_x = (fb_width > ver_len * 8u + 8u) ? (fb_width - ver_len * 8u - 1u) / 8u : 0u;

    bcm2712_draw_logo(emu68logo, start_x, start_y);
    if (e && dt_find_property(e, "enable-ppc")) {
        struct EmuLogo *ppclogo = bcm2712_rle_decode(logo_ppc, logo_ppc_len);
        if (ppclogo) {
            bcm2712_draw_logo(ppclogo, start_x + emu68logo->el_Width, start_y + 49u);
            tlsf_free(tlsf, ppclogo);
        }
    }
    start_y += emu68logo->el_Height + 10u;
    tlsf_free(tlsf, emu68logo);

#ifdef PISTORM
    if (pistormlogo) {
        uint32_t px = (sz.width > pistormlogo->el_Width) ? (sz.width - pistormlogo->el_Width) / 2u : 0u;
        if (start_y + pistormlogo->el_Height <= sz.height) {
            bcm2712_draw_logo(pistormlogo, px, start_y);
        }
        tlsf_free(tlsf, pistormlogo);
    }
    for (const char *p = board_prefix; *p; p++) bcm2712_fb_putc(NULL, *p);
#endif
    for (const char *p = &VERSION_STRING[6]; *p; p++) bcm2712_fb_putc(NULL, *p);
    g_text_x = 0;
    g_text_y = 0;

    if (g_rp1_pio_fw_failed) {
        const uint16_t col_red   = LE16(0xF800u); /* Bright red */
        const uint16_t col_dark  = LE16(0x1800u); /* Dark red/maroon panel */
        const uint16_t col_white = LE16(0xFFFFu); /* White */
        const uint16_t col_yel   = LE16(0xFFE0u); /* Yellow */

        const uint32_t s_title = (fb_width >= 1280u) ? 5u : 3u;
        const uint32_t s_sub   = (fb_width >= 1280u) ? 3u : 2u;
        const uint32_t s_hint  = (fb_width >= 1280u) ? 2u : 1u;

        const char *l1 = "!! PI 5 / CM5 EEPROM TOO OLD !!";
        const char *l2 = "RP1 PIO FIRMWARE MISSING - CANNOT BOOT";
        const char *l3 = "UPDATE BOOTLOADER EEPROM (>= 2025-01)";
        const char *l4 = "RASPBERRY PI IMAGER -> MISC UTILITY IMAGES -> BOOTLOADER";

        uint32_t pad_x = (fb_width >= 1280u) ? 40u : 16u;
        uint32_t bx0 = pad_x;
        uint32_t bx1 = (fb_width > pad_x) ? (fb_width - pad_x) : fb_width;
        uint32_t by0 = (fb_height >= 720u) ? 24u : 10u;
        uint32_t h1  = 8u * s_title + 24u;
        uint32_t bh  = h1 + (8u * s_sub) + 2u * (8u * s_hint) + 72u;
        if (by0 + bh > fb_height) bh = fb_height - by0;

        /* Fill dark panel + thick bright red border + bright red header bar */
        for (uint32_t y = by0; y < by0 + bh; y++) {
            uint16_t *row = (uint16_t *)((uintptr_t)framebuffer + y * pitch);
            int border_y = (y < by0 + 6u) || (y >= by0 + bh - 6u);
            int header_y = (y >= by0 + 6u) && (y < by0 + 6u + h1);
            for (uint32_t x = bx0; x < bx1; x++) {
                int border_x = (x < bx0 + 6u) || (x >= bx1 - 6u);
                if (border_y || border_x || header_y) row[x] = col_red;
                else row[x] = col_dark;
            }
        }

        /* Helper lambda-style macro to draw centered scaled Topaz8 string */
        #define DRAW_CENTERED(STR, CY, SCALE, COL) do { \
            const char *_s = (STR); \
            uint32_t _len = (uint32_t)strlen(_s); \
            uint32_t _w = _len * 8u * (SCALE); \
            uint32_t _x0 = (fb_width > _w) ? (fb_width - _w) / 2u : 0u; \
            for (uint32_t _i = 0; _i < _len; _i++) { \
                uint8_t _c = (uint8_t)_s[_i]; \
                if (_c < 32u || _c > 127u) continue; \
                uint32_t _loc = (topaz8_charloc[_c - 32u] >> 16) >> 3; \
                const uint8_t *_gd = &topaz8_chardata[_loc]; \
                for (uint32_t _gy = 0; _gy < 8u; _gy++) { \
                    uint8_t _bits = _gd[_gy * 192u]; \
                    for (uint32_t _gx = 0; _gx < 8u; _gx++) { \
                        if (!(_bits & (0x80u >> _gx))) continue; \
                        uint32_t _px = _x0 + (_i * 8u + _gx) * (SCALE); \
                        uint32_t _py = (CY) + _gy * (SCALE); \
                        for (uint32_t _sy = 0; _sy < (SCALE) && (_py + _sy) < fb_height; _sy++) { \
                            uint16_t *_r = (uint16_t *)((uintptr_t)framebuffer + (_py + _sy) * pitch); \
                            for (uint32_t _sx = 0; _sx < (SCALE) && (_px + _sx) < fb_width; _sx++) { \
                                _r[_px + _sx] = (COL); \
                            } \
                        } \
                    } \
                } \
            } \
        } while (0)

        uint32_t cy = by0 + 18u;
        DRAW_CENTERED(l1, cy, s_title, col_white);
        cy = by0 + 6u + h1 + 16u;
        DRAW_CENTERED(l2, cy, s_sub, col_red);
        cy += 8u * s_sub + 16u;
        DRAW_CENTERED(l3, cy, s_hint, col_yel);
        cy += 8u * s_hint + 12u;
        DRAW_CENTERED(l4, cy, s_hint, col_white);

        #undef DRAW_CENTERED

        dsb();
        if (use_overlay) {
            (void)bcm2712_hdmi0_apply_mode(ov_w, ov_h, ov_r, ov_dvi);
        }
        kprintf("[PI5] Halting on splash screen due to outdated Pi 5/CM5 bootloader EEPROM.\n");
        for (;;) {
            __asm__ volatile("wfe");
        }
    }
    dsb();
    if (use_overlay) {
        (void)bcm2712_hdmi0_apply_mode(ov_w, ov_h, ov_r, ov_dvi);
    }
}

/* =========================================================================
 * 2b. BCM2712 V3D 7.1.7 (VideoCore VII) Power-On & SMS Reset
 * ========================================================================= */
void bcm2712_v3d_init(void) {
    /* 1. Enable VPU Clock ID 5 (RPI_FIRMWARE_V3D_CLK_ID = 5) and set max rate */
    uint32_t max_hz = bcm2712_vpu_get_clock_hz(0x00030004u, 5u);
    if (max_hz == 0u) max_hz = 800000000u;

    /* SET_CLOCK_STATE (0x00038001): clk_id=5, state=1 (ON) */
    wr32le(BCM2712_VPU_PROP_VA +  0u, 8u * 4u);
    wr32le(BCM2712_VPU_PROP_VA +  4u, 0u);
    wr32le(BCM2712_VPU_PROP_VA +  8u, 0x00038001u);
    wr32le(BCM2712_VPU_PROP_VA + 12u, 8u);
    wr32le(BCM2712_VPU_PROP_VA + 16u, 8u);
    wr32le(BCM2712_VPU_PROP_VA + 20u, 5u);
    wr32le(BCM2712_VPU_PROP_VA + 24u, 1u);
    wr32le(BCM2712_VPU_PROP_VA + 28u, 0u);
    (void)bcm2712_vpu_mbox_call();

    /* SET_CLOCK_RATE (0x00038002): clk_id=5, rate=max_hz */
    wr32le(BCM2712_VPU_PROP_VA +  0u, 9u * 4u);
    wr32le(BCM2712_VPU_PROP_VA +  4u, 0u);
    wr32le(BCM2712_VPU_PROP_VA +  8u, 0x00038002u);
    wr32le(BCM2712_VPU_PROP_VA + 12u, 12u);
    wr32le(BCM2712_VPU_PROP_VA + 16u, 12u);
    wr32le(BCM2712_VPU_PROP_VA + 20u, 5u);
    wr32le(BCM2712_VPU_PROP_VA + 24u, max_hz);
    wr32le(BCM2712_VPU_PROP_VA + 28u, 0u);
    wr32le(BCM2712_VPU_PROP_VA + 32u, 0u);
    (void)bcm2712_vpu_mbox_call();
    bcm2712_udelay(100);

    uint32_t cur_hz = bcm2712_vpu_get_clock_hz(0x00030002u, 5u);

    /* 2. Ensure PM_GRAFX_2712 (0xf5200304 = VC7 win +0x1200304) has PM_V3DRSTN (BIT(6)) deasserted */
    const uintptr_t pm_grafx = 0xf5200304ULL;
    uint32_t pm = rd32le(pm_grafx);
    if ((pm & (1u << 6)) == 0u) {
        wr32le(pm_grafx, 0x5a000000u | pm | (1u << 6));
        bcm2712_udelay(50);
        pm = rd32le(pm_grafx);
    }

    /* 3. Wake V3D 7.1 SMS (0xf2c0c800 REE_CS, 0xf2c0cc00 TEE_CS) */
    const uintptr_t sms_ree = 0xf2c0c800ULL;
    const uintptr_t sms_tee = 0xf2c0cc00ULL;
    wr32le(sms_tee, (1u << 29)); /* V3D_SMS_CLEAR_POWER_OFF */
    for (int i = 0; i < 10000; i++) {
        if ((rd32le(sms_tee) & 0xFu) == 0u) break; /* V3D_SMS_IDLE */
        bcm2712_udelay(10);
    }
    wr32le(sms_ree, 0x4u); /* v3d_reset_sms(): V3D_SMS_STATE = 0x4 */
    for (int i = 0; i < 10000; i++) {
        uint32_t st = rd32le(sms_ree) & 0xFu;
        if (st != 1u && st != 2u) break; /* != ISOLATING_FOR_RESET && != RESETTING */
        bcm2712_udelay(10);
    }
    dsb();

    /* 4. Read HUB identification registers (CORE0 probed after confirming SMS/clock) */
    const uintptr_t hub = 0xf2c00000ULL;
    uint32_t uifcfg = rd32le(hub + 0x04u);
    uint32_t hid0   = rd32le(hub + 0x08u);
    uint32_t hid1   = rd32le(hub + 0x0cu);
    uint32_t hid2   = rd32le(hub + 0x10u);
    uint32_t hid3   = rd32le(hub + 0x14u);
    uint32_t mmudbg = rd32le(hub + 0x120cu);

    kprintf("[V3D] BCM2712 V3D 7.1 init: clk=%u MHz (max=%u) pm=0x%08x sms_ree=0x%08x sms_tee=0x%08x\n",
            cur_hz / 1000000u, max_hz / 1000000u, pm, rd32le(sms_ree), rd32le(sms_tee));
    kprintf("[V3D] HUB: UIFCFG=0x%08x ID0=0x%08x ID1=0x%08x ID2=0x%08x ID3=0x%08x MMU_DBG=0x%08x\n",
            uifcfg, hid0, hid1, hid2, hid3, mmudbg);
}

/* =========================================================================
 * 3. Big-Endian-Safe BCM2712 PCIe2 + RP1 + 50% Cooling Fan Initialization
 * ========================================================================= */
static inline void wr_fld_le(uintptr_t va, uint32_t mask, int shift, uint32_t val) {
    uint32_t r = rd32le(va);
    r = (r & ~mask) | ((val << shift) & mask);
    wr32le(va, r);
}

#define PCIE_CAP_REGS                           0x00ACu
#define PCIE_RC_CFG_VENDOR_REG1                 0x0188u
#define PCIE_RC_CFG_PRIV1_ID_VAL3               0x043Cu
#define PCIE_RC_CFG_PRIV1_LINK_CAP              0x04DCu
#define PCIE_RC_TL_VDM_CTL1                     0x0A0Cu
#define PCIE_RC_TL_VDM_CTL0                     0x0A20u
#define PCIE_RC_DL_MDIO_ADDR                    0x1100u
#define PCIE_RC_DL_MDIO_WR_DATA                 0x1104u
#define PCIE_RC_DL_MDIO_RD_DATA                 0x1108u
#define PCIE_RC_PL_PHY_CTL_15                   0x184Cu
#define PCIE_MISC_MISC_CTRL                     0x4008u
#define PCIE_MISC_CPU_2_PCIE_MEM_WIN0_LO        0x400Cu
#define PCIE_MISC_CPU_2_PCIE_MEM_WIN0_HI        0x4010u
#define PCIE_MISC_RC_BAR1_CONFIG_LO             0x402Cu
#define PCIE_MISC_RC_BAR1_CONFIG_HI             0x4030u
#define PCIE_MISC_RC_BAR2_CONFIG_LO             0x4034u
#define PCIE_MISC_RC_BAR2_CONFIG_HI             0x4038u
#define PCIE_MISC_RC_BAR3_CONFIG_LO             0x403Cu
#define PCIE_MISC_RC_CONFIG_RETRY_TIMEOUT       0x405Cu
#define PCIE_MISC_PCIE_CTRL                     0x4064u
#define PCIE_MISC_PCIE_STATUS                   0x4068u
#define PCIE_MISC_REVISION                      0x406Cu
#define PCIE_MISC_CPU_2_PCIE_MEM_WIN0_BASE_LIMIT 0x4070u
#define PCIE_MISC_CPU_2_PCIE_MEM_WIN0_BASE_HI   0x4080u
#define PCIE_MISC_CPU_2_PCIE_MEM_WIN0_LIMIT_HI  0x4084u
#define PCIE_MISC_CTRL_1                        0x40A0u
#define PCIE_MISC_UBUS_CTRL                     0x40A4u
#define PCIE_MISC_UBUS_TIMEOUT                  0x40A8u
#define PCIE_MISC_UBUS_BAR1_CONFIG_REMAP        0x40ACu
#define PCIE_MISC_UBUS_BAR1_CONFIG_REMAP_HI     0x40B0u
#define PCIE_MISC_UBUS_BAR2_CONFIG_REMAP        0x40B4u
#define PCIE_MISC_UBUS_BAR2_CONFIG_REMAP_HI     0x40B8u
#define PCIE_MISC_VDM_PRIORITY_TO_QOS_MAP_HI    0x4164u
#define PCIE_MISC_VDM_PRIORITY_TO_QOS_MAP_LO    0x4168u
#define PCIE_MISC_AXI_INTF_CTRL                 0x416Cu
#define PCIE_MISC_AXI_READ_ERROR_DATA           0x4170u
#define PCIE_MISC_HARD_DEBUG                    0x4304u
#define  PCIE_HARD_DEBUG_CLKREQ_MASK            (0x2u | 0x10000u | 0x100000u | 0x200000u)
#define  PCIE_HARD_DEBUG_SERDES_IDDQ            0x08000000u
#define PCIE_EXT_CFG_DATA                       0x8000u
#define PCIE_EXT_CFG_INDEX                      0x9000u

#define PCI_COMMAND                             0x04u
#define  PCI_COMMAND_MEMORY                     0x0002u
#define  PCI_COMMAND_MASTER                     0x0004u
#define  PCI_COMMAND_PARITY                     0x0040u
#define  PCI_COMMAND_SERR                       0x0100u
#define PCI_CACHE_LINE_SIZE                     0x0Cu
#define PCI_BASE_ADDRESS_0                      0x10u
#define PCI_BASE_ADDRESS_1                      0x14u
#define PCI_BASE_ADDRESS_2                      0x18u
#define PCI_SECONDARY_BUS                       0x19u
#define PCI_SUBORDINATE_BUS                     0x1Au
#define PCI_MEMORY_BASE                         0x20u
#define PCI_MEMORY_LIMIT                        0x22u
#define PCI_INTERRUPT_PIN                       0x3Du
#define PCI_BRIDGE_CONTROL                      0x3Eu
#define  PCI_BRIDGE_CTL_PARITY                  0x01u
#define PCI_EXP_LNKCAP                          0x0Cu
#define PCI_EXP_LNKSTA                          0x12u
#define PCI_EXP_RTCTL                           0x1Cu
#define  PCI_EXP_RTCTL_CRSSVE                   0x10u
#define PCI_EXP_LNKCTL2                         0x30u

static int bcm2712_rescal_deassert(void) {
    uint32_t start = rd32le(BCM2712_BCM2712_RESCAL_VA + 0x00u);
    wr32le(BCM2712_BCM2712_RESCAL_VA + 0x00u, start | 1u);
    (void)rd32le(BCM2712_BCM2712_RESCAL_VA + 0x00u);
    for (uint32_t i = 0; i < 2000u; i++) {
        if (rd32le(BCM2712_BCM2712_RESCAL_VA + 0x08u) & 1u) {
            uint32_t r = rd32le(BCM2712_BCM2712_RESCAL_VA + 0x00u);
            wr32le(BCM2712_BCM2712_RESCAL_VA + 0x00u, r & ~1u);
            return 0;
        }
        bcm2712_udelay(10);
    }
    return -1;
}

static void bcm2712_reset_line(uint32_t id, bool assert_rst) {
    const uintptr_t bank_va = BCM2712_BCM2712_RESET_VA + (uintptr_t)((id >> 5) * 0x18u);
    const uint32_t  bit     = (1u << (id & 31u));
    if (assert_rst) {
        wr32le(bank_va + 0x00u, bit);
        (void)rd32le(bank_va + 0x08u);
    } else {
        wr32le(bank_va + 0x04u, bit);
        (void)rd32le(bank_va + 0x08u);
        bcm2712_udelay(150);
    }
}

static void pcie2_mdio_write(uint8_t port, uint8_t regad, uint16_t wrdata) {
    uint32_t pkt = ((uint32_t)port << 16) | (uint32_t)regad;
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_DL_MDIO_ADDR, pkt);
    (void)rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_DL_MDIO_ADDR);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_DL_MDIO_WR_DATA, 0x80000000u | wrdata);
    for (int tries = 0; tries < 20; tries++) {
        if ((rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_DL_MDIO_WR_DATA) & 0x80000000u) == 0u) return;
        bcm2712_udelay(10);
    }
}

static void pcie2_munge_pll_54mhz(void) {
    static const uint8_t  regs[7] = { 0x16,   0x17,   0x18,   0x19,   0x1B,   0x1C,   0x1E   };
    static const uint16_t vals[7] = { 0x50B9, 0xBDA1, 0x0094, 0x97B4, 0x5030, 0x5030, 0x0007 };
    pcie2_mdio_write(0, 0x1F, 0x1600);
    for (int i = 0; i < 7; i++) pcie2_mdio_write(0, regs[i], vals[i]);
    bcm2712_udelay(150);
}

static uintptr_t pcie2_map_conf(uint32_t bus, uint32_t slot, uint32_t func) {
    if (bus == 0u) return (slot == 0u && func == 0u) ? BCM2712_BCM2712_PCIE2_VA : 0u;
    uint32_t idx = (bus << 20) | ((slot & 0x1Fu) << 15) | ((func & 0x7u) << 12);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_EXT_CFG_INDEX, idx);
    dmb();
    return BCM2712_BCM2712_PCIE2_VA + PCIE_EXT_CFG_DATA;
}

static bool pcie2_link_is_up(void) {
    return ((rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_PCIE_STATUS) & 0x30u) == 0x30u);
}

void bcm2712_rp1_fan_set_percent(uint32_t duty_pct) {
    if (duty_pct > 100u) duty_pct = 100u;

    /* 1. Enable RP1 CLK_PWM1 from 50 MHz XOSC (AUXSRC = 2, DIV_INT = 1) */
    wr32le(BCM2712_RP1_CLOCKS_VA + 0x088u, 1u);
    wr32le(BCM2712_RP1_CLOCKS_VA + 0x08Cu, 0u);
    wr32le(BCM2712_RP1_CLOCKS_VA + 0x084u, (1u << 11) | (2u << 5));

    /* 2. Route RP1 GPIO45 (Bank 2, pin 11) -> ALT0 (pwm1 ch3) & GPIO29 -> FAN_TACH */
    wr32le(BCM2712_RP1_PADS_BANK0_VA + 0x8004u + 11u * 4u, 0x00000054u);
    wr32le(BCM2712_RP1_IO_BANK0_VA   + 0x8000u + 11u * 8u + 4u, 0x00u);
    wr32le(BCM2712_RP1_PADS_BANK0_VA + 0x4004u +  1u * 4u, 0x00000048u);

    /* 3. Program RP1_PWM1 Channel 3 @ 24.06 kHz (range = 2078, 50% -> duty = 1039, inverted) */
    const uint32_t range = 2078u;
    const uint32_t duty  = (range * duty_pct + 50u) / 100u;
    wr32le(BCM2712_RP1_PWM1_VA + 0x44u, (1u << 8) | (1u << 3) | 1u);
    wr32le(BCM2712_RP1_PWM1_VA + 0x48u, range);
    wr32le(BCM2712_RP1_PWM1_VA + 0x50u, duty);
    uint32_t gctrl = rd32le(BCM2712_RP1_PWM1_VA + 0x00u);
    wr32le(BCM2712_RP1_PWM1_VA + 0x00u, gctrl | (1u << 3) | (1u << 31));
    dmb();
}

static void bcm2712_rp1_msix_init(void) {
    /* Configure BCM2712 MIP0 (0x10_0013_0000 -> GIC SPI 128..191 = GIC IRQ 160..223) */
    uintptr_t mip0 = BCM2712_PA_TO_KVA(BCM2712_BCM2712_MIP0_PHYS);
    wr32le(mip0 + 0x40u, 0x00000000u); /* MIP_INT_MASKL_HOST: unmask 0..31 */
    wr32le(mip0 + 0x50u, 0x00000000u); /* MIP_INT_MASKH_HOST: unmask 32..63 */
    wr32le(mip0 + 0x60u, 0xFFFFFFFFu); /* MIP_INT_MASKL_VPU: mask 0..31 */
    wr32le(mip0 + 0x70u, 0xFFFFFFFFu); /* MIP_INT_MASKH_VPU: mask 32..63 */
    wr32le(mip0 + 0x20u, 0xFFFFFFFFu); /* MIP_INT_CFGL_HOST: edge-triggered */
    wr32le(mip0 + 0x30u, 0xFFFFFFFFu); /* MIP_INT_CFGH_HOST: edge-triggered */

    /* Program RP1 MSI-X Table (BAR0 @ 0x1F_0041_0000) for all 64 vectors -> MIP0 (0xFF_FFFF_F000) */
    for (uint32_t vec = 0; vec < 64u; vec++) {
        uintptr_t entry = BCM2712_RP1_BAR0_VA + (uint64_t)vec * 16ULL;
        wr32le(entry + 0x00u, 0xFFFFF000u); /* MsgAddrLo -> RC_BAR1 -> MIP0 */
        wr32le(entry + 0x04u, 0x000000FFu); /* MsgAddrHi */
        wr32le(entry + 0x08u, vec);         /* MsgData = vector -> GIC IRQ 160+vec */
        wr32le(entry + 0x0Cu, 0x00000000u); /* VectorCtrl = unmasked */
    }

    /* Enable MSI-X in RP1 PCIe Endpoint Config Space (Capability ID 0x11) */
    uintptr_t ep_cfg = pcie2_map_conf(1, 0, 0);
    uint8_t cap = rd8(ep_cfg + 0x34u);
    for (int hops = 0; hops < 32 && cap >= 0x40u; hops++) {
        uint8_t cap_id = rd8(ep_cfg + cap);
        if (cap_id == 0x11u) {
            uint16_t flags = rd16le(ep_cfg + cap + 2u);
            flags = (uint16_t)((flags & ~(1u << 14)) | (1u << 15)); /* Enable, !FunctionMask */
            wr16le(ep_cfg + cap + 2u, flags);
            break;
        }
        cap = rd8(ep_cfg + cap + 1u);
    }

    /* Enable RP1 APBS MSIX_CFG with IACK_EN for level-triggered ETH (6), xHCI0 (31), xHCI1 (36) */
    uintptr_t apbs = BCM2712_RP1_BAR1_VA + 0x108000ULL;
    wr32le(apbs + 0x08u + 4u * 6u,  0x09u); /* ETH:   ENABLE | IACK_EN */
    wr32le(apbs + 0x08u + 4u * 31u, 0x09u); /* xHCI0: ENABLE | IACK_EN */
    wr32le(apbs + 0x08u + 4u * 36u, 0x09u); /* xHCI1: ENABLE | IACK_EN */
    dsb();
}

int bcm2712_pcie2_rp1_init(void) {
    if (pcie2_link_is_up() && (rd16le(BCM2712_BCM2712_PCIE2_VA + PCI_COMMAND) & PCI_COMMAND_MEMORY)) {
        uint32_t cid = rd32le(BCM2712_RP1_SYSINFO_VA);
        if (cid == BCM2712_RP1_C0_CHIP_ID) {
            bcm2712_rp1_msix_init();
            bcm2712_rp1_fan_set_percent(50u);
            kprintf("[PCIe2] Warm link UP (RP1 CHIP_ID=0x%08x, MIP0 MSI-X ready, Fan=50%%)\n", cid);
            return 0;
        }
    }

    /* Cold-boot BCM2712 PCIe2 -> RP1 without ever asserting PERST# (preserves RP1 SRAM firmware!) */
    bcm2712_reset_line(44u, false);
    if (bcm2712_rescal_deassert() != 0) {
        kprintf("[PCIe2] ERROR: RESCAL timeout!\n");
        return -1;
    }
    bcm2712_reset_line(44u, true);
    bcm2712_udelay(150);
    bcm2712_reset_line(44u, false);

    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_HARD_DEBUG, PCIE_HARD_DEBUG_SERDES_IDDQ, 27, 0);
    (void)rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_HARD_DEBUG);
    bcm2712_udelay(200);

    pcie2_munge_pll_54mhz();
    uint32_t phy15 = rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_PL_PHY_CTL_15);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_PL_PHY_CTL_15, (phy15 & ~0xFFu) | 0x12u);

    uint32_t misc = rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_MISC_CTRL);
    misc |= (1u << 12) | (1u << 13) | (1u << 10) | (1u << 7);
    misc  = (misc & ~0x00300000u) | (2u << 20);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_MISC_CTRL, misc);

    /* QoS / AXI chicken bits */
    uint32_t r = rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_AXI_INTF_CTRL);
    r = (r & ~(1u << 7)) | (1u << 13) | (1u << 12) | (1u << 11);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_AXI_INTF_CTRL, r);
    r = rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_AXI_INTF_CTRL);
    if ((r & (1u << 12)) == 0u) {
        wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_AXI_INTF_CTRL, (r & ~0x3Fu) | 15u);
    }
    r = rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CTRL_1);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CTRL_1, r & ~(1u << 5));
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CTRL_1, r |  (1u << 5));
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_VDM_PRIORITY_TO_QOS_MAP_LO, 0xBBAA9888u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_VDM_PRIORITY_TO_QOS_MAP_HI, 0xBBAA9888u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_TL_VDM_CTL1, 0u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_TL_VDM_CTL0,
           rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_TL_VDM_CTL0) | 0x70000u);

    /* Inbound DMA RC_BAR2: PCIe 0x10_0000_0000 -> CPU DRAM 0x00_0000_0000 (64 GB) */
    const uint64_t rc_bar2_offset = 0x1000000000ULL;
    const uint32_t size_enc_64gb  = 21u;
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_RC_BAR2_CONFIG_LO, (uint32_t)rc_bar2_offset | size_enc_64gb);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_RC_BAR2_CONFIG_HI, (uint32_t)(rc_bar2_offset >> 32));
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_UBUS_BAR2_CONFIG_REMAP,    0x00000001u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_UBUS_BAR2_CONFIG_REMAP_HI, 0x00000000u);
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_MISC_CTRL, 0xF8000000u, 27, size_enc_64gb);

    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_UBUS_CTRL,
           rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_UBUS_CTRL) | (1u << 13) | (1u << 19));
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_AXI_READ_ERROR_DATA, 0xFFFFFFFFu);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_UBUS_TIMEOUT, 0x0B2D0000u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_RC_CONFIG_RETRY_TIMEOUT, 0x0ABA0000u);

    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_RC_BAR3_CONFIG_LO, 0x1Fu, 0, 0u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_RC_BAR1_CONFIG_LO, 0xFFFFF000u | 0x1Cu);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_RC_BAR1_CONFIG_HI, 0x000000FFu);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_UBUS_BAR1_CONFIG_REMAP, (uint32_t)BCM2712_BCM2712_MIP0_PHYS | 1u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_UBUS_BAR1_CONFIG_REMAP_HI, (uint32_t)(BCM2712_BCM2712_MIP0_PHYS >> 32));

    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_CFG_PRIV1_LINK_CAP, 0xC00u, 10, 3u);
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_CFG_PRIV1_LINK_CAP, 0x00Fu, 0,  2u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_CAP_REGS + PCI_EXP_LNKCAP,
           (rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_CAP_REGS + PCI_EXP_LNKCAP) & ~0xFu) | 2u);
    wr16le(BCM2712_BCM2712_PCIE2_VA + PCIE_CAP_REGS + PCI_EXP_LNKCTL2,
           (rd16le(BCM2712_BCM2712_PCIE2_VA + PCIE_CAP_REGS + PCI_EXP_LNKCTL2) & ~0xFu) | 2u);
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_CFG_PRIV1_ID_VAL3, 0xFFFFFFu, 0, 0x060400u);

    /* Outbound Win 0: CPU 0x1F_0000_0000 -> PCIe 0x00_0000_0000 (4 GB) */
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CPU_2_PCIE_MEM_WIN0_LO, 0u);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CPU_2_PCIE_MEM_WIN0_HI, 0u);
    uint64_t base_mb  = BCM2712_RP1_WIN_CPU_PHYS >> 20;
    uint64_t limit_mb = (BCM2712_RP1_WIN_CPU_PHYS + 0xFFFFFFFCULL - 1ULL) >> 20;
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CPU_2_PCIE_MEM_WIN0_BASE_LIMIT, 0x0000FFF0u, 4,  (uint32_t)base_mb);
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CPU_2_PCIE_MEM_WIN0_BASE_LIMIT, 0xFFF00000u, 20, (uint32_t)limit_mb);
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CPU_2_PCIE_MEM_WIN0_BASE_HI,    0x000000FFu, 0,  (uint32_t)(base_mb >> 12));
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_CPU_2_PCIE_MEM_WIN0_LIMIT_HI,   0x000000FFu, 0,  (uint32_t)(limit_mb >> 12));
    wr_fld_le(BCM2712_BCM2712_PCIE2_VA + PCIE_RC_CFG_VENDOR_REG1, 0xCu, 2, 0u);

    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_HARD_DEBUG,
           rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_HARD_DEBUG) & ~PCIE_HARD_DEBUG_CLKREQ_MASK);
    wr32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_PCIE_CTRL,
           (rd32le(BCM2712_BCM2712_PCIE2_VA + PCIE_MISC_PCIE_CTRL) & ~0x1u) | 0x4u);

    bcm2712_udelay(100000);
    for (int ms = 0; ms < 250 && !pcie2_link_is_up(); ms += 5) {
        bcm2712_udelay(5000);
    }
    if (!pcie2_link_is_up()) {
        kprintf("[PCIe2] ERROR: Cold-boot link DOWN!\n");
        return -2;
    }

    uintptr_t rc_cfg = pcie2_map_conf(0, 0, 0);
    wr8(rc_cfg + PCI_CACHE_LINE_SIZE, 16);
    wr8(rc_cfg + PCI_SECONDARY_BUS,   1);
    wr8(rc_cfg + PCI_SUBORDINATE_BUS, 1);
    wr16le(rc_cfg + PCI_MEMORY_BASE,  0x0000u);
    wr16le(rc_cfg + PCI_MEMORY_LIMIT, 0x00F0u);
    wr8(rc_cfg + PCI_BRIDGE_CONTROL,  PCI_BRIDGE_CTL_PARITY);
    wr8(rc_cfg + PCIE_CAP_REGS + PCI_EXP_RTCTL, PCI_EXP_RTCTL_CRSSVE);
    wr16le(rc_cfg + PCI_COMMAND,
           PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER | PCI_COMMAND_PARITY | PCI_COMMAND_SERR);
    dmb();

    uintptr_t ep_cfg = pcie2_map_conf(1, 0, 0);
    wr8(ep_cfg + PCI_CACHE_LINE_SIZE, 16);
    wr32le(ep_cfg + PCI_BASE_ADDRESS_0, 0x00410000u);
    wr32le(ep_cfg + PCI_BASE_ADDRESS_1, 0x00000000u);
    wr32le(ep_cfg + PCI_BASE_ADDRESS_2, 0x00400000u);
    if (rd8(ep_cfg + PCI_INTERRUPT_PIN) != 1u) wr8(ep_cfg + PCI_INTERRUPT_PIN, 1u);
    wr16le(ep_cfg + PCI_COMMAND,
           PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER | PCI_COMMAND_PARITY | PCI_COMMAND_SERR);
    dsb();

    uint32_t chip_id = rd32le(BCM2712_RP1_SYSINFO_VA);
    if (chip_id != BCM2712_RP1_C0_CHIP_ID) {
        kprintf("[PCIe2] ERROR: Unexpected RP1 CHIP_ID=0x%08x\n", chip_id);
        return -3;
    }

    bcm2712_rp1_msix_init();

    bcm2712_rp1_fan_set_percent(50u);
    kprintf("[PCIe2] Cold-boot Link UP: RP1 CHIP_ID=0x%08x, MIP0 MSI-X ready (ETH=166 xHCI0=191 xHCI1=196), Fan=50%%\n", chip_id);
    return 0;
}

/* =========================================================================
 * 4. Big-Endian-Safe RP1 Cortex-M3 Firmware Mailbox (`PROC_PIO0`)
 * ========================================================================= */
#define SYSCFG_PROC_EVENTS_SET_VA       (BCM2712_RP1_SYSCFG_VA + 0x2008ULL)
#define SYSCFG_HOST_EVENTS_VA           (BCM2712_RP1_SYSCFG_VA + 0x000CULL)
#define SYSCFG_HOST_EVENTS_CLR_VA       (BCM2712_RP1_SYSCFG_VA + 0x300CULL)
#define SYSCFG_HOST_EVENT_IRQ_EN_SET_VA (BCM2712_RP1_SYSCFG_VA + 0x2010ULL)

enum {
    PIO_OP_ADD_PROGRAM      = 1,
    PIO_OP_CLEAR_INSTR_MEM  = 3,
    PIO_OP_SM_CLAIM         = 4,
    PIO_OP_SM_INIT          = 7,
    PIO_OP_SM_CLEAR_FIFOS   = 10,
    PIO_OP_SM_SET_PINS      = 12,
    PIO_OP_SM_SET_PINDIRS   = 13,
    PIO_OP_SM_SET_ENABLED   = 14,
    PIO_OP_SM_SET_DMACTRL   = 20,
    PIO_OP_GPIO_INIT        = 21,
    PIO_OP_GPIO_SET_FN      = 22,
};

static uint16_t g_pio_op_base  = 0;
static uint16_t g_pio_op_count = 0;

/* Note: `data` bytes are already formatted in Little-Endian byte order by callers! */
static int rp1_fw_mbox_raw(uint16_t op, const void *data, uint32_t data_len,
                           void *resp, uint32_t resp_space) {
    if (data_len + 4u > 256u) return -1;

    wr32le(SYSCFG_HOST_EVENT_IRQ_EN_SET_VA, 1u);
    wr32le(SYSCFG_HOST_EVENTS_CLR_VA, 1u);
    dsb();

    uint8_t tmp_in[252];
    uint32_t padded = (data_len + 3u) & ~3u;
    for (uint32_t i = 0; i < padded; i++) tmp_in[i] = 0;
    if (data && data_len > 0u) memcpy(tmp_in, data, data_len);

    /* Byte-invariant 32-bit copy preserves exact byte stream into RP1 SRAM */
    const uint32_t *src32 = (const uint32_t *)tmp_in;
    volatile uint32_t *mb = (volatile uint32_t *)BCM2712_RP1_FW_MBOX_VA;
    uint32_t nwords = padded >> 2;
    for (uint32_t i = 0; i < nwords; i++) {
        mb[1u + i] = src32[i];
    }

    wr32le(BCM2712_RP1_FW_MBOX_VA, ((uint32_t)op << 16) | (data_len & 0xFFFFu));
    dsb();
    wr32le(SYSCFG_PROC_EVENTS_SET_VA, 1u);
    dsb();

    uint32_t waited_us = 0;
    while ((rd32le(SYSCFG_HOST_EVENTS_VA) & 1u) == 0u) {
        bcm2712_udelay(2);
        waited_us += 2u;
        if (waited_us > 100000u) return -110;
    }
    wr32le(SYSCFG_HOST_EVENTS_CLR_VA, 1u);
    dsb();

    uint32_t rc = rd32le(BCM2712_RP1_FW_MBOX_VA);
    if (rc & 0x80000000u) return (int)(int32_t)rc;

    uint32_t copy_len = (rc < resp_space) ? rc : resp_space;
    if (resp && copy_len > 0u) {
        uint32_t out_words[64];
        uint32_t nw = (copy_len + 3u) >> 2;
        for (uint32_t i = 0; i < nw; i++) {
            out_words[i] = mb[1u + i];
        }
        memcpy(resp, out_words, copy_len);
    }
    return (int)copy_len;
}

static int rp1_pio_fw_call(uint16_t pio_op, const void *args_le, uint32_t args_len) {
    if (!g_pio_op_base || pio_op >= g_pio_op_count) return -95;
    uint32_t rc_le = 0;
    int ret = rp1_fw_mbox_raw(g_pio_op_base + pio_op, args_le, args_len, &rc_le, sizeof(rc_le));
    if (ret == 4) return (int)(int32_t)LE32(rc_le);
    return ret;
}

int bcm2712_rp1_pio_fw_init(void) {
    uint32_t ver_le[5] = {0};
    int ret = rp1_fw_mbox_raw(0x0001u, NULL, 0, ver_le, sizeof(ver_le));
    if (ret != (int)sizeof(ver_le)) {
        g_rp1_pio_fw_failed = 1;
        kprintf("[RP1-FW] ERROR: GET_FIRMWARE_VERSION returned %d (Pi 5/CM5 pieeprom too old? Update bootloader EEPROM >= 2025-01!)\n", ret);
        return -1;
    }

    uint32_t fourcc_le = LE32(0x50494F20u); /* "PIO " in LE */
    struct { uint32_t op_base_le; uint32_t op_count_le; } feat = {0, 0};
    ret = rp1_fw_mbox_raw(0x0002u, &fourcc_le, sizeof(fourcc_le), &feat, sizeof(feat));
    uint32_t op_base  = LE32(feat.op_base_le);
    uint32_t op_count = LE32(feat.op_count_le);
    if (ret < (int)sizeof(feat) || op_base == 0u) {
        g_rp1_pio_fw_failed = 1;
        kprintf("[RP1-FW] ERROR: GET_FEATURE('PIO ') returned %d (base=%u) - update Pi 5/CM5 pieeprom >= 2025-01!\n", ret, op_base);
        return -2;
    }
    g_pio_op_base  = (uint16_t)op_base;
    g_pio_op_count = (uint16_t)op_count;
    kprintf("[RP1-FW] PIO0 ready (op_base=%u, op_count=%u)\n", op_base, op_count);
    return 0;
}

int bcm2712_rp1_pio_clear_instr_mem(void) {
    return rp1_pio_fw_call(PIO_OP_CLEAR_INSTR_MEM, NULL, 0);
}

int bcm2712_rp1_pio_add_program(const uint16_t *instrs, uint16_t num_instrs, uint16_t origin) {
    struct {
        uint16_t num_instrs_le;
        uint16_t origin_le;
        uint16_t instrs_le[32];
    } args;
    memset(&args, 0, sizeof(args));
    args.num_instrs_le = LE16(num_instrs);
    args.origin_le     = LE16(origin);
    for (uint16_t i = 0; i < num_instrs && i < 32u; i++) {
        args.instrs_le[i] = LE16(instrs[i]);
    }
    return rp1_pio_fw_call(PIO_OP_ADD_PROGRAM, &args, sizeof(args));
}

int bcm2712_rp1_pio_sm_claim(uint16_t mask) {
    struct { uint16_t mask_le; } args = { LE16(mask) };
    return rp1_pio_fw_call(PIO_OP_SM_CLAIM, &args, sizeof(args));
}

int bcm2712_rp1_pio_sm_init(uint16_t sm, uint16_t initial_pc, const bcm2712_pio_sm_cfg_t *cfg) {
    struct {
        uint16_t sm_le;
        uint16_t initial_pc_le;
        uint32_t clkdiv_le;
        uint32_t execctrl_le;
        uint32_t shiftctrl_le;
        uint32_t pinctrl_le;
    } args = {
        LE16(sm),
        LE16(initial_pc),
        LE32(cfg->clkdiv),
        LE32(cfg->execctrl),
        LE32(cfg->shiftctrl),
        LE32(cfg->pinctrl)
    };
    return rp1_pio_fw_call(PIO_OP_SM_INIT, &args, sizeof(args));
}

int bcm2712_rp1_pio_sm_set_pins(uint16_t sm, uint32_t values, uint32_t mask) {
    struct {
        uint16_t sm_le;
        uint16_t rsvd_le;
        uint32_t values_le;
        uint32_t mask_le;
    } args = { LE16(sm), 0, LE32(values), LE32(mask) };
    return rp1_pio_fw_call(PIO_OP_SM_SET_PINS, &args, sizeof(args));
}

int bcm2712_rp1_pio_sm_set_pindirs(uint16_t sm, uint32_t dirs, uint32_t mask) {
    struct {
        uint16_t sm_le;
        uint16_t rsvd_le;
        uint32_t dirs_le;
        uint32_t mask_le;
    } args = { LE16(sm), 0, LE32(dirs), LE32(mask) };
    return rp1_pio_fw_call(PIO_OP_SM_SET_PINDIRS, &args, sizeof(args));
}

int bcm2712_rp1_pio_sm_clear_fifos(uint16_t sm) {
    struct { uint16_t sm_le; } args = { LE16(sm) };
    return rp1_pio_fw_call(PIO_OP_SM_CLEAR_FIFOS, &args, sizeof(args));
}

int bcm2712_rp1_pio_sm_set_enabled(uint16_t mask, bool enable) {
    struct {
        uint16_t mask_le;
        uint8_t  enable;
        uint8_t  rsvd;
    } args = { LE16(mask), enable ? 1u : 0u, 0u };
    return rp1_pio_fw_call(PIO_OP_SM_SET_ENABLED, &args, sizeof(args));
}

int bcm2712_rp1_pio_sm_set_dmactrl(uint16_t sm, bool is_tx, uint32_t ctrl) {
    struct {
        uint16_t sm_le;
        uint8_t  is_tx;
        uint8_t  rsvd;
        uint32_t ctrl_le;
    } args = { LE16(sm), is_tx ? 1u : 0u, 0u, LE32(ctrl) };
    return rp1_pio_fw_call(PIO_OP_SM_SET_DMACTRL, &args, sizeof(args));
}

int bcm2712_rp1_pio_gpio_init(uint16_t gpio) {
    struct { uint16_t gpio_le; } g1 = { LE16(gpio) };
    struct { uint16_t gpio_le; uint16_t fn_le; } g2 = { LE16(gpio), LE16(7u) };
    (void)rp1_pio_fw_call(PIO_OP_GPIO_INIT, &g1, sizeof(g1));
    return rp1_pio_fw_call(PIO_OP_GPIO_SET_FN, &g2, sizeof(g2));
}

/* =========================================================================
 * 5. RP1 Synopsys DW-AXI-DMAC CH8 Autonomous Zero-MRd IPL[2:0] Mirror
 * ========================================================================= */
#define DMAC_CFG_OFF            0x010u
#define DMAC_CHEN_OFF           0x018u
#define DMAC_CH_BASE(ch)        ((uint32_t)(ch) * 0x100u)
#define CH_SAR_OFF              0x000u
#define CH_DAR_OFF              0x008u
#define CH_BLOCK_TS_OFF         0x010u
#define CH_CTL_L_OFF            0x018u
#define CH_CTL_H_OFF            0x01Cu
#define CH_CFG_L_OFF            0x020u
#define CH_CFG_H_OFF            0x024u
#define CH_LLP_OFF              0x028u
#define CH_INTSTATUS_ENA_OFF    0x080u
#define CH_INTSIGNAL_ENA_OFF    0x090u
#define CH_INTCLEAR_OFF         0x098u

static inline void dmac_wr64_le(uint32_t off, uint64_t val) {
    wr32le(BCM2712_RP1_DMAC_VA + off,      (uint32_t)val);
    wr32le(BCM2712_RP1_DMAC_VA + off + 4u, (uint32_t)(val >> 32));
}

void bcm2712_dmac_stop_ch(uint32_t ch) {
    uint32_t bit = ch - 1u;
    uint32_t cb  = DMAC_CH_BASE(ch);
    dmac_wr64_le(DMAC_CHEN_OFF, (1ULL << (bit + 16u)) | (1ULL << (bit + 24u)));
    bcm2712_udelay(5);
    dmac_wr64_le(DMAC_CHEN_OFF, (0ULL << bit) | (1ULL << (bit + 8u)));
    bcm2712_udelay(5);
    dmac_wr64_le(DMAC_CHEN_OFF, (0ULL << (bit + 16u)) | (1ULL << (bit + 24u)));
    dmac_wr64_le(cb + CH_INTSIGNAL_ENA_OFF, 0ULL);
    dmac_wr64_le(cb + CH_INTCLEAR_OFF, 0xFFFFFFFFULL);
}

void bcm2712_dmac_start_gpio_mirror(uint32_t ch, uint64_t dst_phys) {
    bcm2712_dmac_stop_ch(ch);

    uint32_t cb = DMAC_CH_BASE(ch);
    dmac_wr64_le(cb + CH_SAR_OFF, BCM2712_RP1_AXI_RIO0_SYNC_IN);
    dmac_wr64_le(cb + CH_DAR_OFF, BCM2712_RP1_AXI_HOST_DRAM_BASE + dst_phys);
    dmac_wr64_le(cb + CH_BLOCK_TS_OFF, 4095ULL);
    dmac_wr64_le(cb + CH_LLP_OFF, 0ULL);

    uint32_t ctl_l = (1u << 4) | (1u << 6) | (2u << 8) | (2u << 11);
    uint32_t ctl_h = (1u << 6) | (1u << 15);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CTL_L_OFF, ctl_l);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CTL_H_OFF, ctl_h);

    uint32_t cfg_l = (1u << 0) | (1u << 2);
    uint32_t cfg_h = (1u << 3) | (1u << 4);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CFG_L_OFF, cfg_l);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CFG_H_OFF, cfg_h);

    dmac_wr64_le(cb + CH_INTSTATUS_ENA_OFF, 0ULL);
    dmac_wr64_le(cb + CH_INTSIGNAL_ENA_OFF, 0ULL);

    uint32_t cfg = rd32le(BCM2712_RP1_DMAC_VA + DMAC_CFG_OFF);
    if ((cfg & 1u) == 0u) wr32le(BCM2712_RP1_DMAC_VA + DMAC_CFG_OFF, cfg | 1u);
    dmb();
    uint32_t bit = ch - 1u;
    wr32le(BCM2712_RP1_DMAC_VA + DMAC_CHEN_OFF,
           (1u << bit) | (1u << (bit + 8u)) | (1u << (bit + 24u)));
    dmb();
}

void bcm2712_dmac_start_pio_rx_ring(uint32_t ch, uint32_t sm_rx, uint64_t ring_phys, uint32_t ring_words) {
    bcm2712_dmac_stop_ch(ch);

    uint32_t cb   = DMAC_CH_BASE(ch);
    uint32_t dreq = BCM2712_RP1_DREQ_PIO_RX(sm_rx);

    dmac_wr64_le(cb + CH_SAR_OFF, BCM2712_RP1_AXI_PIO0_RXF(sm_rx));
    dmac_wr64_le(cb + CH_DAR_OFF, BCM2712_RP1_AXI_HOST_DRAM_BASE + ring_phys);
    dmac_wr64_le(cb + CH_BLOCK_TS_OFF, (uint64_t)(ring_words - 1u));
    dmac_wr64_le(cb + CH_LLP_OFF, 0ULL);

    /* Immediate 1-word flush: SINC=FIXED, DINC=INC, 32b->32b, MSIZE=1, ARLEN=0, AWLEN=0 */
    uint32_t ctl_l = (1u << 4) | (0u << 6) | (2u << 8) | (2u << 11) | (0u << 14) | (0u << 18);
    uint32_t ctl_h = (1u << 6) | (0u << 7) | (1u << 15) | (0u << 16);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CTL_L_OFF, ctl_l);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CTL_H_OFF, ctl_h);

    /* CH_CFG2: SRC_MULTBLK=RELOAD, DST_MULTBLK=RELOAD, SRC_PER=dreq, PER_TO_MEM_DMAC(2), HW SRC HS, PRIOR=7 */
    uint32_t cfg_l = (1u << 0) | (1u << 2) | ((dreq & 0x3Fu) << 4);
    uint32_t cfg_h = 2u | (0u << 3) | (1u << 4) | (7u << 20);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CFG_L_OFF, cfg_l);
    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_CFG_H_OFF, cfg_h);

    wr32le(BCM2712_RP1_DMAC_VA + cb + CH_INTCLEAR_OFF, 0xFFFFFFFFu);
    dmac_wr64_le(cb + CH_INTSTATUS_ENA_OFF, 0ULL);
    dmac_wr64_le(cb + CH_INTSIGNAL_ENA_OFF, 0ULL);

    uint32_t cfg = rd32le(BCM2712_RP1_DMAC_VA + DMAC_CFG_OFF);
    if ((cfg & 1u) == 0u) wr32le(BCM2712_RP1_DMAC_VA + DMAC_CFG_OFF, cfg | 1u);
    dmb();
    uint32_t bit = ch - 1u;
    wr32le(BCM2712_RP1_DMAC_VA + DMAC_CHEN_OFF,
           (1u << bit) | (1u << (bit + 8u)) | (1u << (bit + 24u)));
    dmb();
}

/* =========================================================================
 * 6. Emu68 Platform Hooks (`platform_init` & `platform_post_init`)
 * ========================================================================= */
extern void mmu_unmap(uintptr_t virt, uintptr_t length);

#include "c790_isolation_test.h"
#include "c790_dma_path_test.h"
#include "c790_boot_preflight.h"
#include "c790_boot_latch.h"
#include "c790_boot_frame.h"
#include "c790_boot_restart.h"
#include "c790_preview.h"
#include "c790_sequence.h"
#include "c790_native_snapshot.h"
#include "c790_live_preview.h"
extern void dt_rem_property(of_node_t *,of_property_t *);

/* Invoked only after PCIe2 initialization and before the RP1 PIO firmware
 * client, secondary cores and guest are started. Cold boot only. */
static uintptr_t c790_iso_ep;
static unsigned c790_iso_cap;

static uint32_t c790_iso_mmio_read(unsigned off)
{
    return rd32le(BCM2712_BCM2712_PCIE2_VA+off);
}
static void c790_iso_mmio_write(unsigned off,uint32_t v)
{
    wr32le(BCM2712_BCM2712_PCIE2_VA+off,v);
    dsb();
}
static uint16_t c790_iso_command(void)
{
    return rd16le(c790_iso_ep+PCI_COMMAND);
}
static void c790_iso_set_command(uint16_t command)
{
    wr16le(c790_iso_ep+PCI_COMMAND,command);
    dsb();
}
static int c790_iso_quiet(void)
{
    return pcie2_link_is_up() &&
           !(rd32le(BCM2712_RP1_DMAC_VA+DMAC_CHEN_OFF)&0xffu) &&
           !(rd16le(c790_iso_ep+c790_iso_cap+0x0au)&0x20u);
}
static void c790_iso_delay(unsigned us)
{
    bcm2712_udelay(us);
}
static bool c790_iso_marker(of_node_t *node,const char *name)
{
    of_property_t *p=dt_find_property(node,name);
    return p && p->op_value && p->op_length==4 &&
           *(const uint32_t *)p->op_value==1u;
}
/* U5E uses the existing 1 GiB uncached bootstrap alias, not guest
 * memory or the cached direct map. Offsets are confined to two reserved pages. */
static struct c790_path_report c790_path_report;
static struct c790_path_prearm_report c790_prearm;
static bool c790_negative_requested, c790_frame_requested;
static bool c790_restart_requested,c790_restart_capture_requested;
static bool c790_restart_pair_requested;
static struct c790_restart_pair_report c790_restart_pair;
static struct c790_restart_capture_report c790_restart_frame;
static struct c790_restart_report c790_restart;
static struct c790_frame_report c790_frame_report;
static bool c790_preview_ready;
/* Only this opt-in boot experiment may initialize the existing splash
 * early. Never allocate or modeset while the PCIe aperture is narrowed. */
static bool c790_early_logo;
static bool c790_pipeline,c790_endurance,c790_fullres,c790_sweep_requested,c790_native_early;
static struct c790_rearm_sweep c790_sweep;
static uint32_t c790_pipeline_hash[2];
static uint8_t *c790_live_data;
static struct c790_live_report c790_live;
static struct c790_preview_report c790_live_last;
static uint64_t c790_live_copy_start;
static uint32_t c790_live_pending_hash;
static bool c790_fb_verified(void)
{
    uint64_t end=(uint64_t)c790_fb_pa+c790_fb_bytes;
    return framebuffer && framebuffer==c790_fb_va && pitch==c790_fb_pitch &&
           fb_width==c790_fb_w && fb_height==c790_fb_h && c790_fb_bytes &&
           fb_width>=320u && fb_width<=1920u && fb_height>=240u && fb_height<=1080u &&
           pitch>=2u*fb_width && pitch<=8192u && !(pitch&1u) &&
           (uint64_t)pitch*fb_height<=c790_fb_bytes &&
           c790_fb_pa>=0x01000000u && end<=0x40000000ULL &&
           (end<=0x3b000000u || c790_fb_pa>=0x3c000000u);
}
static int c790_live_snapshot(unsigned slot,const struct c790_frame_report *f)
{
    if(!c790_live_data || !c790_fb_verified() ||
       c790_live.attempted>=c790_run_target(c790_endurance?7u:6u) ||
       (slot!=C790_CAP_OFF && slot!=C790_FRAME_SLOT2_OFF)) return 0;
    ++c790_live.attempted;
    c790_live.result=C790_LIVE_CAPTURE;
    uint64_t start=bcm2712_cntpct();
    const volatile uint8_t *src=(const volatile uint8_t *)(uintptr_t)
        BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+slot);
    uint32_t hash;
    if(!c790_snapshot_copy(src,f,c790_live_data,&hash,c790_fullres)) return 0;
    uint64_t copied=bcm2712_cntpct();
    c790_live.width=c790_fullres?f->width:f->width/2u;
    c790_live.height=c790_fullres?f->height:(f->height+1u)/2u;
    c790_live_pending_hash=hash;
    if(c790_pipeline) c790_pipeline_hash[slot==C790_FRAME_SLOT2_OFF]=hash;
    c790_live_copy_start=start;
    uint32_t copy=c790_run_us(copied-start,bcm2712_cntfrq());
    if(!copy) return 0;
    if(copy>c790_live.max_copy_us) c790_live.max_copy_us=copy;
    return 1;
}
static int c790_live_present(void)
{
    if(!c790_live_data || !c790_fb_verified() ||
       c790_live.attempted!=c790_live.shown+1u) return 0;
    uint64_t start=bcm2712_cntpct();
    uint32_t hash=c790_live_pending_hash;
    struct c790_preview_report p={.version=1,.width=fb_width,
        .height=fb_height,.pitch=pitch,.bytes=c790_fb_bytes};
    c790_live.result=C790_LIVE_DRAW;
    if(!c790_live_draw(c790_live_data,c790_live.width,c790_live.height,hash,
                        (volatile uint8_t *)framebuffer,&p)) return 0;
    dsb();
    uint64_t drawn=bcm2712_cntpct();
    if(!c790_live.shown || hash!=c790_live.last_source) ++c790_live.transitions;
    c790_live.last_source=hash;c790_live.last_dest=p.dst_hash;
    ++c790_live.shown;
    c790_live_last=p;
    uint32_t freq=bcm2712_cntfrq();
    uint32_t draw=c790_run_us(drawn-start,freq);
    uint32_t total=c790_run_us(drawn-c790_live_copy_start,freq);
    if(!draw || !total) return 0;
    if(draw>c790_live.max_draw_us) c790_live.max_draw_us=draw;
    if(total>c790_live.max_total_us) c790_live.max_total_us=total;
    return 1;
}
static uint8_t *c790_sequence_data;
static uint32_t c790_sequence_hashes[C790_SEQ_COUNT];
static struct c790_sequence_report c790_sequence;
static int c790_sequence_snapshot(unsigned slot,const struct c790_frame_report *f)
{
    unsigned n=c790_sequence.captured;
    if(!c790_sequence_data || n>=C790_SEQ_COUNT ||
       (slot!=C790_CAP_OFF && slot!=C790_FRAME_SLOT2_OFF)) return 0;
    c790_sequence.result=C790_SEQ_CAPTURE;
    uint64_t start=bcm2712_cntpct();
    const volatile uint8_t *src=(const volatile uint8_t *)(uintptr_t)
        BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+slot);
    if(!c790_sequence_copy(src,f,c790_sequence_data+n*C790_SEQ_CAP,
                           &c790_sequence_hashes[n])) return 0;
    c790_sequence.width=f->width/2u;
    c790_sequence.height=(f->height+1u)/2u;
    if(!n) c790_sequence.first_hash=c790_sequence_hashes[n];
    if(!n || c790_sequence_hashes[n]!=c790_sequence_hashes[n-1])
        ++c790_sequence.distinct;
    c790_sequence.last_hash=c790_sequence_hashes[n];
    ++c790_sequence.captured;
    uint32_t us=c790_run_us(bcm2712_cntpct()-start,bcm2712_cntfrq());
    if(us>c790_sequence.max_copy_us) c790_sequence.max_copy_us=us;
    return 1;
}
static uint64_t c790_frame_ticks(void) { return bcm2712_cntpct(); }
static uint32_t c790_frame_frequency(void) { return bcm2712_cntfrq(); }
static uint32_t c790_frame_read(unsigned off)
{
    return rd32le(BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+off));
}
static void c790_frame_write(unsigned off,uint32_t v)
{
    wr32le(BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+off),v);
}
static struct c790_path_report c790_negative_report;
static struct c790_path_prearm_report c790_negative_prearm;
static uint32_t c790_path_read(unsigned off)
{
    return rd32le(BCM2712_RP1_DMAC_VA+off);
}
static void c790_path_write(unsigned off,uint32_t v)
{
    wr32le(BCM2712_RP1_DMAC_VA+off,v);
    dsb();
}
static uint32_t c790_path_mem_read(unsigned off)
{
    return rd32le(BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+C790_PATH_PAGE+off));
}
static void c790_path_mem_write(unsigned off,uint32_t v)
{
    wr32le(BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+C790_PATH_PAGE+off),v);
}
static void c790_path_barrier(void) { dsb(); }
static bool c790_boot_requested;
static bool c790_boot_dt_ok;
static struct c790_boot_report c790_boot_report;
static uint32_t c790_boot_read(uint32_t addr)
{
    return rd32le(BCM2712_RP1_BAR1_VA+(addr-0xf3000000u));
}
static void c790_boot_write(uint32_t addr,uint32_t value)
{
    wr32le(BCM2712_RP1_BAR1_VA+(addr-0xf3000000u),value);
    dsb();
}
/* Match the same reg cells and disabled CSI/DSI ownership gates as
 * the previously hardware-tested guest diagnostics. */
static bool c790_boot_symbol(of_node_t *symbols,const char *name,
                             const uint32_t *cells,unsigned n,bool disabled)
{
    of_property_t *p=symbols?dt_find_property(symbols,name):0;
    if(!p || !p->op_value || p->op_length<2 || p->op_length>256)
        return false;
    const char *path=p->op_value;
    if(path[0]!='/' || path[p->op_length-1]) return false;
    for(unsigned i=0;i+1<p->op_length;++i) if(!path[i]) return false;
    of_node_t *node=dt_find_node(path);
    p=node?dt_find_property(node,"reg"):0;
    if(!p || !p->op_value || p->op_length!=n*4u) return false;
    const uint32_t *v=p->op_value;
    for(unsigned i=0;i<n;++i) if(v[i]!=cells[i]) return false;
    if(!disabled) return true;
    p=dt_find_property(node,"status");
    if(!p || !p->op_value || p->op_length!=9) return false;
    const char *status=p->op_value;
    const char expected[]="disabled";
    for(unsigned i=0;i<9;++i) if(status[i]!=expected[i]) return false;
    return true;
}
static bool c790_boot_dt_validate(void)
{
    of_node_t *s=dt_find_node("/__symbols__");
    const uint32_t gpio[]={0xc0,0x400d0000u,0,0xc000u,
        0xc0,0x400e0000u,0,0xc000u,0xc0,0x400f0000u,0,0xc000u};
    const uint32_t i2c[]={0xc0,0x40088000u,0,0x1000u};
    const uint32_t clk[]={0xc0,0x40018000u,0,0x10038u};
    const uint32_t csi[]={0xc0,0x40110000u,0,0x100u,
        0xc0,0x40114000u,0,0x100u,0xc0,0x40120000u,0,0x100u,
        0xc0,0x40124000u,0,0x1000u};
    const uint32_t dsi[]={0xc0,0x40118000u,0,0x1000u,
        0xc0,0x4011c000u,0,0x1000u,0xc0,0x40120000u,0,0x1000u};
    return c790_boot_symbol(s,"rp1_gpio",gpio,12,false) &&
        c790_boot_symbol(s,"i2c_csi_dsi0",i2c,4,false) &&
        c790_boot_symbol(s,"rp1_clocks",clk,4,false) &&
        c790_boot_symbol(s,"rp1_csi0",csi,16,true) &&
        c790_boot_symbol(s,"rp1_dsi0",dsi,12,true);
}
static bool c790_latch_requested, c790_latch_i2c_fatal;
static struct c790_latch_report c790_latch_report;
static int c790_latch_transfer(uint16_t reg,const uint8_t *out,unsigned outlen,
                              uint8_t *in,unsigned inlen)
{
    if(c790_latch_i2c_fatal) return 0;
    const struct c790_io io={c790_boot_read,c790_boot_write};
    struct c790_report r=c790_transfer(&io,reg,out,outlen,in,inlen);
    if(r.touched && !r.restored) c790_latch_i2c_fatal=true;
    return r.result==C790_OK && r.restored;
}
static int c790_latch_read(uint16_t reg,uint8_t *buf,unsigned n)
{
    return c790_latch_transfer(reg,0,0,buf,n);
}
static int c790_latch_write(uint16_t reg,const uint8_t *buf,unsigned n)
{
    return c790_latch_transfer(reg,buf,n,0,0);
}
static int c790_latch_value(uint16_t reg,unsigned n,uint32_t *value)
{
    uint8_t buf[4];
    if(!n || n>4 || !c790_latch_read(reg,buf,n)) return 0;
    *value=0;
    for(unsigned i=0;i<n;++i) *value|=(uint32_t)buf[i]<<(8*i);
    return 1;
}
static int c790_latch_set(uint16_t reg,unsigned n,uint32_t value)
{
    uint8_t buf[4];
    if(!n || n>4) return 0;
    for(unsigned i=0;i<n;++i) buf[i]=(uint8_t)(value>>(8*i));
    return c790_latch_write(reg,buf,n);
}
static void c790_latch_delay(unsigned ticks)
{
    /* Existing diagnostic delays use full 50 Hz DOS ticks. */
    while(ticks--) bcm2712_udelay(20000u);
}
static bool c790_private_requested,c790_half_requested;
static struct c790_half_report c790_half;
static bool c790_full_requested,c790_long_requested;
static struct c790_full_report c790_full;
static unsigned c790_native_mode(void)
{
    return c790_long_requested?3u:c790_private_requested?2u:c790_native_early;
}
static uint8_t *c790_private_data;
static struct c790_private_report c790_private;
static int c790_private_copy(unsigned slot,const struct c790_frame_report *f)
{
    if(c790_half_requested || c790_full_requested) {
        if(!c790_fb_verified() || slot!=((f->run_completed&1u)?C790_CAP_OFF:C790_FRAME_SLOT2_OFF))
            return 0;
        const volatile uint8_t *pixels=(const volatile uint8_t *)(uintptr_t)
            BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+slot);
        struct c790_preview_report screen={.version=1,.width=fb_width,
            .height=fb_height,.pitch=pitch,.bytes=c790_fb_bytes};
        if(c790_full_requested)
            return c790_full_step(pixels,f,c790_private_data,&c790_private,
                (volatile uint8_t *)framebuffer,screen,c790_frame_ticks,
                c790_frame_frequency(),c790_path_barrier,&c790_full);
        return c790_half_step(pixels,f,c790_private_data,&c790_private,
            (volatile uint8_t *)framebuffer,screen,c790_frame_ticks,
            c790_frame_frequency(),c790_path_barrier,&c790_half);
    }
    const unsigned n=c790_private.count&1u;
    if(!c790_private_data || c790_private.count>=C790_NATIVE_MEDIUM_FRAMES ||
       f->run_completed!=c790_private.count+1 ||
       slot!=(n?C790_FRAME_SLOT2_OFF:C790_CAP_OFF)) return 0;
    const volatile uint8_t *src=(const volatile uint8_t *)(uintptr_t)
        BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+slot);
    uint64_t start=bcm2712_cntpct();
    if(!c790_snapshot_copy(src,f,c790_private_data+n*C790_FULL_CAP,
                           &c790_private.hash[n],1)) return 0;
    dsb();
    uint32_t us=c790_run_us(bcm2712_cntpct()-start,bcm2712_cntfrq());
    if(!us) return 0;
    if(us>c790_private.max_us) c790_private.max_us=us;
    ++c790_private.count;
    return 1;
}
static void c790_native_note(const char *phase,const struct c790_frame_report *r,
                             const struct c790_fs_reject *f)
{
    if(f) {
        kprintf("[C790] FS fault=%u poll=%u valid=%u\n",r->run_fault,f->poll,f->valid);
        kprintf("[C790] FS prev=%08x status=%08x\n",f->previous_debug,f->status);
        if(f->valid==2)
            kprintf("[C790] FS debug=%08x addr=%08x:%08x\n",f->debug,f->hi,f->lo);
    }
    kprintf("[C790] %s: attempted=%u completed=%u fault=%u\n",
            phase,r->run_attempt,r->run_completed,r->run_fault);
    kprintf("[C790] STATUS=%08x DEBUG=%08x ADDR=%08x:%08x\n",
            r->status,r->run_last_debug,r->run_last_hi,r->run_last_lo);
}
static int c790_path_inside(const struct c790_iso_ops *iso)
{
    const struct c790_path_ops o={c790_path_read,c790_path_write,
        c790_path_mem_read,c790_path_mem_write,c790_path_barrier};
    if(c790_native_early) kprintf("[C790] Native: positive DMA control\n");
    if(!c790_path_run(iso,&o,&c790_path_report,&c790_prearm)) return 0;
    if(c790_negative_requested && !c790_frame_requested) {
        if(c790_path_report.result!=C790_PATH_PASS) return 1;
        return c790_path_negative(iso,&o,&c790_negative_report,&c790_negative_prearm);
    }
    if(!c790_boot_requested || c790_path_report.result!=C790_PATH_PASS)
        return 1;
    if(!c790_boot_dt_ok) {
        c790_boot_report.result=C790_BOOT_DT;
        return 1;
    }
    const struct c790_io io={c790_boot_read,c790_boot_write};
    if(c790_native_early) kprintf("[C790] Native: bridge preflight\n");
    if(!c790_boot_preflight(iso,&io,&c790_boot_report)) return 0;
    if(c790_boot_report.result!=C790_BOOT_PASS ||
       (!c790_latch_requested && !c790_frame_requested)) return 1;
    if(c790_frame_requested) {
        if(c790_native_early) kprintf("[C790] Native: negative aperture control\n");
        if(!c790_path_negative(iso,&o,&c790_negative_report,&c790_negative_prearm))
            return 0;
        if(c790_negative_report.result!=C790_PATH_BLOCKED) return 1;
    }
    const struct c790_bridge_ops bridge={c790_latch_write,c790_latch_read,
                                          c790_latch_delay};
    const struct c790_phy_ops phy={c790_boot_read,c790_boot_write,c790_latch_value,
                                   c790_latch_set,c790_latch_delay};
    if(c790_frame_requested) {
        const struct c790_frame_mem m={c790_frame_read,c790_frame_write,c790_path_barrier,
            c790_frame_ticks,c790_frame_frequency,
            c790_private_requested?c790_private_copy:c790_live_data?c790_live_snapshot:
                (c790_sequence_data?c790_sequence_snapshot:0),
            (c790_private_requested || c790_live_data)?1u:5u,
            c790_live_data?c790_live_present:0,
            c790_live_data && c790_pipeline,
            c790_live_data && c790_endurance,
            c790_sweep_requested?&c790_sweep:0,
            c790_native_mode(),
            c790_native_early?c790_native_note:0};
        if(c790_native_early) kprintf("[C790] Native: bridge, PHY and four-frame burst\n");
        if(!c790_boot_frame(iso,&bridge,&phy,&m,&c790_frame_report) ||
           c790_latch_i2c_fatal) return 0;
        if(c790_restart_requested && c790_frame_export_ok(&c790_frame_report)) {
            uint32_t *backup=0;
            if(c790_restart_capture_requested) {
                backup=tlsf_malloc(tlsf,C790_FRAME_SLOT_LEN*(c790_restart_pair_requested?2u:1u));
                if(!backup) {
                    c790_restart_frame.result=C790_RC_ALLOC;
                    if(c790_restart_pair_requested) c790_restart_pair.result=C790_RP_ALLOC;
                }
            }
            int ok=c790_boot_restart_mode(iso,&phy,&m,&c790_frame_report,&c790_restart,
                c790_restart_capture_requested?&c790_restart_frame:0,backup,
                c790_restart_pair_requested?&c790_restart_pair:0);
            if(backup && ok) tlsf_free(tlsf,backup);
            return ok && !c790_latch_i2c_fatal;
        }
        return 1;
    }
    return c790_boot_latch(iso,&bridge,&phy,&c790_latch_report) &&
           !c790_latch_i2c_fatal;
}
static struct c790_path_layout_report c790_layout;
static uint32_t c790_path_snapshot(of_node_t *node,const char *name,
                                  uint32_t *cells,unsigned count)
{
    of_property_t *p=node?dt_find_property(node,name):0;
    if(!p || !p->op_value) return UINT32_MAX;
    unsigned n=p->op_length/4u;
    if(n>count) n=count;
    const uint32_t *v=p->op_value;
    for(unsigned i=0;i<n;++i) cells[i]=v[i];
    return p->op_length;
}
static bool c790_path_layout(of_node_t *node)
{
    c790_layout.mem_bytes=c790_path_snapshot(dt_find_node("/memory"),
        "reg",c790_layout.mem,8);
    c790_layout.vc_bytes=c790_path_snapshot(node,"vc4-mem",c790_layout.vc,2);
    c790_layout.cma_bytes=c790_path_snapshot(dt_find_node("/emu68/cma@0"),
        "reg",c790_layout.cma,2);
    c790_layout.ppc_property=!!dt_find_property(node,"enable-ppc");
    c790_layout.ppc_enabled=!!globals.ppc_enable;
    c790_layout.failures=c790_path_layout_failures(&c790_layout);
    return c790_layout.failures==0;
}
static void c790_iso_boot(void)
{
    c790_preview_ready=false;
    of_node_t *node=dt_find_node("/emu68");
    if(!node || !c790_iso_marker(node,"c790-isolation-test")) return;
    const bool path=c790_iso_marker(node,"c790-dma-path-test");
    const bool live=c790_iso_marker(node,"c790-boot-live");
    c790_long_requested=c790_iso_marker(node,"c790-boot-native-long");
    c790_full_requested=c790_iso_marker(node,"c790-boot-native-full");
    c790_full=(struct c790_full_report){.version=1,.result=1};
    c790_half_requested=c790_iso_marker(node,"c790-boot-native-half");
    c790_half=(struct c790_half_report){.version=2,.result=1};
    const bool native_view=c790_iso_marker(node,"c790-boot-native-view");
    struct c790_view_report view={.version=1,.result=1};
    c790_private_requested=c790_iso_marker(node,"c790-boot-native-copy");
    c790_private=(struct c790_private_report){.version=1,.result=1};
    c790_native_early=c790_iso_marker(node,"c790-boot-native-early");
    c790_pipeline=live && c790_iso_marker(node,"c790-boot-pipeline");
    c790_endurance=c790_pipeline && c790_iso_marker(node,"c790-boot-endurance");
    c790_fullres=c790_pipeline && c790_iso_marker(node,"c790-boot-fullres");
    c790_sweep_requested=c790_iso_marker(node,"c790-boot-rearm-sweep");
    c790_sweep=(struct c790_rearm_sweep){.version=1};
    c790_live=(struct c790_live_report){.version=1,.result=C790_LIVE_NOT_READY};
    c790_negative_requested=c790_iso_marker(node,"c790-aperture-negative");
    c790_frame_requested=c790_iso_marker(node,"c790-boot-frame");
    c790_restart_requested=c790_iso_marker(node,"c790-boot-restart");
    c790_restart_capture_requested=c790_iso_marker(node,"c790-boot-restart-capture");
    c790_restart_pair_requested=c790_iso_marker(node,"c790-boot-restart-pair");
    c790_restart_pair=(struct c790_restart_pair_report){.version=1,.result=C790_RP_NOT_RUN};
    c790_restart_frame=(struct c790_restart_capture_report){.version=1,.result=C790_RC_NOT_RUN};
    c790_restart=(struct c790_restart_report){.version=1,.result=C790_RESTART_NOT_RUN};
    c790_frame_report=(struct c790_frame_report){.version=c790_boot_version(c790_native_mode(),c790_endurance),.result=C790_FRAME_NOT_RUN};
    c790_negative_report=(struct c790_path_report){.version=1,.result=C790_PATH_NOT_RUN};
    c790_negative_prearm=(struct c790_path_prearm_report){.version=2};
    c790_boot_requested=c790_iso_marker(node,"c790-boot-preflight");
    c790_latch_requested=c790_iso_marker(node,"c790-boot-latch");
    c790_latch_i2c_fatal=false;
    c790_latch_report=(struct c790_latch_report){.version=1,.result=C790_LATCH_NOT_RUN};
    c790_boot_dt_ok=c790_boot_requested && path && c790_boot_dt_validate();
    c790_boot_report=(struct c790_boot_report){.version=1,.result=C790_BOOT_NOT_RUN};
    c790_path_report=(struct c790_path_report){.version=1,.result=C790_PATH_NOT_RUN};
    c790_prearm=(struct c790_path_prearm_report){.version=2};
    c790_layout=(struct c790_path_layout_report){
        .version=1,.failures=UINT32_MAX,.mem_bytes=UINT32_MAX,
        .vc_bytes=UINT32_MAX,.cma_bytes=UINT32_MAX};
    struct c790_iso_report r={0};
    r.version=1;
    r.result=C790_ISO_PRECONDITION;
    of_property_t *p=dt_find_property(node,"unicam-mem");
    if((c790_long_requested && !c790_full_requested) ||
       (c790_full_requested && (native_view || c790_half_requested || !c790_private_requested)) ||
       (c790_half_requested && (native_view || !c790_private_requested)) ||
       (native_view && !c790_private_requested) ||
       (c790_private_requested && !c790_native_early) ||
       (c790_native_early && (!path || !c790_frame_requested || live ||
            c790_restart_requested || c790_sweep_requested ||
            dt_find_property(node,"c790-boot-preview") ||
            dt_find_property(node,"c790-boot-sequence") ||
            dt_find_property(node,"c790-runtime-capture") ||
            dt_find_property(node,"c790-runtime-restart") ||
            dt_find_property(node,"enable-ppc") || globals.ppc_enable)) ||
       (c790_sweep_requested && (!c790_endurance || !c790_fullres ||
            !c790_frame_requested || !c790_iso_marker(node,"c790-boot-preview"))) ||
       (c790_restart_pair_requested && !c790_restart_capture_requested) ||
       (c790_restart_capture_requested && !c790_restart_requested) ||
       (c790_restart_requested && (!c790_endurance || !c790_fullres ||
            !c790_frame_requested || dt_find_property(node,"c790-runtime-capture"))) ||
       (c790_frame_requested && (!path || !c790_negative_requested ||
                                !c790_boot_requested || c790_latch_requested)) ||
       (c790_negative_requested && (!path || c790_latch_requested ||
                                    (c790_boot_requested && !c790_frame_requested))) ||
       !c790_iso_marker(node,"c790-dma-test") ||
       dt_find_node("/emu68/unicam") ||
       !p || !p->op_value || p->op_length!=8) goto report;
    const uint32_t *reg=p->op_value;
    r.base=reg[0];
    if(reg[0]!=0x3b000000u || reg[1]!=0x00800000u ||
       !pcie2_link_is_up() ||
       rd32le(BCM2712_RP1_SYSINFO_VA)!=BCM2712_RP1_C0_CHIP_ID ||
       rd32le(BCM2712_BCM2712_PCIE2_VA+PCIE_MISC_REVISION)!=0x500u)
        goto report;
    /* Require the exact audited MSI window and all other windows disabled. */
    if(c790_iso_mmio_read(0x402c)!=0xfffff01cu ||
       c790_iso_mmio_read(0x4030)!=0xffu ||
       c790_iso_mmio_read(0x40ac)!=0x00130001u ||
       c790_iso_mmio_read(0x40b0)!=0x10u ||
       c790_iso_mmio_read(0x403c)!=0 ||
       c790_iso_mmio_read(0x4040)!=0 ||
       c790_iso_mmio_read(0x40bc)!=0 ||
       c790_iso_mmio_read(0x40c0)!=0) goto report;
    for(unsigned i=0;i<7;++i) {
        if(c790_iso_mmio_read(0x40d4+8u*i) ||
           c790_iso_mmio_read(0x40d8+8u*i) ||
           c790_iso_mmio_read(0x410c+8u*i) ||
           c790_iso_mmio_read(0x4110+8u*i)) goto report;
    }
    /* Move existing splash initialization earlier only for the explicit
     * live boot trial. The native/guest reset and PIO init stay in their
     * original locations. Never combine with the sampled replay overlay. */
    if(live && path && c790_frame_requested && c790_negative_requested &&
       c790_boot_dt_ok && !c790_latch_requested &&
       c790_iso_marker(node,"c790-boot-preview") &&
       !dt_find_property(node,"c790-boot-sequence") && c790_path_layout(node)) {
        c790_live.result=C790_LIVE_LAYOUT;
        bcm2712_display_logo(true);
        c790_early_logo=c790_fb_verified();
        if(c790_early_logo) {
            c790_live.screen_width=fb_width;c790_live.screen_height=fb_height;
            c790_live.result=C790_LIVE_ALLOC;
            c790_live_data=tlsf_malloc(tlsf,c790_fullres?C790_FULL_CAP:C790_SEQ_CAP);
            if(c790_live_data) c790_live.result=C790_LIVE_NOT_READY;
        }
    }
#ifdef CM5_BOOT_TRACE
    /* Initialize the existing splash/trace before isolation, never during
     * an active capture. On failure the trace remains visible at the halt. */
    if(c790_native_early && c790_path_layout(node)) {
        bcm2712_display_logo(true);
        c790_early_logo=c790_fb_verified();
        if(c790_early_logo) bcm2712_boot_trace_start(true);
        if(c790_long_requested) kprintf("[C790] U15G: 1200-frame full-rate trial\n");
        else if(c790_full_requested) kprintf("[C790] U15F: native full-rate trial\n");
        else if(c790_half_requested) kprintf("[C790] U15E: native copy A/B\n");
        else if(native_view) kprintf("[C790] U15C: stopped snapshot view\n");
        else if(c790_private_requested) kprintf("[C790] U15B: 120 private snapshots\n");
        else kprintf("[C790] U15A.4: 1200-frame native trial\n");
    }
#else
    if((native_view || c790_half_requested || c790_full_requested) && c790_path_layout(node)) {
        bcm2712_display_logo(true);
        c790_early_logo=c790_fb_verified();
    }
#endif
    if(c790_private_requested) {
        if(!c790_path_layout(node)) goto report;
        if(c790_half_requested) {
            if(!c790_early_logo || !c790_fb_verified()) goto report;
            c790_half.width=fb_width;
            c790_half.height=fb_height;
            c790_half.result=2;
        }
        c790_private.result=2;
        c790_private_data=tlsf_malloc(tlsf,2u*C790_FULL_CAP);
        if(!c790_private_data) goto report;
        if(c790_full_requested) {
            if(!c790_early_logo || !c790_fb_verified() ||
               ((uintptr_t)c790_private_data&7u)) goto report;
            c790_full.width=fb_width;
            c790_full.height=fb_height;
            c790_full.result=2;
        }
        c790_private.result=3;
    }
    {
        const uint32_t selector=c790_iso_mmio_read(PCIE_EXT_CFG_INDEX);
        c790_iso_ep=pcie2_map_conf(1,0,0);
        c790_iso_cap=0;
        unsigned cap=rd8(c790_iso_ep+0x34u);
        for(unsigned i=0;i<32 && cap>=0x40 && cap<=0xf0 && !(cap&3);++i) {
            if(rd8(c790_iso_ep+cap)==0x10u) {
                c790_iso_cap=cap;
                break;
            }
            cap=rd8(c790_iso_ep+cap+1u);
        }
        r.dmac_before=rd32le(BCM2712_RP1_DMAC_VA+DMAC_CHEN_OFF);
        if(c790_iso_cap) {
            const struct c790_iso_ops o={c790_iso_mmio_read,c790_iso_mmio_write,
                c790_iso_command,c790_iso_set_command,c790_iso_quiet,c790_iso_delay};
            if(path && c790_path_layout(node)) {
                if(!live && c790_frame_requested && c790_iso_marker(node,"c790-boot-preview") &&
                   c790_iso_marker(node,"c790-boot-sequence")) {
                    c790_sequence=(struct c790_sequence_report){
                        .version=1,.result=C790_SEQ_ALLOC};
                    c790_sequence_data=tlsf_malloc(tlsf,C790_SEQ_COUNT*C790_SEQ_CAP);
                    if(c790_sequence_data) c790_sequence.result=C790_SEQ_NOT_READY;
                }
                c790_iso_run_with(&o,&r,c790_path_inside);
            } else c790_iso_run(&o,&r);
        }
        c790_iso_mmio_write(PCIE_EXT_CFG_INDEX,selector);
    }
report:
    kprintf("[C790] PCIe isolation rehearsal result=%u base=%08x\n",r.result,r.base);
    if(path) kprintf("[C790] DMA path result=%u status=%08x CHEN=%08x data=%08x\n",
        c790_path_report.result,c790_path_report.irq,
        c790_path_report.chen_after,c790_path_report.observed);
    if(c790_boot_requested)
        kprintf("[C790] Boot preflight result=%u ID=%08x RX=%u\n",
            c790_boot_report.result,c790_boot_report.id,c790_boot_report.rx_result);
    if(c790_latch_requested)
        kprintf("[C790] Boot latch result=%u PHY=%u ADDR=%08x:%08x stop=%u\n",
            c790_latch_report.result,c790_latch_report.phy_result,
            c790_latch_report.active_hi,c790_latch_report.active_lo,
            c790_latch_report.stopped);
    if(c790_negative_requested)
        kprintf("[C790] Negative aperture result=%u IRQ=%08x CHEN=%08x data=%08x guards=%u\n",
            c790_negative_report.result,c790_negative_report.irq,c790_negative_report.chen_after,
            c790_negative_report.observed,c790_negative_report.guard_errors);
    if(c790_frame_requested)
        kprintf("[C790] Boot frame result=%u PHY=%u status=%08x words=%u guard=%u stop=%u\n",
            c790_frame_report.result,c790_frame_report.phy_result,c790_frame_report.status,
            c790_frame_report.changed,c790_frame_report.guards,c790_frame_report.stopped);
    if(c790_native_early)
        kprintf("[C790] Native early completed=%u attempted=%u fault=%u debug=%08x addr=%08x:%08x elapsed_us=%u\n",
            c790_frame_report.run_completed,c790_frame_report.run_attempt,
            c790_frame_report.run_fault,c790_frame_report.run_last_debug,
            c790_frame_report.run_last_hi,c790_frame_report.run_last_lo,
            c790_frame_report.run_elapsed_us);
    if(c790_restart_capture_requested)
        kprintf("[C790] Restart capture result=%u BME=%u ACK=%u lines=%u rows=%u end=%08x:%08x guards=%u restored=%u CMD=%04x\n",
            c790_restart_frame.result,c790_restart_frame.bme_attempted,
            c790_restart_frame.ack,c790_restart_frame.lines,c790_restart_frame.rows,
            c790_restart_frame.end_hi,c790_restart_frame.end_lo,
            c790_restart_frame.guards,c790_restart_frame.restored,c790_restart_frame.command);
    if(c790_restart_pair_requested)
        kprintf("[C790] Restart pair result=%u queued=%u ACK=%u lines=%u rows=%u restored=%u\n",
            c790_restart_pair.result,c790_restart_pair.queued,c790_restart_pair.ack,
            c790_restart_pair.lines,c790_restart_pair.rows,c790_restart_pair.restored);
    if(r.result==C790_ISO_RESTORE_FATAL) {
        if(c790_native_early && c790_frame_report.result==C790_FRAME_FATAL)
            kprintf("[C790] FATAL: DMA uncertain, restore skipped. Power off.\n");
        else
            kprintf("[C790] FATAL: PCIe restore unverified. Power off.\n");
        for(;;) __asm__ volatile("wfe");
    }
    if(c790_private_data) {
        if(r.result==C790_ISO_PASS && r.command_before==r.command_after &&
           c790_iso_equal(r.before,r.after) &&
           (c790_half_requested ?
            c790_half_verify(c790_private_data,&c790_frame_report,&c790_private,&c790_half) :
            c790_private_verify(c790_private_data,&c790_frame_report,&c790_private)))
            c790_private.result=0;
        if(c790_full_requested && !c790_private.result)
            c790_full.result=c790_full_complete(&c790_full,&c790_private,c790_long_requested?11u:10u)?0u:3u;
        if(c790_half_requested && !c790_private.result) c790_half.result=0;
        if(native_view && !c790_private.result && c790_early_logo && c790_fb_verified()) {
            struct c790_preview_report screen={.version=1,.width=fb_width,
                .height=fb_height,.pitch=pitch,.bytes=c790_fb_bytes};
            if(c790_view_pair(c790_private_data,&c790_frame_report,&c790_private,
                (volatile uint8_t *)framebuffer,screen,c790_frame_ticks,
                c790_frame_frequency(),c790_path_barrier,&view))
                bcm2712_udelay(3000000u);
        }
        tlsf_free(tlsf,c790_private_data);
        c790_private_data=0;
    }
    while((p=dt_find_property(node,"c790-native-full-result"))!=0)
        dt_rem_property(node,p);
    if(c790_full_requested)
        dt_add_property(node,"c790-native-full-result",&c790_full,sizeof c790_full);
    while((p=dt_find_property(node,"c790-native-half-result"))!=0)
        dt_rem_property(node,p);
    if(c790_half_requested)
        dt_add_property(node,"c790-native-half-result",&c790_half,sizeof c790_half);
    while((p=dt_find_property(node,"c790-native-view-result"))!=0)
        dt_rem_property(node,p);
    if(native_view)
        dt_add_property(node,"c790-native-view-result",&view,sizeof view);
    while((p=dt_find_property(node,"c790-native-copy-result"))!=0)
        dt_rem_property(node,p);
    if(c790_private_requested)
        dt_add_property(node,"c790-native-copy-result",&c790_private,sizeof c790_private);
    c790_preview_ready=r.result==C790_ISO_PASS &&
        r.command_before==r.command_after && c790_iso_equal(r.before,r.after) &&
        c790_path_report.result==C790_PATH_PASS &&
        c790_negative_report.result==C790_PATH_BLOCKED &&
        !c790_negative_report.guard_errors && c790_boot_report.result==C790_BOOT_PASS &&
        c790_frame_export_ok(&c790_frame_report);
    if(live) {
        /* Only the last presented image gets a physical readback.
         * This happens after stop, final guard scan and BAR restoration,
         * before PIO/guest startup or any subsequent splash writes. */
        if(c790_live_data && c790_preview_ready &&
           c790_live.attempted==c790_run_target(c790_frame_report.version) &&
           c790_live.shown==c790_run_target(c790_frame_report.version) && c790_fb_verified()) {
            c790_live.result=C790_LIVE_FINAL_VERIFY;
            /* Both final slots must independently match the snapshots
             * copied while the pipeline ran. Capture is stopped, BAR
             * restored, and no new descriptor can touch this memory. */
            if(c790_pipeline &&
               !c790_snapshot_verify_pair(
                   (const volatile uint8_t *)(uintptr_t)
                       BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+C790_CAP_OFF),
                   (const volatile uint8_t *)(uintptr_t)
                       BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+C790_FRAME_SLOT2_OFF),
                   &c790_frame_report,c790_live_data,c790_pipeline_hash,c790_fullres))
                c790_live.result=C790_LIVE_CAPTURE;
            uint64_t start=bcm2712_cntpct();
            if(c790_live.result==C790_LIVE_FINAL_VERIFY &&
               c790_preview_verify((const volatile uint8_t *)framebuffer,
                                   &c790_live_last)) {
                c790_live.verify_us=c790_run_us(bcm2712_cntpct()-start,bcm2712_cntfrq());
                if(c790_live.verify_us) c790_live.result=C790_LIVE_PASS;
            }
        }
        if(c790_live_data) {
            tlsf_free(tlsf,c790_live_data);
            c790_live_data=0;
        }
        p=dt_find_property(node,"c790-boot-live-result");
        while(p) {
            dt_rem_property(node,p);
            p=dt_find_property(node,"c790-boot-live-result");
        }
        dt_add_property(node,"c790-boot-live-result",&c790_live,sizeof c790_live);
    }
    /* Native big-endian cell array, copied by dt_add_property. No duplicate
     * user-supplied result is accepted by the guest diagnostic. */
    p=dt_find_property(node,"c790-isolation-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-isolation-result");
    }
    dt_add_property(node,"c790-isolation-result",&r,sizeof r);
    p=dt_find_property(node,"c790-dma-path-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-dma-path-result");
    }
    if(path) dt_add_property(node,"c790-dma-path-result",
                             &c790_path_report,sizeof c790_path_report);
    p=dt_find_property(node,"c790-dma-path-layout");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-dma-path-layout");
    }
    if(path) dt_add_property(node,"c790-dma-path-layout",
                             &c790_layout,sizeof c790_layout);
    p=dt_find_property(node,"c790-dma-path-prearm");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-dma-path-prearm");
    }
    if(path) dt_add_property(node,"c790-dma-path-prearm",
                             &c790_prearm,sizeof c790_prearm);
    p=dt_find_property(node,"c790-aperture-negative-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-aperture-negative-result");
    }
    if(c790_negative_requested) dt_add_property(node,"c790-aperture-negative-result",
        &c790_negative_report,sizeof c790_negative_report);
    p=dt_find_property(node,"c790-boot-preflight-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-preflight-result");
    }
    if(c790_boot_requested) dt_add_property(node,"c790-boot-preflight-result",
        &c790_boot_report,sizeof c790_boot_report);
    p=dt_find_property(node,"c790-boot-restart-pair-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-restart-pair-result");
    }
    if(c790_restart_pair_requested) dt_add_property(node,"c790-boot-restart-pair-result",
        &c790_restart_pair,sizeof c790_restart_pair);
    p=dt_find_property(node,"c790-boot-restart-capture-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-restart-capture-result");
    }
    if(c790_restart_capture_requested) dt_add_property(node,"c790-boot-restart-capture-result",
        &c790_restart_frame,sizeof c790_restart_frame);
    p=dt_find_property(node,"c790-boot-restart-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-restart-result");
    }
    if(c790_restart_requested) dt_add_property(node,"c790-boot-restart-result",
        &c790_restart,sizeof c790_restart);
    p=dt_find_property(node,"c790-boot-rearm-sweep-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-rearm-sweep-result");
    }
    if(c790_sweep_requested) {
        /* A complete timing loop is not sufficient if final memory,
         * isolation restoration or display verification failed. */
        if(!c790_preview_ready || c790_live.result!=C790_LIVE_PASS)
            c790_sweep.complete=0;
        dt_add_property(node,"c790-boot-rearm-sweep-result",&c790_sweep,sizeof c790_sweep);
    }
    p=dt_find_property(node,"c790-boot-frame-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-frame-result");
    }
    if(c790_frame_requested) dt_add_property(node,"c790-boot-frame-result",
        &c790_frame_report,sizeof c790_frame_report);
    p=dt_find_property(node,"c790-boot-latch-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-latch-result");
    }
    if(c790_latch_requested) dt_add_property(node,"c790-boot-latch-result",
        &c790_latch_report,sizeof c790_latch_report);
}


/* Presentation is downstream of capture cleanup and BAR restoration.
 * The framebuffer belongs to the existing firmware splash; never change
 * CSI, PCIe, HVS, clocks or allocate a second framebuffer here. */
static void c790_preview_boot(void)
{
    of_node_t *node=dt_find_node("/emu68");
    if(!node || !c790_iso_marker(node,"c790-boot-preview")) return;
    struct c790_preview_report r={.version=1,.result=C790_PREVIEW_NOT_READY};
    /* version, verified sequence max draw/verify, verified final draw/verify */
    uint32_t perf[5]={1,0,0,0,0};
    if(c790_preview_ready && !globals.ppc_enable) {
        r.result=C790_PREVIEW_LAYOUT;
        r.width=fb_width;r.height=fb_height;r.pitch=pitch;r.bytes=c790_fb_bytes;
        if(c790_fb_verified()) {
            const volatile uint8_t *src=(const volatile uint8_t *)(uintptr_t)
                BCM2712_PA_TO_UNCACHED_KVA(C790_PATH_BASE+C790_FRAME_SLOT2_OFF);
            volatile uint8_t *dst=(volatile uint8_t *)framebuffer;
            if(c790_sequence_data && c790_sequence.captured==C790_SEQ_COUNT) {
                c790_sequence.result=C790_SEQ_DISPLAY;
                for(unsigned n=0;n<C790_SEQ_COUNT;++n) {
                    struct c790_preview_report q=r;
                    const uint32_t stride=3u*c790_sequence.width;
                    uint64_t start=bcm2712_cntpct();
                    if(!c790_preview_blit_pixels(c790_sequence_data+n*C790_SEQ_CAP,
                        c790_sequence.width,c790_sequence.height,stride,
                        stride*c790_sequence.height,c790_sequence_hashes[n],dst,&q)) break;
                    dsb();
                    uint64_t drawn=bcm2712_cntpct();
                    if(!c790_preview_verify(dst,&q)) break;
                    uint64_t verified=bcm2712_cntpct();
                    ++c790_sequence.shown;
                    uint32_t draw_us=c790_run_us(drawn-start,bcm2712_cntfrq());
                    uint32_t verify_us=c790_run_us(verified-drawn,bcm2712_cntfrq());
                    if(draw_us>perf[1]) perf[1]=draw_us;
                    if(verify_us>perf[2]) perf[2]=verify_us;
                    uint32_t us=c790_run_us(verified-start,bcm2712_cntfrq());
                    if(us>c790_sequence.max_blit_us) c790_sequence.max_blit_us=us;
                    bcm2712_udelay(100000u);
                }
                if(c790_sequence.shown==C790_SEQ_COUNT) c790_sequence.result=C790_SEQ_PASS;
            }
            uint64_t start=bcm2712_cntpct();
            if(c790_preview_blit(src,&c790_frame_report,dst,&r)) {
                dsb();
                uint64_t drawn=bcm2712_cntpct();
                if(c790_preview_verify(dst,&r)) {
                    perf[3]=c790_run_us(drawn-start,bcm2712_cntfrq());
                    perf[4]=c790_run_us(bcm2712_cntpct()-drawn,bcm2712_cntfrq());
                    bcm2712_udelay(3000000u);
                }
            }
        }
    }
    of_property_t *p=dt_find_property(node,"c790-boot-preview-result");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-preview-result");
    }
    dt_add_property(node,"c790-boot-preview-result",&r,sizeof r);
    p=dt_find_property(node,"c790-boot-preview-perf");
    while(p) {
        dt_rem_property(node,p);
        p=dt_find_property(node,"c790-boot-preview-perf");
    }
    dt_add_property(node,"c790-boot-preview-perf",perf,sizeof perf);
    kprintf("[C790] Preview result=%u source=%08x dest=%08x\n",
            r.result,r.src_hash,r.dst_hash);
    if(c790_sequence_data) {
        tlsf_free(tlsf,c790_sequence_data);
        c790_sequence_data=0;
    }
    if(c790_iso_marker(node,"c790-boot-sequence")) {
        if(!c790_sequence.version)
            c790_sequence=(struct c790_sequence_report){.version=1,.result=C790_SEQ_NOT_READY};
        p=dt_find_property(node,"c790-boot-sequence-result");
        while(p) {
            dt_rem_property(node,p);
            p=dt_find_property(node,"c790-boot-sequence-result");
        }
        dt_add_property(node,"c790-boot-sequence-result",&c790_sequence,sizeof c790_sequence);
    }
}

void platform_init(void) {
    /*
     * Note:
     *   - `mmu_init()` (`PISTORM_ANY_MODEL`) already starts `sys_memory` at `0x01000000` (16 MB),
     *     leaving `BL31` (`0x00000000..0x0007FFFF`) completely untouched.
     *   - `L1[192]` (`0xffffffb000000000`) is mapped Inner-Shareable Normal Non-Cacheable from `_start`,
     *     so we never split `L1[64]` (`PHYS_VIRT_OFFSET = 0xffffff9000000000`) at runtime.
     */
    if (rd32le(BCM2712_TELEMETRY_VA + 0x00u) != BCM2712_TELE_MAGIC_RUNNING) {
        bcm2712_early_init();
    }
    wr32le(BCM2712_TELEMETRY_VA + 0x04u, 1u);
    dsb();
    g_serial_up = 1;

    uint32_t arm_hz = bcm2712_vpu_boost_arm_clock();
    kprintf("[PI5] BCM2712 Cortex-A76 boosted to %u MHz\n", arm_hz / 1000000u);

    if (bcm2712_pcie2_rp1_init() != 0) {
        kprintf("[PI5] FATAL: bcm2712_pcie2_rp1_init failed!\n");
    } else {
        c790_iso_boot();
    }
    if (bcm2712_rp1_pio_fw_init() != 0) {
        kprintf("[PI5] FATAL: bcm2712_rp1_pio_fw_init failed!\n");
    }
}

#if defined(CM5_HDMI_PROBE) || defined(CM5_HDMI_TONE) || defined(CM5_HDMI_PCM_TEST)
/* This diagnostic runs synchronously on CPU0 before the Amiga reset.
 * C1 reads only; C2/C3 write audio-only registers. Never read MAI data FIFO. */
static uint32_t cm5_probe_read(void *ctx, uint64_t pa)
{
    (void)ctx;
    return rd32le(BCM2712_PA_TO_KVA(pa));
}

#if defined(CM5_HDMI_TONE) || defined(CM5_HDMI_PCM_TEST)
static void cm5_tone_write(void *ctx, uint64_t pa, uint32_t value)
{
    (void)ctx;
    wr32le(BCM2712_PA_TO_KVA(pa), value);
}
static uint64_t cm5_tone_ticks(void *ctx)
{
    (void)ctx;
    return bcm2712_cntpct();
}
#endif

static void cm5_probe_text(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vkprintf_pc(bcm2712_fb_putc, NULL, fmt, ap);
    va_end(ap);
}

static void cm5_probe_report(void *ctx, const char *name, uint32_t value)
{
    (void)ctx;
#ifdef CM5_HDMI_PCM_TEST
    kprintf("[CM5-C3] %s = %08x\n", name, value);
#elif defined(CM5_HDMI_TONE)
    kprintf("[CM5-C2] %s = %08x\n", name, value);
#else
    kprintf("[CM5-C1] %s = %08x\n", name, value);
#endif
    /* Guard every row, including future additions. Names are <= 24 chars. */
    if (g_text_y < 24u)
        cm5_probe_text("%s = %08x\n", name, value);
}

static void cm5_hdmi_probe_boot(void)
{
    if (!framebuffer || fb_width < 640u || fb_height < 480u ||
        pitch < fb_width * 2u) {
        kprintf("[CM5-C1] No suitable splash framebuffer; probe skipped\n");
        return;
    }
    /* Use the top 24 text rows; retain the lower splash area. */
    const uint16_t bg = LE16(bcm2712_map_color(235));
    for (uint32_t y = 0; y < 24u * 16u + 5u; ++y) {
        uint16_t *row = (uint16_t *)((uintptr_t)framebuffer + y * pitch);
        for (uint32_t x = 0; x < fb_width; ++x) row[x] = bg;
    }
    g_text_x = 0;
    g_text_y = 0;
#if defined(CM5_HDMI_TONE) || defined(CM5_HDMI_PCM_TEST)
#ifdef CM5_HDMI_PCM_TEST
    cm5_probe_text("CM5-C3 HDMI0 PCM (HEX)\n");
#else
    cm5_probe_text("CM5-C2 HDMI0 TONE (HEX)\n");
#endif
    dsb();
    const struct cm5_tone_io io = {
        cm5_probe_read, cm5_tone_write, cm5_tone_ticks, cm5_probe_report,
        NULL, bcm2712_cntfrq()
    };
#ifdef CM5_HDMI_PCM_TEST
    bcm2712_hdmi_audio_pcm_test(&io);
#else
    bcm2712_hdmi_audio_tone(&io);
#endif
#else
    cm5_probe_text("CM5-C1 HDMI0 READ ONLY (HEX)\n");
    dsb();
    bcm2712_hdmi_audio_probe(cm5_probe_read, cm5_probe_report, NULL);
#endif
    if (g_text_y < 24u) cm5_probe_text("Boot resumes in 10 seconds\n");
    dsb();
    bcm2712_udelay(10000000u);
    g_text_x = 0;
    g_text_y = 0;
}
#endif

#ifdef CM5_HDMI_RUNTIME_TEST
/* Runtime diagnostics must not draw on the splash/RTG framebuffer or
 * acquire any PiStorm bus/heap locks. Only CPU1 touches HDMI audio. */
static uint32_t runtime_read(void *ctx,uint64_t pa)
{
    (void)ctx;
    return rd32le(BCM2712_PA_TO_KVA(pa));
}
static void runtime_write(void *ctx,uint64_t pa,uint32_t value)
{
    (void)ctx;
    wr32le(BCM2712_PA_TO_KVA(pa),value);
}
static uint64_t runtime_ticks(void *ctx)
{
    (void)ctx;
    return bcm2712_cntpct();
}
static void runtime_report(void *ctx,const char *name,uint32_t value)
{
    (void)ctx;
    kprintf("[CM5-C4] %s = %08x\n",name,value);
}
/* CPU0 before guest execution: brief readiness indication, not the
 * outcome of the runtime test. Never draw from the worker. */
static void cm5_runtime_boot_status(void)
{
    if (!framebuffer || fb_width<640u || fb_height<480u ||
        pitch<fb_width*2u) return;
    bool ready=cm5_runtime_state(&cm5_runtime_gate)==CM5_RT_READY;
    const uint16_t bg=LE16(bcm2712_map_color(235));
    for (unsigned y=0;y<37u;y++) {
        uint16_t *row=(uint16_t *)((uintptr_t)framebuffer+y*pitch);
        for (unsigned x=0;x<fb_width;x++) row[x]=bg;
    }
    g_text_x=g_text_y=0;
    const char *msg=ready ?
        "CM5-C4 CPU1 READY - 96s test starts with M68K\nKeep HDMI mode fixed; no reset during test." :
        "CM5-C4 CPU1 NOT READY - runtime test skipped\nSee boot log; boot resumes normally.";
    for (const char *p=msg;*p;p++) bcm2712_fb_putc(NULL,*p);
    dsb();
    bcm2712_udelay(ready?2000000u:5000000u);
    g_text_x=g_text_y=0;
}
void bcm2712_hdmi_runtime_worker(void)
{
    unsigned cpu=bcm2712_cur_cpu_tag()-1u;
    if (cpu!=1u) return;
    const struct cm5_tone_io io={
        runtime_read,runtime_write,runtime_ticks,runtime_report,
        NULL,bcm2712_cntfrq()
    };
    runtime_report(NULL,"CPU",cpu);
    unsigned result=cm5_runtime_pcm_test(&io);
    runtime_report(NULL,"SESSION_RESULT",result);
}
#endif

void platform_post_init(void) {
    wr32le(BCM2712_TELEMETRY_VA + 0x04u, 2u);
    /* Reuse the already allocated early splash. The original fatal
     * PIO-firmware display path must still run if PIO init failed. */
    if(!c790_early_logo || !c790_fb_verified() || g_rp1_pio_fw_failed)
        bcm2712_display_logo(false);
    c790_preview_boot();
#ifdef CM5_HDMI_RUNTIME_TEST
    cm5_runtime_boot_status();
#endif
#ifdef CM5_BOOT_TRACE
    bcm2712_boot_trace_start(false);
#endif
#if defined(CM5_HDMI_PROBE) || defined(CM5_HDMI_TONE) || defined(CM5_HDMI_PCM_TEST)
    cm5_hdmi_probe_boot();
#endif
#ifdef PISTORM
    uint16_t gw_sig = bcm2712_get_gateware_sig();
    kprintf("[PI5] Pulsing Amiga /RESET (%s)...\n",
            (gw_sig == 0x4E4Du) ? "IcePi Zero AGA NanoMig" : "PiStorm32-lite");
    ps_pulse_reset();

    if (gw_sig == 0x4E4Du) {
        /* AGA NanoMig fixed 2 MB Chip-RAM config: no $C00000 SlowRAM, no $DA0000 Gayle IDE */
        globals.block_c0     = true;
        globals.scsi_disable = true;
    }

    uint16_t vposr   = (uint16_t)ps_read_16_int(0xdff004u);
    uint16_t lisa_id = (uint16_t)ps_read_16_int(0xdff07cu);
    uint8_t  ac00    = (uint8_t)ps_read_8_int(0xe80000u);
    uint8_t  ac02    = (uint8_t)ps_read_8_int(0xe80002u);
    uint8_t  ac04    = (uint8_t)~ps_read_8_int(0xe80004u);
    uint8_t  ac06    = (uint8_t)~ps_read_8_int(0xe80006u);
    uint8_t  z2_type = (uint8_t)((ac00 & 0xF0u) | ((ac02 >> 4) & 0x0Fu));
    uint8_t  z2_prod = (uint8_t)((ac04 & 0xF0u) | ((ac06 >> 4) & 0x0Fu));
    kprintf("[PI5] Amiga Bus Online: VPOSR=0x%04x (%s) LISAID=0x%04x Z2_AutoConfig=0x%02x/Prod=0x%02x\n",
            vposr, (vposr & 0x1000u) ? "NTSC" : "PAL", lisa_id, z2_type, z2_prod);

    /* Non-destructive ChipRAM byte/word/long sanity check at $080000 (above OVL, saves & restores RAD:!) */
    uint32_t save0 = ps_read_32_int(0x080000u);
    uint32_t save1 = ps_read_32_int(0x080004u);
    ps_write_32_int(0x080000u, 0x12345678u);
    ps_write_8_int (0x080004u, 0xAAu);
    ps_write_8_int (0x080005u, 0x55u);
    ps_write_16_int(0x080006u, 0xCAFEu);
    uint32_t r0 = ps_read_32_int(0x080000u);
    uint32_t r1 = ps_read_32_int(0x080004u);
    ps_write_32_int(0x080000u, save0);
    ps_write_32_int(0x080004u, save1);
    kprintf("[PI5] Chip-RAM Sanity: r0=0x%08x (exp 0x12345678) r1=0x%08x (exp 0xaa55cafe)\n", r0, r1);

    uint16_t bat_mon = (uint16_t)ps_read_16_int(0xdff1feu);
    if ((bat_mon & 0xFE00u) == 0xB400u) {
        uint32_t efx_hdr  = ps_read_32_int(0xdff1f0u);
        uint32_t efx_cnt  = ps_read_32_int(0xdff1f4u);
        uint16_t bat_peak = (uint16_t)ps_read_16_int(0xdff1fcu);
        kprintf("[PI5-HIL] IcePi Sniffer: Efinix_SPI_hdr=0x%08x sync_168A2236=%u CCLK_bits=%u BAT54C_trips=%u peak_low=%u clks\n",
                efx_hdr, (efx_cnt >> 31) & 1u, efx_cnt & 0x00FFFFFFu, bat_mon & 0xFFu, bat_peak);
    }

#endif /* PISTORM */

    /* BCM2712 SDHCI (0x10_00fff000 -> 0xF2FFF000) is driven 100% in M68k by brcm-emmc.device */
    wr32le(BCM2712_TELEMETRY_VA + 0x04u, 3u);
}
