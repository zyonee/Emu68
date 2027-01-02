/* SPDX-License-Identifier: MIT
 * CM5-U1: read-only device-tree discovery for experimental C790 support.
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * U2A adds explicitly requested, read-only RP1 register inspection.
 * U2B READID temporarily configures I2C6 and GPIO38/39 only.
 * U3 INIT programs the bridge; STATUS reads incoming timing only.
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <exec/io.h>
#include <exec/devices.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dos.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "c790_i2c_probe.h"
#include "c790_bridge.h"
#include "c790_rxcheck.h"
#include "c790_rxphy.h"
#include "c790_dma_audit.h"
#include "c790_capture.h"
#include "c790_cli.h"
#include "c790_pcie_audit.h"
#include "c790_frame_report.h"
#include "c790_runtime_audit.h"
#include "c790_runtime_capture.h"
#include "c790_restart_live.h"
#include "c790_view_snapshot.h"
#include "c790_clock.h"
#include "c790_hvs_present.h"

static APTR dtbase;

/* devicetree.resource public ABI, devicetree_lib.sfd, bias 6.
 * Use local wrappers so the tool does not depend on generated SDK headers.
 */
static ULONG call1(unsigned offset, const void *arg)
{
    register APTR base __asm("a6") = dtbase;
    register const void *a0 __asm("a0") = arg;
    register ULONG d0 __asm("d0");

    switch (offset) {
#define DT_CALL(n) case n: \
        __asm volatile("jsr -" #n "(a6)" : "=r"(d0), "+r"(a0) : "r"(base) \
                       : "d1", "a1", "cc", "memory"); break
    DT_CALL(6);  /* OpenKey */
    DT_CALL(12); /* CloseKey */
    DT_CALL(36); /* GetPropLen */
    DT_CALL(48); /* GetPropValue */
#undef DT_CALL
    default: return 0;
    }
    return d0;
}

static APTR find(APTR key, const char *name)
{
    register APTR base __asm("a6") = dtbase;
    register APTR a0 __asm("a0") = key;
    register const char *a1 __asm("a1") = name;
    register ULONG d0 __asm("d0");
    __asm volatile("jsr -24(a6)" : "=r"(d0), "+r"(a0), "+r"(a1) : "r"(base)
                   : "d1", "cc", "memory");
    return (APTR)d0;
}

static APTR open_key(const char *path) { return (APTR)call1(6, path); }
static void close_key(APTR key) { if (key) (void)call1(12, key); }

static const unsigned char *property(APTR key, const char *name, ULONG *len)
{
    APTR p = key ? find(key, name) : NULL;
    *len = p ? call1(36, p) : 0;
    return p ? (const unsigned char *)call1(48, p) : NULL;
}

static void dump_prop(APTR key, const char *name, int strings)
{
    ULONG n, i;
    const unsigned char *p = property(key, name, &n);
    if (!p && !n) {
        printf("  %s: (absent or empty)\n", name);
        return;
    }
    if (!p || n > 1024) {
        printf("  %s: (invalid or oversized, %lu bytes)\n", name, (unsigned long)n);
        return;
    }
    printf("  %s [%lu]:", name, (unsigned long)n);
    for (i = 0; i < n; ++i) {
        if (strings) {
            unsigned c = p[i];
            if (!c) printf(" |");
            else if (c >= 32 && c <= 126) putchar(c);
            else printf("\\x%02x", c);
        } else {
            if (!(i & 3)) putchar(' ');
            printf("%02x", (unsigned)p[i]);
        }
    }
    putchar('\n');
}

static void dump_node(APTR key)
{
    static const char *const cells[] = {
        "reg", "ranges", "dma-ranges", "#address-cells", "#size-cells",
        "clocks", "clock-frequency", "resets", "interrupts", "interrupt-parent",
        "pinctrl-0", "pinctrl-1", "phandle", "gpio", "gpios",
        "enable-gpios", "reset-gpios", "data-lanes", "clock-lanes",
        "remote-endpoint", "link-frequencies"
    };
    static const char *const strings[] = {
        "compatible", "status", "reg-names", "clock-names", "reset-names",
        "pinctrl-names", "function", "pins"
    };
    unsigned i;
    for (i = 0; i < sizeof(strings)/sizeof(strings[0]); ++i)
        dump_prop(key, strings[i], 1);
    for (i = 0; i < sizeof(cells)/sizeof(cells[0]); ++i)
        dump_prop(key, cells[i], 0);
}

static void dump_path(const char *path)
{
    APTR key = open_key(path);
    printf("\n%s\n", path);
    if (key) {
        dump_node(key);
        close_key(key);
    } else puts("  (not found)");
}

static void dump_symbol(APTR symbols, const char *name)
{
    ULONG n;
    const unsigned char *p = property(symbols, name, &n);
    printf("\nSymbol %s:", name);
    if (!p || n < 2 || n > 256 || p[0] != '/' || p[n-1] != 0 ||
        memchr(p, 0, n-1)) {
        puts(" (missing or invalid)");
        return;
    }
    putchar('\n');
    dump_path((const char *)p);
}

/* Only the verified CM4 carrier routing on CM5 is supported here.
 * RP1 registers are little endian, while this guest is big endian.
 * Avoid FIFO data and clear-on-read interrupt registers.
 * RXCHECK gates CSI reads on clocks and mux. */
static uint32_t read_le32(uint32_t address)
{
    return __builtin_bswap32(*(volatile const uint32_t *)(uintptr_t)address);
}

static void write_le32(uint32_t address, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)address = __builtin_bswap32(value);
}

static int match_cells(APTR key, const char *name,
                       const uint32_t *cells, unsigned count)
{
    ULONG n;
    const unsigned char *p = property(key, name, &n);
    unsigned i;
    if (!p || n != 4u * count) return 0;
    for (i = 0; i < count; ++i) {
        uint32_t v = ((uint32_t)p[4*i] << 24) |
                     ((uint32_t)p[4*i+1] << 16) |
                     ((uint32_t)p[4*i+2] << 8) | p[4*i+3];
        if (v != cells[i]) return 0;
    }
    return 1;
}

static int symbol_reg_matches_mode(APTR symbols, const char *name,
                              const uint32_t *cells, unsigned count, int disabled)
{
    ULONG n;
    const unsigned char *path = property(symbols, name, &n);
    APTR key;
    int ok;
    if (!path || n < 2 || n > 256 || path[0] != '/' ||
        path[n-1] != 0 || memchr(path, 0, n-1)) return 0;
    key = open_key((const char *)path);
    ok = match_cells(key, "reg", cells, count);
    if (ok && disabled) {
        const unsigned char *status = property(key, "status", &n);
        ok = status && n == 9 && !memcmp(status, "disabled", 9);
    }
    close_key(key);
    return ok;
}

static int symbol_reg_matches(APTR symbols, const char *name,
                              const uint32_t *cells, unsigned count)
{
    return symbol_reg_matches_mode(symbols,name,cells,count,0);
}

/* U3: never hold Forbid across a DOS delay or output. Each register
 * transaction independently checks, claims and restores the I2C bus. */
static int bridge_transfer(uint16_t reg, const uint8_t *out, unsigned outlen,
                           uint8_t *in, unsigned inlen)
{
    const struct c790_io io={read_le32,write_le32};
    struct c790_report r;
    Forbid();
    r=c790_transfer(&io,reg,out,outlen,in,inlen);
    Permit();
    if (r.result==C790_OK && r.restored) return 1;
    printf("I2C %s reg=%04x result=%u touched=%d restored=%d "
           "RAW=%08lx ABRT=%08lx STATUS=%08lx TX=%lu RX=%lu\n",
           outlen?"write":"read", (unsigned)reg, (unsigned)r.result,
           r.touched,r.restored,(unsigned long)r.raw,(unsigned long)r.abort_source,
           (unsigned long)r.status,(unsigned long)r.tx,(unsigned long)r.rx);
    if (r.touched && !r.restored)
        puts("RESTORE FAILED: power-cycle before any further tests.");
    return 0;
}
static int bridge_write(uint16_t reg,const uint8_t *p,unsigned n)
{
    return bridge_transfer(reg,p,n,NULL,0);
}
static int bridge_read(uint16_t reg,uint8_t *p,unsigned n)
{
    return bridge_transfer(reg,NULL,0,p,n);
}
static void bridge_delay(unsigned ticks) { Delay(ticks); }

static int bridge_value(uint16_t reg,unsigned n,uint32_t *value)
{
    uint8_t buf[4];
    unsigned i;
    if (n>sizeof(buf)||!bridge_read(reg,buf,n)) return 0;
    *value=0;
    for (i=0;i<n;++i) *value|=(uint32_t)buf[i]<<(8*i);
    return 1;
}
static int bridge_status(void)
{
    static const struct { const char *name; uint16_t reg; unsigned n; } regs[]={
        {"CHIPID",0x0000,2},{"CONFCTL",0x0004,2},
        {"PLLCTL0",0x0020,2},{"PLLCTL1",0x0022,2},
        {"CSI_STATUS",0x0410,4},{"CSI_ERR",0x044c,4},{"HPD_CTL",0x8544,1},
        {"EDID_MODE",0x85c7,1},{"EDID_LEN",0x85ca,2}
    };
    uint32_t first,last,vi,w,h,f,v,ht,vt;
    unsigned i;
    for (i=0;i<sizeof(regs)/sizeof(regs[0]);++i) {
        if (!bridge_value(regs[i].reg,regs[i].n,&v)) return 20;
        printf("%-12s %08lx\n",regs[i].name,(unsigned long)v);
        if (regs[i].reg==0x0410)
            printf("CSI TXACT=%u\n",!!(v&0x200u));
        if (i==0 && (v&0xff00u)) {
            puts("Unexpected bridge ID."); return 20;
        }
    }
    if (!bridge_value(0x8520,1,&first)||!bridge_value(0x8522,1,&vi)||
        !bridge_value(0x8582,2,&w)||!bridge_value(0x8588,2,&h)||
        !bridge_value(0x858a,2,&ht)||!bridge_value(0x858c,2,&vt)||
        !bridge_value(0x85a1,2,&f)||!bridge_value(0x8520,1,&last)) return 20;
    printf("SYS_STATUS first=%02lx last=%02lx; VI_STATUS1=%02lx\n",
           (unsigned long)first,(unsigned long)last,(unsigned long)vi);
    printf("5V=%u TMDS=%u RX_PLL=%u SYNC=%u HDMI=%u\n",
           !!(last&1u),!!(last&2u),!!(last&4u),!!(last&128u),!!(last&16u));
    w&=0x1fff; h&=0x1fff; f&=0x3ff;
    printf("Measured active=%lux%lu interlaced=%u interval=%lu (0.1ms)\n",
           (unsigned long)w,(unsigned long)h,!!(vi&1u),(unsigned long)f);
    printf("Measured total=%lux%lu (raw V_SIZE=%04lx)\n",
           (unsigned long)(ht&0x1fffu),(unsigned long)((vt&0x3fffu)/2u),
           (unsigned long)vt);
    if ((first&0x87u)!=0x87u || (last&0x87u)!=0x87u || !w || !h || !f)
        puts("LINK: lock or timing unavailable; fields may be stale.");
    else if (w==720 && h==576 && !(vi&1u) && f>=195 && f<=205)
        puts("LINK: 720x576 progressive ~50Hz candidate; no capture attempted.");
    else
        puts("LINK: locked, non-576p50 timing candidate; no capture attempted.");
    return 0; /* distinguish successful register access from incoming lock */
}

static int bridge_init(void)
{
    const struct c790_bridge_ops ops={bridge_write,bridge_read,bridge_delay};
    struct c790_init_report r;
    puts("CM5-U3: applying legacy C790 576p RGB888 one-lane profile.");
    r=c790_bridge_init(&ops);
    printf("INIT result=%u steps=%u reg=%04x changed=%d\n",
           (unsigned)r.result,r.completed,(unsigned)r.reg,r.bridge_changed);
    if (r.result!=C790_INIT_OK) {
        if (r.bridge_changed)
            puts("Bridge partially configured: power-cycle before retry.");
        return 20;
    }
    puts("INIT PASS: EDID readback and TX enable verified.");
    puts("Waiting two seconds for incoming HDMI to settle.");
    Delay(100);
    return bridge_status();
}

static int receiver_status(int trial)
{
    static const char *const phy[]={"VERSION","N_LANES","RESETN",
        "SHUTDOWNZ","RSTZ","RX","STOPSTATE"};
    static const char *const csi[]={"STATUS","IRQ_MASK","CTRL",
        "CH0_CTRL","CH1_CTRL","CH2_CTRL","CH3_CTRL"};
    struct c790_rx_snapshot r;
    unsigned i;
    int result=bridge_status();
    struct c790_rx_trial t;
    if (result) return result;
    if (trial) {
        puts("RXTRIAL: temporary MIPI0 clock and CSI mux claim.");
        Forbid();
        t=c790_rx_trial_run(read_le32,write_le32);
        Permit();
        printf("RXTRIAL result=%u clock_touched=%u mux_touched=%u restored=%u\n",
               (unsigned)t.result,t.clock_touched,t.mux_touched,t.restored);
        printf("MUX before=%08lx after=%08lx INTE before=%08lx CLOCK after=%08lx\n",
               (unsigned long)t.mux_before,(unsigned long)t.mux_after,
               (unsigned long)t.irq_before,(unsigned long)t.clock_after);
        if (t.clock_touched) {
            printf("CLOCK enable: first=%08lx last=%08lx polls=%u fail=%u\n",
                   (unsigned long)t.clock_first,(unsigned long)t.clock_last,
                   t.clock_polls,t.clock_failure);
            printf("CLOCK enable: DIV=%08lx SEL=%08lx\n",
                   (unsigned long)t.div_enabled,(unsigned long)t.sel_enabled);
            if (t.clock_restore_attempted)
                printf("CLOCK restore: DIV=%08lx SEL=%08lx\n",
                       (unsigned long)t.div_after,(unsigned long)t.sel_after);
        }
        if (t.result==C790_RX_RESTORE)
            puts("RESTORE FAILED: power-cycle before further tests.");
        r=t.active.level?t.active:t.before;
        result=t.result==C790_RX_OK?0:20;
    } else r=c790_rxcheck(read_le32);
    printf("CLK_SYS CTRL=%08lx DIV=%08lx SEL=%08lx\n",
           (unsigned long)r.sys[0],(unsigned long)r.sys[1],(unsigned long)r.sys[2]);
    printf("CLK_MIPI0_CFG CTRL=%08lx DIV=%08lx SEL=%08lx\n",
           (unsigned long)r.mipi[0],(unsigned long)r.mipi[1],(unsigned long)r.mipi[2]);
    if (!r.level) {
        puts("CSI0 reads skipped: clock preconditions not met.");
        return result;
    }
    printf("MIPI0_CFG=%08lx\n",(unsigned long)r.mux);
    if (r.level==1) {
        puts("CSI0 reads skipped: mux not confirmed as CSI.");
        return result;
    }
    printf("MIPI0 INTE=%08lx INTS=%08lx\n",
           (unsigned long)r.irq_enable,(unsigned long)r.irq_status);
    for (i=0;i<7;++i) {
        printf("DPHY %-10s %08lx\n",phy[i],(unsigned long)r.phy[i]);
        printf("CSI0 %-10s %08lx\n",csi[i],(unsigned long)r.csi[i]);
    }
    puts(trial?"Temporary receiver snapshot; no reset or DMA writes.":
         "Receiver snapshot only. No capture, clock or receiver writes.");
    return result;
}

static int bridge_set_value(uint16_t reg,unsigned n,uint32_t value)
{
    uint8_t buf[4];
    unsigned i;
    if(n>sizeof(buf)) return 0;
    for(i=0;i<n;++i) buf[i]=(uint8_t)(value>>(8*i));
    return bridge_write(reg,buf,n);
}

static int receiver_phy(void)
{
    const struct c790_phy_ops ops={read_le32,write_le32,bridge_value,
        bridge_set_value,bridge_delay};
    struct c790_phy_report r;
    unsigned i,j;
    puts("RXPHY: one-shot DPHY test, DMA disabled; cold boot after test.");
    fflush(stdout);
    r=c790_phy_run(&ops);
    printf("RXPHY result=%u clock_on=%u bridge_touched=%u phy_touched=%u muted=%u samples=%u\n",
           r.result,r.clock_on,r.bridge_touched,r.phy_touched,r.muted,r.samples);
    printf("DPHY VERSION=%08lx RESETN=%08lx LANES=%08lx SHUTDOWN=%08lx RSTZ=%08lx\n",
           (unsigned long)r.version,(unsigned long)r.resetn,(unsigned long)r.lanes,
           (unsigned long)r.shutdown,(unsigned long)r.rstz);
    for(i=0;i<r.samples;++i) {
        const struct c790_phy_sample *s=&r.sample[i];
        printf("SAMPLE %u RX=%08lx STOP=%08lx STATUS=%08lx\n",
               i,(unsigned long)s->rx,(unsigned long)s->stop,(unsigned long)s->status);
        for(j=0;j<4;++j)
            printf("  DISCARD %u raw=%08lx count=%lu DT=%02lx VC=%lu\n",j,
                   (unsigned long)s->discard[j],(unsigned long)(s->discard[j]&0xffffffu),
                   (unsigned long)((s->discard[j]>>24)&0x3fu),
                   (unsigned long)(s->discard[j]>>30));
    }
    if(r.clock_on||r.bridge_touched||r.phy_touched)
        puts("POWER CYCLE before further C790 tests. No DMA configured.");
    return r.result?20:0;
}

/* U5A: report the reservation, guest RAM and both levels of PCIe
 * DMA description. No MMIO access, no buffer access, no DMA writes. */
static int dma_info(uint32_t *resolved)
{
    static const uint32_t marker[]={1}, hi[]={0x10};
    static const uint32_t pcie_reg[]={0x10,0x00120000,0,0x9310};
    static const uint32_t pcie_ranges[]={
        0x02000000,0,0,0x1f,0,0,0x00400000,
        0x43000000,0x10,0,0,0,0x10,0,
        0x03000000,0xff,0xfffff000,0x10,0x00130000,0,0x1000
    };
    static const uint32_t mapping[]={0x1f,0,0xf3000000u,0x00400000u};
    static const uint32_t socmap[]={0x10,0,0xf6000000u,0x02000000u};
    static const uint32_t ranges[]={
        0x10,0,0x43000000,0x10,0,0x10,0,
        0xc0,0x40000000,0x02000000,0,0,0,0x410000,
        0,0,0x02000000,0x10,0,0x10,0
    };
    APTR key,root,mem;
    ULONG n;
    const unsigned char *p;
    uint32_t base=0,size=0,ac=0,sc=0;
    int ok=1;
    key=open_key("/emu68/unicam");
    if(key) { close_key(key); puts("Legacy unicam node present; remove overlay."); ok=0; }
    key=open_key("/emu68");
    puts("/emu68");
    dump_prop(key,"c790-dma-test",0);
    dump_prop(key,"unicam-mem",0);
    dump_prop(key,"vc4-mem",0);
    if(!match_cells(key,"c790-dma-test",marker,1)) ok=0;
    p=property(key,"unicam-mem",&n);
    if(p&&n==8) { base=c790_dma_be32(p); size=c790_dma_be32(p+4); }
    if(!c790_dma_bounds(base,size)) ok=0;
    p=property(key,"vc4-mem",&n);
    if(!p||!c790_dma_other_disjoint(base,p,n)) ok=0;
    close_key(key);
    key=open_key("/emu68/cma@0");
    if(key) {
        puts("/emu68/cma@0"); dump_prop(key,"reg",0);
        p=property(key,"reg",&n);
        if(!p||!c790_dma_other_disjoint(base,p,n)) ok=0;
        close_key(key);
    }
    root=open_key("/");
    p=property(root,"#address-cells",&n);
    if(p&&n==4) ac=c790_dma_be32(p);
    p=property(root,"#size-cells",&n);
    if(p&&n==4) sc=c790_dma_be32(p);
    close_key(root);
    mem=open_key("/memory");
    if(!mem) mem=open_key("/memory@0");
    puts("/memory");
    dump_prop(mem,"reg",0);
    dump_prop(mem,"#address-cells",0);
    dump_prop(mem,"#size-cells",0);
    p=property(mem,"#address-cells",&n);
    if(p&&n==4) ac=c790_dma_be32(p);
    p=property(mem,"#size-cells",&n);
    if(p&&n==4) sc=c790_dma_be32(p);
    p=property(mem,"reg",&n);
    printf("Memory cells: address=%lu size=%lu\n",(unsigned long)ac,(unsigned long)sc);
    if(!c790_dma_memory_disjoint(p,n,ac,sc,base)) ok=0;
    close_key(mem);
    key=open_key("/emu68/bcm2712-mmio");
    if(!match_cells(key,"rp1",mapping,4)||
       !match_cells(key,"soc-axi",socmap,4)) ok=0;
    close_key(key);
    key=open_key("/axi/pcie@1000120000/rp1");
    puts("/axi/pcie@1000120000/rp1");
    dump_prop(key,"dma-ranges",0);
    if(!match_cells(key,"dma-ranges",ranges,21)) ok=0;
    close_key(key);
    key=open_key("/axi/pcie@1000120000");
    puts("/axi/pcie@1000120000");
    dump_prop(key,"reg",0); dump_prop(key,"dma-ranges",0);
    dump_prop(key,"#address-cells",0); dump_prop(key,"#size-cells",0);
    if(!match_cells(key,"reg",pcie_reg,4) ||
       !match_cells(key,"dma-ranges",pcie_ranges,21)) ok=0;
    close_key(key);
    key=open_key("/emu68/bcm2712-xhci");
    puts("/emu68/bcm2712-xhci");
    dump_prop(key,"dma-hi",0);
    if(!match_cells(key,"dma-hi",hi,1)) ok=0;
    close_key(key);
    printf("DMAINFO result=%u base=%08lx size=%08lx\n",
           ok?0:1,(unsigned long)base,(unsigned long)size);
    if(ok) printf("Candidate RP1 address hi=00000010 lo=%08lx; not programmed.\n",
                  (unsigned long)base);
    puts("No MMIO, buffer access or DMA performed.");
    if(resolved) *resolved=ok?base:0;
    return ok?0:20;
}

/* Inventory all live inbound windows, without altering PCIe or CSI.
 * Require the same DT checks as CAPTURE before any MMIO access. */
static int dma_audit(void)
{
    struct c790_pcie_audit a,b;
    uint32_t base;
    unsigned i;
    if(dma_info(&base)) return 20;
    APTR key=open_key("/emu68");
    dump_prop(key,"c790-isolation-test",0);
    puts("Isolation result cells: version/result/base/command-before/disabled/after/DMAC,");
    puts("then before/narrow/restored windows: LO HI REMAP_LO REMAP_HI MISC.");
    dump_prop(key,"c790-isolation-result",0);
    dump_prop(key,"c790-dma-path-test",0);
    puts("DMA path cells: version/result/src/dst/CFG/CHEN/IRQ before;");
    puts("SAR_LO HI DAR_LO HI BLOCK CTL_LO HI CFG_LO HI;");
    puts("IRQ/CHEN at completion, data, guard errors, CHEN/command after.");
    dump_prop(key,"c790-dma-path-result",0);
    dump_prop(key,"c790-aperture-negative",0);
    dump_prop(key,"c790-aperture-negative-result",0);
    dump_prop(key,"c790-boot-preview",0);
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-preview-result",&n);
        if(p && n==48 && c790_dma_be32(p)==1)
            printf("Preview result=%lu src_hash=%08lx dst_hash=%08lx screen=%lux%lu pitch=%lu bytes=%lu rect=%lu,%lu %lux%lu\n",
                (unsigned long)c790_dma_be32(p+4),(unsigned long)c790_dma_be32(p+8),
                (unsigned long)c790_dma_be32(p+12),(unsigned long)c790_dma_be32(p+16),
                (unsigned long)c790_dma_be32(p+20),(unsigned long)c790_dma_be32(p+24),
                (unsigned long)c790_dma_be32(p+28),(unsigned long)c790_dma_be32(p+32),
                (unsigned long)c790_dma_be32(p+36),(unsigned long)c790_dma_be32(p+40),
                (unsigned long)c790_dma_be32(p+44));
    }
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-preview-perf",&n);
        if(p && n==20 && c790_dma_be32(p)==1)
            printf("Preview timing: sequence_max_draw_us=%lu sequence_max_verify_us=%lu final_draw_us=%lu final_verify_us=%lu\n",
                (unsigned long)c790_dma_be32(p+4),(unsigned long)c790_dma_be32(p+8),
                (unsigned long)c790_dma_be32(p+12),(unsigned long)c790_dma_be32(p+16));
    }
    dump_prop(key,"c790-boot-live",0);
    dump_prop(key,"c790-boot-pipeline",0);
    dump_prop(key,"c790-boot-endurance",0);
    dump_prop(key,"c790-boot-fullres",0);
    dump_prop(key,"c790-boot-rearm-sweep",0);
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-rearm-sweep-result",&n);
        if(p && n==8+6*36 && c790_dma_be32(p)==1) {
            printf("REARM_SWEEP complete=%lu\n",(unsigned long)c790_dma_be32(p+4));
            for(unsigned i=0;i<6;++i) {
                const unsigned char *q=p+8+i*36;
                printf("REARM_BIN index=%u delay_us=%lu count=%lu gap_sum_us=%lu gap_min_us=%lu gap_max_us=%lu rearm_min_us=%lu rearm_max_us=%lu rearm_sum_us=%lu fast=%lu\n",
                    i,(unsigned long)c790_dma_be32(q),(unsigned long)c790_dma_be32(q+4),
                    (unsigned long)c790_dma_be32(q+8),(unsigned long)c790_dma_be32(q+12),
                    (unsigned long)c790_dma_be32(q+16),(unsigned long)c790_dma_be32(q+20),
                    (unsigned long)c790_dma_be32(q+24),(unsigned long)c790_dma_be32(q+28),
                    (unsigned long)c790_dma_be32(q+32));
            }
        }
    }
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-live-result",&n);
        if(p && n==60 && c790_dma_be32(p)==1)
            printf("Live result=%lu attempted=%lu shown=%lu size=%lux%lu transitions_including_first=%lu max_copy_us=%lu max_draw_us=%lu max_total_us=%lu last_source=%08lx last_dest=%08lx verify_us=%lu screen=%lux%lu\n",
                (unsigned long)c790_dma_be32(p+4),(unsigned long)c790_dma_be32(p+8),
                (unsigned long)c790_dma_be32(p+12),(unsigned long)c790_dma_be32(p+16),
                (unsigned long)c790_dma_be32(p+20),(unsigned long)c790_dma_be32(p+24),
                (unsigned long)c790_dma_be32(p+28),(unsigned long)c790_dma_be32(p+32),
                (unsigned long)c790_dma_be32(p+36),(unsigned long)c790_dma_be32(p+40),
                (unsigned long)c790_dma_be32(p+44),(unsigned long)c790_dma_be32(p+48),
                (unsigned long)c790_dma_be32(p+52),(unsigned long)c790_dma_be32(p+56));
    }
    dump_prop(key,"c790-boot-sequence",0);
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-sequence-result",&n);
        if(p && n==44 && c790_dma_be32(p)==1)
            printf("Sequence result=%lu captured=%lu shown=%lu size=%lux%lu transitions_including_first=%lu max_copy_us=%lu max_blit_us=%lu first=%08lx last=%08lx\n",
                (unsigned long)c790_dma_be32(p+4),(unsigned long)c790_dma_be32(p+8),
                (unsigned long)c790_dma_be32(p+12),(unsigned long)c790_dma_be32(p+16),
                (unsigned long)c790_dma_be32(p+20),(unsigned long)c790_dma_be32(p+24),
                (unsigned long)c790_dma_be32(p+28),(unsigned long)c790_dma_be32(p+32),
                (unsigned long)c790_dma_be32(p+36),(unsigned long)c790_dma_be32(p+40));
    }
    dump_prop(key,"c790-boot-restart-pair",0);
    dump_prop(key,"c790-boot-restart-pair-result",0);
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-restart-pair-result",&n);
        if(p && n==76 && c790_dma_be32(p)==1) {
            static const char *names[]={"version","result","backup","prepared",
                "queued","ack","polls","status","debug_before","debug_after",
                "end_lo","end_hi","lines","rows","changed","hash","tail","kind","restored"};
            for(unsigned i=0;i<19;++i)
                printf("RESTART PAIR %s=%08lx\n",names[i],
                    (unsigned long)c790_dma_be32(p+4*i));
        }
    }
    dump_prop(key,"c790-boot-restart-capture",0);
    dump_prop(key,"c790-boot-restart-capture-result",0);
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-restart-capture-result",&n);
        if(p && n==100 && c790_dma_be32(p)==1) {
            static const char *names[]={"version","result","backup","prepared",
                "bme_attempted","ack","muted","stopped","polls","status",
                "debug_before","debug_after","end_lo","end_hi","lines","rows",
                "changed","hash","tail","slot1_hash","guards","restored",
                "command","final_debug","master_kind"};
            for(unsigned i=0;i<25;++i)
                printf("RESTART CAPTURE %s=%08lx\n",names[i],
                    (unsigned long)c790_dma_be32(p+4*i));
        }
    }
    dump_prop(key,"c790-boot-restart",0);
    dump_prop(key,"c790-boot-restart-result",0);
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-restart-result",&n);
        if(p && n==244 && c790_dma_be32(p)==1) {
            printf("Restart result=%lu attempted=%lu armed=%lu stopped=%lu CMD=%08lx expected=%08lx:%08lx idle_kind=%lu active_kind=%lu guards=%lu\n",
                (unsigned long)c790_dma_be32(p+4),(unsigned long)c790_dma_be32(p+8),
                (unsigned long)c790_dma_be32(p+12),(unsigned long)c790_dma_be32(p+16),
                (unsigned long)c790_dma_be32(p+20),(unsigned long)c790_dma_be32(p+28),
                (unsigned long)c790_dma_be32(p+24),(unsigned long)c790_dma_be32(p+32),
                (unsigned long)c790_dma_be32(p+36),(unsigned long)c790_dma_be32(p+48));
            static const char *names[]={"INITIAL","IDLE","ACTIVE","FINAL"};
            for(unsigned i=0;i<4;++i) {
                const unsigned char *q=p+52+48*i;
                printf("RESTART %s CTRL=%08lx ADDR=%08lx:%08lx LEN=%08lx STRIDE=%08lx SIZE=%08lx STATUS=%08lx DEBUG=%08lx\n",
                    names[i],(unsigned long)c790_dma_be32(q),
                    (unsigned long)c790_dma_be32(q+8),(unsigned long)c790_dma_be32(q+4),
                    (unsigned long)c790_dma_be32(q+12),(unsigned long)c790_dma_be32(q+16),
                    (unsigned long)c790_dma_be32(q+20),(unsigned long)c790_dma_be32(q+24),
                    (unsigned long)c790_dma_be32(q+28));
            }
        }
    }
    dump_prop(key,"c790-boot-native-early",0);
    {
        ULONG n=0;
        const unsigned char *v=property(key,"c790-native-full-result",&n);
        if(v && n==40 && c790_dma_be32(v)==1)
            printf("Native full result=%lu drawn=%lu skipped=%lu max_draw_us=%lu max_total_us=%lu changes=%lu last_hash=%08lx screen=%lux%lu\n",
                (unsigned long)c790_dma_be32(v+4),(unsigned long)c790_dma_be32(v+8),
                (unsigned long)c790_dma_be32(v+12),(unsigned long)c790_dma_be32(v+16),
                (unsigned long)c790_dma_be32(v+20),(unsigned long)c790_dma_be32(v+24),
                (unsigned long)c790_dma_be32(v+28),(unsigned long)c790_dma_be32(v+32),
                (unsigned long)c790_dma_be32(v+36));
    }
    {
        ULONG n=0;
        const unsigned char *v=property(key,"c790-native-half-result",&n);
        if(v && ((n==32 && c790_dma_be32(v)==1) || (n==64 && c790_dma_be32(v)==2)))
            printf("Native half result=%lu drawn=%lu max_draw_us=%lu changes=%lu last_hash=%08lx screen=%lux%lu\n",
                (unsigned long)c790_dma_be32(v+4),(unsigned long)c790_dma_be32(v+8),
                (unsigned long)c790_dma_be32(v+12),(unsigned long)c790_dma_be32(v+16),
                (unsigned long)c790_dma_be32(v+20),(unsigned long)c790_dma_be32(v+24),
                (unsigned long)c790_dma_be32(v+28));
        if(v && n==64 && c790_dma_be32(v)==2) {
            for(unsigned i=0;i<2;++i) {
                const unsigned char *t=v+32+12*i;
                unsigned long count=c790_dma_be32(t);
                printf("Copy %s count=%lu avg_us=%lu max_us=%lu\n",
                    i?"grouped":"reference",count,
                    count?(unsigned long)c790_dma_be32(t+4)/count:0ul,
                    (unsigned long)c790_dma_be32(t+8));
            }
            printf("Copy fallback=%lu final_us=%lu\n",
                (unsigned long)c790_dma_be32(v+56),(unsigned long)c790_dma_be32(v+60));
        }
    }
    {
        ULONG n=0;
        const unsigned char *v=property(key,"c790-native-view-result",&n);
        if(v && n==32 && c790_dma_be32(v)==1)
            printf("Native view result=%lu drawn=%lu verified=%lu max_draw_us=%lu max_verify_us=%lu screen=%lux%lu\n",
                (unsigned long)c790_dma_be32(v+4),(unsigned long)c790_dma_be32(v+8),
                (unsigned long)c790_dma_be32(v+12),(unsigned long)c790_dma_be32(v+16),
                (unsigned long)c790_dma_be32(v+20),(unsigned long)c790_dma_be32(v+24),
                (unsigned long)c790_dma_be32(v+28));
    }
    {
        ULONG n=0;
        const unsigned char *v=property(key,"c790-native-copy-result",&n);
        if(v && n==28 && c790_dma_be32(v)==1)
            printf("Native copy result=%lu copies=%lu max_us=%lu hash=%08lx/%08lx verified=%lu\n",
                (unsigned long)c790_dma_be32(v+4),(unsigned long)c790_dma_be32(v+8),
                (unsigned long)c790_dma_be32(v+12),(unsigned long)c790_dma_be32(v+16),
                (unsigned long)c790_dma_be32(v+20),(unsigned long)c790_dma_be32(v+24));
    }
    dump_prop(key,"c790-boot-frame",0);
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-frame-result",&n);
        struct c790_frame_report r;
        dump_prop(key,"c790-boot-frame-result",0);
        if(c790_frame_decode(p,n,&r)) {
            printf("Boot frame result=%lu PHY=%lu %lux%lu stride=%lu BME=%lu zero_address=%lu\n",
                (unsigned long)r.result,(unsigned long)r.phy_result,
                (unsigned long)r.width,(unsigned long)r.height,(unsigned long)r.stride,
                (unsigned long)r.bme_armed,(unsigned long)r.zero_address);
            printf("CSI status=%08lx ACK=%lu stopped=%lu muted=%lu polls=%lu\n",
                (unsigned long)r.status,(unsigned long)r.ack,(unsigned long)r.stopped,
                (unsigned long)r.muted,(unsigned long)r.polls);
            printf("Frame changed_words=%lu guard_errors=%lu hash=%08lx\n",
                (unsigned long)r.changed,(unsigned long)r.guards,(unsigned long)r.hash);
            printf("First frame status=%08lx debug=%08lx id=%08lx ACK=%lu changed=%lu rows=%lu hash=%08lx tail_words=%lu\n",
                (unsigned long)r.first_status,(unsigned long)r.first_debug,(unsigned long)r.first_id,
                (unsigned long)r.first_ack,(unsigned long)r.first_changed,(unsigned long)r.first_rows,
                (unsigned long)r.first_hash,(unsigned long)r.first_tail_changed);
            printf("Second frame attempted=%lu armed=%lu rows=%lu/%lu tail_words=%lu\n",
                (unsigned long)r.second_attempted,(unsigned long)r.second_armed,
                (unsigned long)r.second_rows,(unsigned long)r.height,(unsigned long)r.second_tail_changed);
            printf("First end=%08lx:%08lx second read=%08lx:%08lx length=%08lx stride=%08lx kind=%lu\n",
                (unsigned long)r.first_end_hi,(unsigned long)r.first_end_lo,
                (unsigned long)r.active_hi,(unsigned long)r.active_lo,
                (unsigned long)r.second_length_read,(unsigned long)r.second_stride_read,
                (unsigned long)r.second_address_kind);
            printf("Burst completed=%lu attempted=%lu stage=%lu fault=%lu\n",
                (unsigned long)r.burst_count,(unsigned long)r.burst_attempt,
                (unsigned long)r.burst_stage,(unsigned long)r.burst_fault);
            printf("Rapid target=%lu report_version=%lu\n",
                (unsigned long)c790_run_target(r.version),(unsigned long)r.version);
            printf("Rapid prepared=%lu attempted=%lu completed=%lu fault=%lu elapsed_us=%lu min_gap_us=%lu max_gap_us=%lu\n",
                (unsigned long)r.run_prepared,(unsigned long)r.run_attempt,(unsigned long)r.run_completed,
                (unsigned long)r.run_fault,(unsigned long)r.run_elapsed_us,
                (unsigned long)r.run_min_gap_us,(unsigned long)r.run_max_gap_us);
            printf("Cadence first_ack_us=%lu max_rearm_us=%lu gap_sum_us=%lu gaps_le25ms=%lu le50ms=%lu over50ms=%lu\n",
                (unsigned long)r.run_first_ack_us,(unsigned long)r.run_max_rearm_us,
                (unsigned long)r.run_gap_sum_us,(unsigned long)r.run_gap_le25,
                (unsigned long)r.run_gap_le50,(unsigned long)r.run_gap_over50);
            printf("Rapid debug=%08lx->%08lx end=%08lx:%08lx slot0 rows=%lu changed=%lu hash=%08lx\n",
                (unsigned long)r.run_first_debug,(unsigned long)r.run_last_debug,
                (unsigned long)r.run_last_hi,(unsigned long)r.run_last_lo,
                (unsigned long)r.run_slot0_rows,(unsigned long)r.run_slot0_changed,
                (unsigned long)r.run_slot0_hash);
            for(unsigned i=0;i<C790_BURST_FRAMES;++i) {
                const struct c790_burst_entry *e=&r.burst[i];
                printf("Frame %lu slot=%lu status=%08lx debug=%08lx id=%08lx rows=%lu changed=%lu hash=%08lx tail=%lu\n",
                    (unsigned long)i+1,(unsigned long)(i&1),
                    (unsigned long)e->status,(unsigned long)e->debug,(unsigned long)e->id,
                    (unsigned long)e->rows,(unsigned long)e->changed,(unsigned long)e->hash,
                    (unsigned long)e->tail);
            }
        }
    }
    {
        ULONG n;
        const unsigned char *p=property(key,"c790-aperture-negative-result",&n);
        if(p && n==88 && c790_dma_be32(p)==1)
            printf("Negative aperture result=%lu data=%08lx guard errors=%lu\n",
                (unsigned long)c790_dma_be32(p+4),
                (unsigned long)c790_dma_be32(p+72),
                (unsigned long)c790_dma_be32(p+76));
    }
    puts("Boot layout cells: version/failure-mask/memory-bytes/VC-bytes/CMA-bytes;");
    puts("PPC property/flag; memory[8], VC[2], CMA[2].");
    dump_prop(key,"c790-dma-path-layout",0);
    {
        ULONG n;
        const unsigned char *layout=property(key,"c790-dma-path-layout",&n);
        if (!layout || n != 76 || c790_dma_be32(layout)!=1)
            puts("Boot layout evidence unavailable (check installed kernel).");
        else {
            uint32_t mask=c790_dma_be32(layout+4);
            printf("Boot layout failure mask=%08lx\n",(unsigned long)mask);
            if(mask==0xffffffffu) puts("Boot layout gate not reached.");
            else if(!mask) puts("Boot layout gate passed.");
            else {
                if(mask&1u) puts("Rejected: guest memory layout.");
                if(mask&2u) puts("Rejected: VC reservation.");
                if(mask&4u) puts("Rejected: CMA reservation.");
                if(mask&8u) puts("Rejected: PPC enabled.");
            }
        }
    }
    {
        static const uint32_t marker[] = {1};
        ULONG n;
        const unsigned char *result = property(key,"c790-dma-path-result",&n);
        if (!match_cells(key,"c790-dma-path-test",marker,1))
            puts("DMA path test NOT REQUESTED (overlay missing or invalid).");
        else if (!result || n != 88 || c790_dma_be32(result) != 1)
            puts("DMA path result unavailable (check kernel and boot prerequisites).");
        else
            printf("DMA path result=%lu\n",(unsigned long)c790_dma_be32(result+4));
    }
    {
        static const unsigned offsets[]={0x100,0x104,0x108,0x10c,
            0x110,0x114,0x118,0x11c,0x120,0x124,0x128,0x12c,
            0x180,0x184,0x190,0x194};
        static const char *steps[]={"not reached","controller CFG",
            "descriptor registers","pre-BME idle","pre-BME aperture",
            "BME command","post-BME idle","post-BME aperture","armed"};
        ULONG n;
        const unsigned char *p=property(key,"c790-dma-path-prearm",&n);
        if(!p || n!=212 || (c790_dma_be32(p)!=1 && c790_dma_be32(p)!=2))
            puts("DMA pre-arm evidence unavailable.");
        else {
            uint32_t stage=c790_dma_be32(p+4), mask=c790_dma_be32(p+8);
            printf("DMA pre-arm stage=%lu (%s) mismatch=%08lx CFG=%08lx BME_CMD=%08lx\n",
                (unsigned long)stage,stage<9?steps[stage]:"unknown",
                (unsigned long)mask,(unsigned long)c790_dma_be32(p+12),
                (unsigned long)c790_dma_be32(p+16));
            if(stage>=2) {
                puts("Offset  Saved     Expected  Actual");
                for(unsigned j=0;j<16;++j) {
                    if(c790_dma_be32(p)==2 && (j==13 || j==15)) {
                        printf("%04lx    not accessed (32-bit interrupt register)\n",
                               (unsigned long)offsets[j]);
                        continue;
                    }
                    printf("%04lx    %08lx  %08lx  %08lx %s\n",
                        (unsigned long)offsets[j],
                        (unsigned long)c790_dma_be32(p+20+4*j),
                        (unsigned long)c790_dma_be32(p+84+4*j),
                        (unsigned long)c790_dma_be32(p+148+4*j),
                        mask&(1u<<j)?"MISMATCH":"");
                }
            }
        }
    }
    dump_prop(key,"c790-boot-preflight",0);
    {
        static const uint32_t marker[]={1};
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-preflight-result",&n);
        if(match_cells(key,"c790-boot-preflight",marker,1)) {
            if(!p || n!=116 || c790_dma_be32(p)!=1)
                puts("Boot CSI preflight evidence unavailable.");
            else {
                static const char *names[]={
                    "version","result","command_before","command_after",
                    "sys_ctrl","sys_div","sys_sel","mipi_ctrl","mipi_div","mipi_sel",
                    "i2c_result","id","i2c_touched","i2c_restored","i2c_raw","i2c_abort",
                    "rx_result","rx_touched","rx_restored","mux_before","mux_after",
                    "clock_active","clock_after","phy_version","irq_enable",
                    "channel0","channel1","channel2","channel3"};
                puts("Boot CSI preflight:");
                for(unsigned j=0;j<29;++j)
                    printf("  %s=%08lx\n",names[j],(unsigned long)c790_dma_be32(p+4*j));
            }
        }
    }
    dump_prop(key,"c790-boot-latch",0);
    {
        static const uint32_t marker[]={1};
        ULONG n;
        const unsigned char *p=property(key,"c790-boot-latch-result",&n);
        if(match_cells(key,"c790-boot-latch",marker,1)) {
            if(!p || n!=216 || c790_dma_be32(p)!=1)
                puts("Boot CSI latch evidence unavailable.");
            else {
                static const char *names[]={
                    "version","result","command_before","command_after",
                    "init_result","init_reg","init_completed","phy_result","phy_touched","muted",
                    "expected_lo","expected_hi","active_lo","active_hi","active_ctrl",
                    "idle_lo","idle_hi","idle_ctrl","zero_idle","armed","stopped","stop_ctrl",
                    "quiet_samples"};
                puts("Boot CSI latch (no new DMA transfer):");
                for(unsigned j=0;j<23;++j)
                    printf("  %s=%08lx\n",names[j],(unsigned long)c790_dma_be32(p+4*j));
                for(unsigned j=0;j<6;++j)
                    printf("  programmed[%u]=%08lx\n",j,(unsigned long)c790_dma_be32(p+4*(23+j)));
                for(unsigned j=0;j<3;++j) {
                    printf("  quiet[%u]:",j);
                    for(unsigned k=0;k<7;++k)
                        printf(" %08lx",(unsigned long)c790_dma_be32(p+4*(29+j*7+k)));
                    putchar('\n');
                }
                printf("  input link=%08lx VI=%08lx width=%lu height=%lu\n",
                    (unsigned long)c790_dma_be32(p+200),(unsigned long)c790_dma_be32(p+204),
                    (unsigned long)c790_dma_be32(p+208),(unsigned long)c790_dma_be32(p+212));
            }
        }
    }
    close_key(key);
    c790_pcie_audit_read(&a,read_le32);
    c790_pcie_audit_read(&b,read_le32);
    printf("PCIE2 MISC=%08lx STATUS=%08lx REV=%08lx UBUS=%08lx\n",
           (unsigned long)a.misc,(unsigned long)a.status,
           (unsigned long)a.revision,(unsigned long)a.ubus);
    for(i=0;i<C790_PCIE_BARS;++i) {
        const struct c790_pcie_bar *r=&a.bar[i];
        uint64_t size=c790_pcie_bar_size(r->lo);
        unsigned enc=r->lo&31u;
        printf("BAR%lu CFG=%08lx:%08lx REMAP=%08lx:%08lx "
               "SIZE=%08lx:%08lx ENC=%lu %s REMAP_EN=%u\n",
               (unsigned long)(i+1),(unsigned long)r->hi,(unsigned long)r->lo,
               (unsigned long)r->remap_hi,(unsigned long)r->remap_lo,
               (unsigned long)(size>>32),(unsigned long)(uint32_t)size,
               (unsigned long)enc,!enc?"disabled":size?"configured":"unknown",
               (unsigned)(r->remap_lo&1u));
    }
    printf("CAPTURE_RESERVATION=%08lx LENGTH=%08lx\n",
           (unsigned long)base,(unsigned long)C790_DMA_SIZE);
    printf("DMAAUDIT stable=%u link=%u; read-only, no DMA authorization.\n",
           (unsigned)c790_pcie_audit_same(&a,&b),
           (unsigned)((a.status&0x30u)==0x30u));
    return c790_pcie_audit_same(&a,&b)&&(a.status&0x30u)==0x30u?0:20;
}

/* Only read the reserved slots after the complete boot containment,
 * stop and restoration proof. No guest-runtime device writes. */
static int validated_boot_frame(uint32_t *base,struct c790_frame_report *r)
{
    ULONG n;
    const unsigned char *p;
    const uint32_t marker[]={1};
    if(dma_info(base) || *base!=0x3b000000u) return 0;
    APTR key=open_key("/emu68");
    int ok=match_cells(key,"c790-boot-frame",marker,1);
    p=property(key,"c790-boot-frame-result",&n);
    ok=ok && c790_frame_decode(p,n,r) && c790_frame_export_ok(r);
    p=property(key,"c790-aperture-negative-result",&n);
    ok=ok && p && n==88 && c790_dma_be32(p)==1 && c790_dma_be32(p+4)==9;
    p=property(key,"c790-isolation-result",&n);
    ok=ok && p && n==88 && c790_dma_be32(p)==1 && !c790_dma_be32(p+4) &&
        c790_dma_be32(p+12)==c790_dma_be32(p+20) && !memcmp(p+28,p+68,20);
    close_key(key);
    return ok;
}
static int runtime_audit(void)
{
    uint32_t base;
    struct c790_frame_report r;
    struct c790_pcie_audit a,b,c;
    if(!validated_boot_frame(&base,&r)) {
        puts("RUNTIMEAUDIT: no validated stopped boot capture; no slot access.");
        return 20;
    }
    c790_pcie_audit_read(&a,read_le32);
    c790_pcie_audit_read(&b,read_le32);
    if(!c790_runtime_mapping_ok(&a,&b)) {
        puts("RUNTIMEAUDIT: shared RP1 mapping mismatch; no slot access.");
        return 20;
    }
    uint32_t h0=c790_runtime_slot_hash(
        (const volatile uint8_t *)(uintptr_t)(base+C790_CAP_OFF),C790_FRAME_SLOT_LEN);
    uint32_t h1=c790_runtime_slot_hash(
        (const volatile uint8_t *)(uintptr_t)(base+C790_FRAME_SLOT2_OFF),C790_FRAME_SLOT_LEN);
    c790_pcie_audit_read(&c,read_le32);
    int ok=c790_runtime_mapping_ok(&a,&c) && h0==r.run_slot0_hash && h1==r.hash;
    printf("RUNTIMEAUDIT mapping=%u slot0=%08lx expected=%08lx slot1=%08lx expected=%08lx result=%u\n",
        (unsigned)c790_runtime_mapping_ok(&a,&c),
        (unsigned long)h0,(unsigned long)r.run_slot0_hash,
        (unsigned long)h1,(unsigned long)r.hash,ok?0u:1u);
    puts("Read-only stopped-slot audit; shared runtime DMA and display ownership not authorized.");
    return ok?0:20;
}
static int export_boot_frame(void)
{
    uint32_t base;
    struct c790_frame_report r;
    if(!validated_boot_frame(&base,&r)) {
        puts("No validated boot frame; no RAM read or raw file."); return 20;
    }
    const volatile unsigned char *buf=(const volatile unsigned char *)(uintptr_t)
        (base+C790_FRAME_SLOT2_OFF);
    if(c790_runtime_slot_hash(buf,C790_FRAME_SLOT_LEN)!=r.hash) {
        puts("Boot frame hash changed; no raw output."); return 20;
    }
    FILE *f=fopen("RetroNFS:Pistorm/CM5-U9B.raw","wb");
    if(!f) { puts("Cannot open raw output."); return 20; }
    unsigned count=(unsigned)fwrite((const void *)(uintptr_t)(base+C790_FRAME_SLOT2_OFF),
                                      1,C790_FRAME_SLOT_LEN,f);
    if(fclose(f)!=0 || count!=C790_FRAME_SLOT_LEN) {
        puts("Raw output incomplete."); return 20;
    }
    puts("Verified boot capture saved to RetroNFS:Pistorm/CM5-U9B.raw.");
    puts("Capture memory order: BGR888; raw bytes unchanged.");
    return 0;
}

/* U10A uses only the stopped, boot-qualified receiver and one slot.
 * The other slot and all reservation guards must remain unchanged.
 * No global PCIe configuration writes or display access. */
static struct c790_pcie_audit rt_mapping;
static struct c790_frame_report rt_boot;
static uint32_t rt_base;
static int rt_mapping_ok(void)
{
    struct c790_pcie_audit a;
    c790_pcie_audit_read(&a,read_le32);
    return c790_runtime_mapping_ok(&rt_mapping,&a);
}
static uint32_t rt_hash(unsigned off)
{
    return c790_runtime_slot_hash((const volatile uint8_t *)(uintptr_t)
        (rt_base+off),C790_FRAME_SLOT_LEN);
}
/* A deliberate single-word consumption marker outside both slots. */
#define C790_RT_USED 0x55313041u
static unsigned rt_guards_pair(unsigned used,unsigned scratch,unsigned scratch2)
{
    if(!c790_present_extents(scratch,scratch2)) return 1;
    unsigned bad=0;
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4) {
        if((i>=C790_CAP_OFF && i<C790_CAP_OFF+C790_FRAME_SLOT_LEN) ||
           (i>=C790_FRAME_SLOT2_OFF && i<C790_FRAME_SLOT2_OFF+C790_FRAME_SLOT_LEN) ||
           c790_present_scratch_word(i,scratch,scratch2))
            continue;
        if(read_le32(rt_base+i)!=(i==0 && used?C790_RT_USED:C790_CAP_FILL)) ++bad;
    }
    return bad;
}
static unsigned rt_guards_except(unsigned used,unsigned scratch)
{
    return rt_guards_pair(used,scratch,0);
}
static unsigned rt_guards(unsigned used)
{
    return rt_guards_except(used,0);
}
/* Only DISPLAYOVERLAP sets this scoped observer, while the private PAL
 * screen and selected A list are alive. All ordinary restart commands
 * retain their original mapping and zero-scratch guards. */
static struct c790_present_watch *rt_overlap_watch;
static int rt_restart_mapping(void)
{
    if(!rt_mapping_ok()) return 0;
    if(!rt_overlap_watch) return 1;
    const unsigned active=read_le32(C790_CSI+0x28u)==C790_CH_ACTIVE;
    const uint32_t debug=read_le32(C790_CSI+0x38u);
    return c790_present_watch_sample(rt_overlap_watch,active,debug);
}
static unsigned rt_restart_guards(unsigned used)
{
    if(!rt_overlap_watch) return rt_guards(used);
    /* A is the only permitted non-fill scratch extent, and must still
     * contain the exact immutable gray image. B remains a guard. */
    if(!rt_restart_mapping() || !c790_present_gray(rt_overlap_watch->io)) return 1;
    const unsigned bad=rt_guards_except(used,C790_OVERLAP_BYTES);
    if(!rt_restart_mapping()) return bad?bad:1u;
    return bad;
}
static int stage_memory_except(unsigned scratch)
{
    uint32_t h0=rt_hash(C790_CAP_OFF),h1=rt_hash(C790_FRAME_SLOT2_OFF);
    unsigned guards=rt_guards_except(0,scratch);
    printf("STAGE_MEMORY slot0=%08lx slot1=%08lx guards=%u scratch_bytes=%u\n",
        (unsigned long)h0,(unsigned long)h1,guards,scratch);
    return h0==rt_boot.run_slot0_hash && h1==rt_boot.hash && !guards;
}
static int stage_memory_ok(void)
{
    return stage_memory_except(0);
}
static int restart_save_raw(const char *path,unsigned off)
{
    /* Save locally: the U11C hardware capture passed all DMA checks,
     * but opening the NFS output failed. Do not mix capture success
     * with network export; let AmigaDOS Copy transfer a closed file. */
    FILE *f=fopen(path,"wb");
    if(!f) {
        printf("RAW_OPEN failed path=%s errno=%d; cold power-cycle.\n",path,errno);
        return 20;
    }
    unsigned n=(unsigned)fwrite((const void *)(uintptr_t)(rt_base+off),
                                1,C790_FRAME_SLOT_LEN,f);
    int write_error=ferror(f),write_errno=write_error?errno:0;
    int close_result=fclose(f),close_errno=close_result?errno:0;
    if(write_error || close_result || n!=C790_FRAME_SLOT_LEN) {
        printf("RAW_WRITE failed bytes=%lu expected=%lu write_error=%d errno=%d close=%d close_errno=%d\n",
            (unsigned long)n,(unsigned long)C790_FRAME_SLOT_LEN,
            write_error,write_errno,close_result,close_errno);
        remove(path);
        puts("Incomplete local output; cold power-cycle.");
        return 20;
    }
    printf("RAW_SAVED path=%s bytes=%lu; copy before cold power-cycle.\n",
        path,(unsigned long)n);
    return 0;
}
static int rt_prepare_pair_memory(void);
static int rt_prepare_memory(void);
static int restart_copy_slot0(void *context)
{
    uint8_t *raw=context;
    const volatile uint8_t *slot=(const volatile uint8_t *)(uintptr_t)
        (rt_base+C790_CAP_OFF);
    for(size_t i=0;i<C790_FRAME_SLOT_LEN;++i) raw[i]=slot[i];
    return 1;
}
static int restart_drain_slot(void *context,unsigned frame,unsigned slot)
{
    if(!context || frame<2 || frame>C790_LIVE_RUN_FRAMES ||
       slot!=((frame-1u)&1u)) return 0;
    uint8_t *raw=(uint8_t *)context+(frame-2u)*C790_FRAME_SLOT_LEN;
    const volatile uint8_t *source=(const volatile uint8_t *)(uintptr_t)
        (rt_base+(slot?C790_FRAME_SLOT2_OFF:C790_CAP_OFF));
    for(size_t i=0;i<C790_FRAME_SLOT_LEN;++i) raw[i]=source[i];
    return 1;
}
struct restart_draw_context {
    uint8_t *raw,*rgb;
    unsigned width,height,count,rolling,timing_valid,word_copy,word_copies,verified_copies,converted_copies,painted_copies;
    size_t rgb_size;
    uint32_t plotted[C790_LIVE_LONG_FRAMES-1u],hash[C790_LIVE_LONG_FRAMES-1u];
    uint32_t capture_ticks,copy_ticks,draw_ticks;
    struct MsgPort *timer_port;
    struct timerequest *timer_req;
    unsigned compact_poll,phase_poll,phase_samples,phase_line_missing,phase_pointer_missing;
    unsigned clock_requested,clock_open,clock_valid,short_poll,poll_sleeps,early_queue,quick_poll,spin_poll,spin_bursts,edge_poll;
    uint32_t clock_rate;
    struct c790_clock_stats clock_run,clock_copy,clock_convert,clock_paint,clock_wait,clock_handoff,clock_verify;
    struct c790_clock_stats clock_ack_gap,clock_rearm;
    struct c790_clock_sample poll_start,previous_ack,raw_ack,run_start;
    struct c790_clock_stats clock_raw_check,clock_raw_rearm;
    struct c790_clock_sample queue_time,first_line,first_pointer;
    struct c790_clock_stats clock_queue_line,clock_line_ack,clock_queue_pointer,clock_pointer_ack;
};
/* ReadEClock, timer.device V36, LVO -60. No asynchronous timer
 * requests, no timer resource register access or global TimerBase. */
static struct c790_clock_sample restart_clock_read(struct restart_draw_context *d)
{
    struct EClockVal v={0};
    struct c790_clock_sample s={0};
    if(!d || !d->clock_open || !d->clock_valid) return s;
    register APTR base __asm("a6")=d->timer_req->tr_node.io_Device;
    register struct EClockVal *a0 __asm("a0")=&v;
    register ULONG d0 __asm("d0");
    __asm volatile("jsr -60(a6)" : "=r"(d0), "+r"(a0) : "r"(base)
                   : "d1","a1","cc","memory");
    s.hi=v.ev_hi;s.lo=v.ev_lo;s.rate=d0;
    return s;
}
static void restart_clock_close(struct restart_draw_context *d)
{
    if(d->clock_open) CloseDevice((struct IORequest *)d->timer_req);
    if(d->timer_req) DeleteIORequest((struct IORequest *)d->timer_req);
    if(d->timer_port) DeleteMsgPort(d->timer_port);
    d->clock_open=0;d->timer_req=NULL;d->timer_port=NULL;
}
static void restart_clock_open(struct restart_draw_context *d)
{
    d->clock_requested=1;
    d->timer_port=CreateMsgPort();
    if(!d->timer_port) goto fail;
    d->timer_req=(struct timerequest *)CreateIORequest(d->timer_port,sizeof *d->timer_req);
    if(!d->timer_req || OpenDevice(TIMERNAME,d->short_poll?UNIT_MICROHZ:UNIT_VBLANK,
         (struct IORequest *)d->timer_req,0)) goto fail;
    d->clock_open=1;
    if(d->timer_req->tr_node.io_Device->dd_Library.lib_Version<36) goto fail;
    d->clock_valid=1;
    struct c790_clock_sample s=restart_clock_read(d);
    if(!s.rate || s.rate>UINT32_MAX/600u) goto fail;
    d->clock_rate=s.rate;
    return;
fail:
    d->clock_valid=0;
    restart_clock_close(d);
}
static void restart_clock_end(struct restart_draw_context *d,
    struct c790_clock_sample start,struct c790_clock_stats *stats)
{
    if(d->clock_valid && !c790_clock_add(stats,start,restart_clock_read(d),d->clock_rate))
        d->clock_valid=0;
}
static int restart_poll_us(void *context,unsigned poll,unsigned us)
{
    struct restart_draw_context *d=context;
    if(!d->clock_valid || !d->clock_open) return 0;
    if(poll==1) {
        d->poll_start=restart_clock_read(d);
        return d->poll_start.rate==d->clock_rate;
    }
    if(!c790_clock_within_poll(d->poll_start,restart_clock_read(d),d->clock_rate))
        return 0;
    /* This private request is used synchronously and never remains pending.
     * Do not change bridge delays or the decoder's one-shot DMA protocol. */
    d->timer_req->tr_node.io_Command=TR_ADDREQUEST;
    d->timer_req->tr_node.io_Flags=0;
    d->timer_req->tr_time.tv_secs=0;
    d->timer_req->tr_time.tv_micro=us;
    ++d->poll_sleeps;
    if(DoIO((struct IORequest *)d->timer_req)) return 0;
    return c790_clock_within_poll(d->poll_start,restart_clock_read(d),d->clock_rate);
}
static int restart_short_poll(void *context,unsigned poll)
{
    return restart_poll_us(context,poll,1000);
}
static int restart_quick_poll(void *context,unsigned poll)
{
    return restart_poll_us(context,poll,250);
}
/* No task-switch or synchronous timer sleep in the completion path.
 * Every burst still goes through the full mapping and error checks.
 * Independent finite burst cap in c790_live_wait_policy even if clock stalls. */
static int restart_spin_poll(void *context,unsigned poll)
{
    struct restart_draw_context *d=context;
    if(!d->clock_valid || !d->clock_open) return 0;
    struct c790_clock_sample now=restart_clock_read(d);
    ++d->spin_bursts;
    if(poll==1) {
        d->poll_start=now;
        if(d->count==C790_LIVE_SUSTAINED_FRAMES &&
           !c790_clock_within_sustained(d->run_start,now,d->clock_rate)) return 0;
    }
    return c790_clock_within_poll(d->poll_start,now,d->clock_rate);
}
static int restart_observed(void *context)
{
    struct restart_draw_context *d=context;
    d->raw_ack=restart_clock_read(d);
    return c790_clock_within_poll(d->poll_start,d->raw_ack,d->clock_rate);
}
static int restart_short_poll_finish(void *context)
{
    struct restart_draw_context *d=context;
    struct c790_clock_sample now=restart_clock_read(d);
    if(!c790_clock_within_poll(d->poll_start,now,d->clock_rate) ||
       (d->count==C790_LIVE_SUSTAINED_FRAMES &&
        !c790_clock_within_sustained(d->run_start,now,d->clock_rate)) ||
       !c790_clock_add(&d->clock_wait,d->poll_start,now,d->clock_rate)) return 0;
    if(d->edge_poll && !c790_clock_add(&d->clock_raw_check,d->raw_ack,now,d->clock_rate))
        return 0;
    if(d->phase_poll && d->queue_time.rate) {
        if(d->first_line.rate) {
            if(!c790_clock_add(&d->clock_line_ack,d->first_line,d->raw_ack,d->clock_rate)) return 0;
        } else ++d->phase_line_missing;
        if(d->first_pointer.rate) {
            if(!c790_clock_add(&d->clock_pointer_ack,d->first_pointer,d->raw_ack,d->clock_rate)) return 0;
        } else ++d->phase_pointer_missing;
    }
    if(d->quick_poll) {
        if(d->previous_ack.rate &&
           !c790_clock_add(&d->clock_ack_gap,d->previous_ack,now,d->clock_rate)) return 0;
        d->previous_ack=now;
    }
    return 1;
}
static int restart_queued(void *context)
{
    struct restart_draw_context *d=context;
    struct c790_clock_sample now=restart_clock_read(d);
    if(d->phase_poll) {
        d->queue_time=now;
        d->first_line=(struct c790_clock_sample){0};
        d->first_pointer=(struct c790_clock_sample){0};
    }
    return c790_clock_add(&d->clock_rearm,d->previous_ack,now,d->clock_rate) &&
        (!d->edge_poll || c790_clock_add(&d->clock_raw_rearm,d->raw_ack,now,d->clock_rate));
}
/* Only timing evidence: neither an advancing counter nor a live
 * pointer is sufficient to grant CPU access to a DMA slot. */
static int restart_phase_sample(void *context,const struct c790_rt_latch *last,
    uint64_t addr,unsigned height,unsigned stride,uint32_t debug,uint64_t pointer)
{
    struct restart_draw_context *d=context;
    ++d->phase_samples;
    unsigned lines=(debug-last->debug)&0xffffu;
    int line=!d->first_line.rate && (((debug>>16)-(last->debug>>16))&0xffffu)<=1u &&
        lines && lines<height;
    int ptr=!d->first_pointer.rate && pointer>addr &&
        pointer<addr+(uint64_t)height*(stride>>4)-1u;
    if(line || ptr) {
        struct c790_clock_sample now=restart_clock_read(d);
        if(line) {
            if(!c790_clock_add(&d->clock_queue_line,d->queue_time,now,d->clock_rate)) return 0;
            d->first_line=now;
        }
        if(ptr) {
            if(!c790_clock_add(&d->clock_queue_pointer,d->queue_time,now,d->clock_rate)) return 0;
            d->first_pointer=now;
        }
    }
    return 1;
}
static int restart_handoff_finish(void *context)
{
    struct restart_draw_context *d=context;
    struct c790_clock_sample now=restart_clock_read(d);
    return c790_clock_within_poll(d->poll_start,now,d->clock_rate) &&
        c790_clock_add(&d->clock_handoff,d->poll_start,now,d->clock_rate);
}
static void restart_clock_log(const char *name,const struct c790_clock_stats *s)
{
    printf("ECLOCK_PHASE name=%s samples=%lu total=%lu min=%lu max=%lu zero=%lu\n",name,
        (unsigned long)s->count,(unsigned long)s->sum,(unsigned long)s->min,
        (unsigned long)s->max,(unsigned long)s->zero);
}
/* AmigaDOS wall clock, 50 ticks/s. Unsigned subtraction tolerates
 * normal wrap; large jumps are reported as invalid, not frame pacing. */
static uint32_t restart_ticks(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return (uint32_t)ds.ds_Days*4320000u+(uint32_t)ds.ds_Minute*3000u+(uint32_t)ds.ds_Tick;
}
static void restart_elapsed(struct restart_draw_context *d,uint32_t start,uint32_t *sum)
{
    if(!d->rolling || !d->timing_valid) return;
    uint32_t delta=restart_ticks()-start;
    if(delta>30000u || *sum>30000u-delta) d->timing_valid=0;
    else *sum+=delta;
}
static int restart_draw_copy(void *context,unsigned frame,unsigned slot)
{
    struct restart_draw_context *d=context;
    unsigned index;
    if(!d || !d->raw || !c790_view_slot_index(frame,slot,d->count,d->rolling,&index))
        return 0;
    uint32_t start=d->rolling?restart_ticks():0;
    struct c790_clock_sample precise=restart_clock_read(d);
    uint8_t *raw=d->raw+index*C790_FRAME_SLOT_LEN;
    const volatile uint8_t *source=(const volatile uint8_t *)(uintptr_t)
        (rt_base+(slot?C790_FRAME_SLOT2_OFF:C790_CAP_OFF));
    if(d->word_copy) {
        if(!c790_view_copy_words(raw,C790_FRAME_SLOT_LEN,source,C790_FRAME_SLOT_LEN))
            return 0;
        ++d->word_copies;
    } else for(size_t i=0;i<C790_FRAME_SLOT_LEN;++i) raw[i]=source[i];
    restart_clock_end(d,precise,&d->clock_copy);
    restart_elapsed(d,start,&d->copy_ticks);
    return 1;
}
/* Only private aligned rolling snapshots; do not convert or display.
 * The caller has exclusive ownership proof and has not queued reuse. */
static int restart_early_copy(void *context,unsigned frame,unsigned slot)
{
    struct restart_draw_context *d=context;
    unsigned index;
    if(!d || !d->raw || !d->word_copy || frame!=d->word_copies+2u ||
       !c790_view_slot_index(frame,slot,d->count,d->rolling,&index)) return 0;
    uint8_t *raw=d->raw+index*C790_FRAME_SLOT_LEN;
    const volatile uint8_t *source=(const volatile uint8_t *)(uintptr_t)
        (rt_base+(slot?C790_FRAME_SLOT2_OFF:C790_CAP_OFF));
    struct c790_clock_sample start=restart_clock_read(d);
    if(!c790_view_copy_words(raw,C790_FRAME_SLOT_LEN,source,C790_FRAME_SLOT_LEN))
        return 0;
    ++d->word_copies;
    restart_clock_end(d,start,&d->clock_copy);
    start=restart_clock_read(d);
    int ok=c790_view_check_words(raw,C790_FRAME_SLOT_LEN,d->width,d->height,C790_CAP_FILL);
    restart_clock_end(d,start,&d->clock_verify);
    if(ok) ++d->verified_copies;
    return ok && d->clock_valid;
}
static int restart_early_convert(void *context,unsigned frame,unsigned slot)
{
    struct restart_draw_context *d=context;
    unsigned index;
    if(!d || !d->raw || !d->rgb || d->converted_copies+2u!=frame ||
       d->verified_copies!=frame-1u ||
       !c790_view_slot_index(frame,slot,d->count,d->rolling,&index)) return 0;
    struct c790_clock_sample start=restart_clock_read(d);
    const int ok=c790_view_convert_bgr(d->rgb+index*d->rgb_size,d->rgb_size,
        d->raw+index*C790_FRAME_SLOT_LEN,C790_FRAME_SLOT_LEN,d->width,d->height);
    restart_clock_end(d,start,&d->clock_convert);
    if(ok) ++d->converted_copies;
    return ok && d->clock_valid;
}
/* Keep conversion and painting after descriptor requeue. Never pass a
 * DMA address to CyberGraphX; only the private RGB allocation. */
static int restart_early_present(void *context,unsigned frame,unsigned slot)
{
    struct restart_draw_context *d=context;
    unsigned index;
    if(!d || d->painted_copies+2u!=frame ||
       !c790_view_slot_index(frame,slot,d->count,d->rolling,&index) ||
       !restart_early_convert(context,frame,slot)) return 0;
    struct c790_clock_sample start=restart_clock_read(d);
    uint32_t plotted=0;
    const int ok=c790_view_paint_checked(d->rgb+index*d->rgb_size,d->rgb_size,
        d->width,d->height,c790_view_update,&plotted);
    restart_clock_end(d,start,&d->clock_paint);
    if(!ok || !d->clock_valid)
        return 0;
    ++d->painted_copies;
    return 1;
}
static int restart_draw_frame(void *context,unsigned frame,unsigned slot)
{
    struct restart_draw_context *d=context;
    unsigned index;
    if(!d || !d->raw || !d->rgb ||
       !c790_view_slot_index(frame,slot,d->count,d->rolling,&index)) return 0;
    const unsigned i=frame-2u;
    const uint8_t *raw=d->raw+index*C790_FRAME_SLOT_LEN;
    struct c790_view_check check;
    uint32_t start=d->rolling?restart_ticks():0;
    struct c790_clock_sample precise=restart_clock_read(d);
    if(d->rolling) {
        if(!c790_view_prepare(d->rgb,d->rgb_size,raw,C790_FRAME_SLOT_LEN,
            d->width,d->height,C790_CAP_FILL,&check)) return 0;
    } else if(!c790_view_check_full(raw,C790_FRAME_SLOT_LEN,d->width,d->height,C790_CAP_FILL,&check) ||
       !c790_view_copy(d->rgb,d->rgb_size,raw,C790_FRAME_SLOT_LEN,d->width,d->height,check.hash))
        return 0;
    restart_clock_end(d,precise,&d->clock_convert);
    d->hash[i]=check.hash;
    precise=restart_clock_read(d);
    int ok=c790_view_update(d->rgb,&d->plotted[i]);
    restart_clock_end(d,precise,&d->clock_paint);
    restart_elapsed(d,start,&d->draw_ticks);
    return ok;
}
struct c790_fresh_frame {
    struct c790_present_image image;
    struct c790_rt_latch latch;
    uint32_t hash0,hash1;
    unsigned valid;
};

static int restart_live(const struct c790_restart_evidence *e,
    const struct c790_rt_latch *prior,const struct c790_rt_report *g,unsigned pair,unsigned view,uint8_t *raw,unsigned drain,struct restart_draw_context *draw,struct c790_fresh_frame *fresh)
{
    const struct c790_phy_ops p={read_le32,write_le32,bridge_value,
        bridge_set_value,bridge_delay};
    const struct c790_rt_ops o={&p,rt_overlap_watch?rt_restart_mapping:rt_mapping_ok,
        pair?rt_prepare_pair_memory:rt_prepare_memory};
    puts(pair==11?"Opt-in shared-aperture experiment: 1200 frames maximum; 60 s cooperative deadline; no PCIe changes.":
        ((pair>=3 && pair<=5) || pair>=7)?"Opt-in shared-aperture experiment: 120 frames maximum; no PCIe changes.":
        pair==2?"Opt-in shared-aperture experiment: eight frames maximum; no PCIe changes.":
        pair?"Opt-in shared-aperture experiment: two frames maximum; no PCIe changes.":
        "Opt-in shared-aperture experiment: one frame only; no PCIe changes.");
    fflush(stdout);
    uint32_t start_tick=draw && draw->rolling?restart_ticks():0;
    struct c790_clock_sample precise=restart_clock_read(draw);
    if(draw) draw->run_start=precise;
    const unsigned quick=draw && draw->quick_poll;
    const unsigned spin=draw && draw->spin_poll;
    const unsigned cadence=pair==5 || pair>=6;
    const unsigned copy_only=pair>=8 && pair<=11;
    const unsigned convert_only=pair>=9 && pair<=11;
    const unsigned present=pair==10 || pair==11;
    const unsigned edge=draw && draw->edge_poll;
    const struct c790_live_poller poller={spin?restart_spin_poll:quick?restart_quick_poll:restart_short_poll,
        restart_short_poll_finish,draw,spin?C790_LIVE_SPIN_LIMIT:quick?C790_LIVE_QUICK_LIMIT:0,
        quick && pair<6?restart_queued:NULL,edge?restart_observed:NULL,draw && draw->compact_poll?2u:edge,
        draw && draw->phase_poll?restart_phase_sample:NULL};
    const struct c790_live_poller handoff={restart_short_poll,restart_handoff_finish,draw,0,NULL,NULL,0,NULL};
    struct c790_live_report r=c790_live_run_mode_handoff(&o,&rt_boot,e,prior,g,pair,
        raw && !drain?restart_copy_slot0:NULL,
        copy_only?restart_early_copy:cadence?NULL:draw?restart_draw_copy:drain?restart_drain_slot:NULL,
        present?restart_early_present:convert_only?restart_early_convert:cadence?NULL:draw?restart_draw_frame:NULL,draw?(void *)draw:raw,
        draw && draw->short_poll?&poller:NULL,draw && draw->early_queue?&handoff:NULL);
    if(draw) restart_clock_end(draw,precise,&draw->clock_run);
    if(draw && draw->rolling) restart_elapsed(draw,start_tick,&draw->capture_ticks);
    if(draw && draw->clock_requested) {
        if(r.result || (cadence?(draw->clock_run.count!=1 || !draw->clock_run.sum ||
           (copy_only?(draw->clock_copy.count!=draw->count-1u ||
             draw->clock_verify.count!=draw->count-1u || !draw->clock_copy.sum ||
             (uint64_t)draw->clock_copy.sum+draw->clock_verify.sum+draw->clock_convert.sum+draw->clock_paint.sum>draw->clock_run.sum):
             (draw->clock_copy.count || draw->clock_verify.count)) ||
           draw->clock_convert.count!=(convert_only?draw->count-1u:0u) ||
           draw->clock_paint.count!=(present?draw->count-1u:0u)):
           !c790_clock_complete(&draw->clock_run,&draw->clock_copy,
            &draw->clock_convert,&draw->clock_paint,draw->count-1u)))
            draw->clock_valid=0;
        if(pair==11 && draw->clock_run.sum>=draw->clock_rate*C790_SUSTAINED_SECONDS)
            draw->clock_valid=0;
        if(draw->short_poll && (draw->clock_wait.count!=draw->count ||
           draw->clock_wait.sum>draw->clock_run.sum || !draw->clock_wait.sum))
            draw->clock_valid=0;
        if(draw->early_queue && (draw->clock_handoff.count!=draw->count-2u ||
           draw->clock_handoff.sum>draw->clock_run.sum)) draw->clock_valid=0;
        if(quick && (draw->clock_ack_gap.count!=draw->count-1u ||
           draw->clock_rearm.count!=(pair>=6?0u:draw->count-1u) ||
           !draw->clock_ack_gap.sum || draw->clock_ack_gap.sum>draw->clock_run.sum ||
           draw->clock_rearm.sum>draw->clock_ack_gap.sum)) draw->clock_valid=0;
        if(edge && (draw->clock_raw_check.count!=draw->count ||
           draw->clock_raw_rearm.count!=draw->count-1u ||
           draw->clock_raw_rearm.sum<draw->clock_rearm.sum ||
           draw->clock_raw_rearm.sum>draw->clock_run.sum)) draw->clock_valid=0;
        if(draw->phase_poll &&
           (draw->clock_queue_line.count+draw->phase_line_missing!=draw->count-1u ||
            draw->clock_queue_pointer.count+draw->phase_pointer_missing!=draw->count-1u ||
            draw->clock_queue_line.count!=draw->clock_line_ack.count ||
            draw->clock_queue_pointer.count!=draw->clock_pointer_ack.count ||
            (uint64_t)draw->clock_queue_line.sum+draw->clock_line_ack.sum>draw->clock_ack_gap.sum ||
            (uint64_t)draw->clock_queue_pointer.sum+draw->clock_pointer_ack.sum>draw->clock_ack_gap.sum))
            draw->clock_valid=0;
        printf("ECLOCK valid=%u ticks_per_second=%lu word_copy=%u\n",
            draw->clock_valid,(unsigned long)draw->clock_rate,draw->word_copy);
        restart_clock_log("capture",&draw->clock_run);
        restart_clock_log("copy",&draw->clock_copy);
        if(copy_only) restart_clock_log("verify",&draw->clock_verify);
        restart_clock_log("convert",&draw->clock_convert);
        restart_clock_log("paint",&draw->clock_paint);
        if(draw->short_poll) {
            printf("SHORT_POLL requested_us=%u deadline_ms=200 sleeps=%u\n",
                spin?0u:quick?250u:1000u,draw->poll_sleeps);
            if(quick) {
                if(spin) printf("SPIN_POLL handoff_us=%u completion_limit=%u bursts=%u\n",
                    cadence?0u:1000u,C790_LIVE_SPIN_LIMIT,draw->spin_bursts);
                else puts("QUICK_POLL handoff_us=1000 completion_limit=800");
                restart_clock_log("ack_gap",&draw->clock_ack_gap);
                restart_clock_log("rearm",&draw->clock_rearm);
                if(edge) {
                    puts(draw->compact_poll?"EDGE: compact low-address-only requeue":"EDGE: low-address-only requeue");
                    restart_clock_log("raw_check",&draw->clock_raw_check);
                    restart_clock_log("raw_rearm",&draw->clock_raw_rearm);
                    if(draw->phase_poll) {
                        printf("PHASE samples=%u line_missing=%u pointer_missing=%u\n",
                            draw->phase_samples,draw->phase_line_missing,draw->phase_pointer_missing);
                        restart_clock_log("queue_line",&draw->clock_queue_line);
                        restart_clock_log("line_ack",&draw->clock_line_ack);
                        restart_clock_log("queue_pointer",&draw->clock_queue_pointer);
                        restart_clock_log("pointer_ack",&draw->clock_pointer_ack);
                    }
                }
            }
            restart_clock_log("wait",&draw->clock_wait);
            if(draw->early_queue) restart_clock_log("handoff",&draw->clock_handoff);
        }
    }
    if(pair==4) printf("PIPELINE attempts=%u complete=%u pending_before=%u ack_during=%u before=%08lx:%08lx status=%08lx debug=%08lx after=%08lx:%08lx status=%08lx debug=%08lx\n",
        r.overlap_attempts,r.overlap_done,r.overlap_pending,r.overlap_ack_during,
        (unsigned long)r.overlap_before.hi,(unsigned long)r.overlap_before.lo,
        (unsigned long)r.overlap_before.status,(unsigned long)r.overlap_before.debug,
        (unsigned long)r.overlap_after.hi,(unsigned long)r.overlap_after.lo,
        (unsigned long)r.overlap_after.status,(unsigned long)r.overlap_after.debug);
    if(draw && draw->early_queue)
        printf("HANDOFF attempts=%u complete=%u pending=%u already_ack=%u ack_during=%u poll_sum=%u poll_max=%u before=%08lx:%08lx status=%08lx debug=%08lx after=%08lx:%08lx status=%08lx debug=%08lx\n",
            r.handoff_attempts,r.handoff_done,r.handoff_pending,r.handoff_completed,
            r.handoff_ack_during,r.handoff_poll_sum,r.handoff_poll_max,
            (unsigned long)r.handoff_before.hi,(unsigned long)r.handoff_before.lo,
            (unsigned long)r.handoff_before.status,(unsigned long)r.handoff_before.debug,
            (unsigned long)r.handoff_after.hi,(unsigned long)r.handoff_after.lo,
            (unsigned long)r.handoff_after.status,(unsigned long)r.handoff_after.debug);
    if(draw && draw->word_copy) printf("WORD_COPY completed=%u bytes_per_slot=%u load_width=32\n",
        draw->word_copies,C790_FRAME_SLOT_LEN);
    if(draw && !cadence) {
        printf("DRAW attempts=%u complete=%u after=%08lx:%08lx status=%08lx debug=%08lx\n",
            r.draw_attempts,r.drawn,(unsigned long)r.draw_after.hi,
            (unsigned long)r.draw_after.lo,(unsigned long)r.draw_after.status,
            (unsigned long)r.draw_after.debug);
        for(unsigned i=0;i<r.draw_attempts && i<draw->count-1u;++i)
            printf("DRAW_FRAME index=%u hash=%08lx pixels=%lu expected=%lu\n",
                i+2,(unsigned long)draw->hash[i],(unsigned long)draw->plotted[i],
                (unsigned long)(g->width*g->height));
        if(draw->rolling) {
            unsigned changes=0,full=0;
            for(unsigned i=0;i<r.drawn && i<draw->count-1u;++i) {
                if(i && draw->hash[i]!=draw->hash[i-1]) ++changes;
                if(draw->plotted[i]==g->width*g->height) ++full;
            }
            printf("LIVE_DRAW_STATS adjacent_changes=%u full_pixel_updates=%u timing_valid=%u capture_ticks=%lu copy_ticks=%lu draw_ticks=%lu ticks_per_second=50\n",
                changes,full,draw->timing_valid,(unsigned long)draw->capture_ticks,
                (unsigned long)draw->copy_ticks,(unsigned long)draw->draw_ticks);
        }
    }
    if(drain) {
        printf("DRAIN attempts=%u complete=%u slot0=%u slot1=%u before=%08lx:%08lx status=%08lx debug=%08lx after=%08lx:%08lx status=%08lx debug=%08lx\n",
            r.drain_attempts,r.drained,r.drain_slots[0],r.drain_slots[1],
            (unsigned long)r.drain_before.hi,(unsigned long)r.drain_before.lo,
            (unsigned long)r.drain_before.status,(unsigned long)r.drain_before.debug,
            (unsigned long)r.drain_after.hi,(unsigned long)r.drain_after.lo,
            (unsigned long)r.drain_after.status,(unsigned long)r.drain_after.debug);
    } else if(raw) {
        printf("OVERLAP attempted=%u copied=%u samples=%u before=%08lx:%08lx status=%08lx debug=%08lx after=%08lx:%08lx status=%08lx debug=%08lx\n",
            r.copy_attempted,r.copy_ok,r.copy_samples,
            (unsigned long)r.copy_before.hi,(unsigned long)r.copy_before.lo,
            (unsigned long)r.copy_before.status,(unsigned long)r.copy_before.debug,
            (unsigned long)r.copy_after.hi,(unsigned long)r.copy_after.lo,
            (unsigned long)r.copy_after.status,(unsigned long)r.copy_after.debug);
    }
    if(pair>=6) printf("EARLY_QUEUE attempted=%u queued=%u polls=%u before=%08lx:%08lx status=%08lx debug=%08lx after=%08lx:%08lx status=%08lx debug=%08lx\n",
        r.early_attempt,r.queued,r.early_polls,
        (unsigned long)r.early_before.hi,(unsigned long)r.early_before.lo,
        (unsigned long)r.early_before.status,(unsigned long)r.early_before.debug,
        (unsigned long)r.early_after.hi,(unsigned long)r.early_after.lo,
        (unsigned long)r.early_after.status,(unsigned long)r.early_after.debug);
    if(pair==11) printf("ACK_EDGE samples=%u unstable=%u\n",r.ack_samples,r.ack_unstable);
    if(pair>=7) printf("EARLY_STREAM clears=%u fs_poll_sum=%u fs_poll_max=%u\n",
        r.early_clears,r.early_poll_sum,r.early_poll_max);
    if(copy_only) printf("EARLY_COPY attempts=%u complete=%u ack_during=%u checked=%u before=%08lx:%08lx status=%08lx after=%08lx:%08lx status=%08lx\n",
        r.handoff_attempts,r.handoff_done,r.handoff_ack_during,draw?draw->verified_copies:0,
        (unsigned long)r.handoff_before.hi,(unsigned long)r.handoff_before.lo,
        (unsigned long)r.handoff_before.status,(unsigned long)r.handoff_after.hi,
        (unsigned long)r.handoff_after.lo,(unsigned long)r.handoff_after.status);
    if(convert_only) printf("EARLY_CONVERT attempts=%u complete=%u concurrent=%u pending=%u ack_during=%u live_draw=%u\n",
        r.draw_attempts,r.drawn,r.overlap_done,r.overlap_pending,r.overlap_ack_during,
        present?draw->painted_copies:0);
    if(present) printf("EARLY_PRESENT converted=%u full_draws=%u expected=%u pixels_per_draw=%lu\n",
        draw->converted_copies,draw->painted_copies,draw->count-1u,
        (unsigned long)(g->width*g->height));
    if(pair>=2) {
        printf("%s frames=%u queued=%u expected=%u\n",
            pair==11?"RESTARTEARLYSTRESS":pair==10?"RESTARTEARLYVIEW":pair==9?"RESTARTEARLYRGB":pair==8?"RESTARTEARLYCOPY":pair==7?"RESTARTEARLYLONG":pair==6?"RESTARTEARLY":pair==5?"RESTARTCADENCE":pair==4?"RESTARTPIPE":pair==3?"RESTARTLONG":"RESTARTRUN",r.frames,r.queued,c790_live_count(pair));
        if(pair>=3) printf("LONG_STATS slot0=%u slot1=%u exact=%u retained=%u poll_sum=%u poll_max=%u line_wraps=%u\n",
            r.slot_frames[0],r.slot_frames[1],r.exact,r.retained,r.poll_sum,r.poll_max,r.line_wraps);
        const unsigned start=r.queued>C790_LIVE_TRACE?r.queued-C790_LIVE_TRACE:0;
        for(unsigned i=start;i<r.queued;++i) {
            const struct c790_live_step *v=&r.run[i%C790_LIVE_TRACE];
            printf("RUN_FRAME index=%u slot=%u kind=%u polls=%u lines=%u DEBUG=%08lx ADDR=%08lx:%08lx STATUS=%08lx\n",
                v->index,v->slot,v->kind,v->polls,v->lines,(unsigned long)v->complete.debug,
                (unsigned long)v->complete.hi,(unsigned long)v->complete.lo,(unsigned long)v->complete.status);
        }
    }
    if(pair) printf("RESTARTPAIR queued=%u kind=%u polls=%u lines=%u DEBUG=%08lx ADDR=%08lx:%08lx STATUS=%08lx\n",
        r.queued,r.second_kind,r.second_polls,r.second_lines,(unsigned long)r.second.debug,
        (unsigned long)r.second.hi,(unsigned long)r.second.lo,(unsigned long)r.second.status);
    printf("RESTARTCAPTURE result=%u prepared=%u arm=%u idle_kind=%u active_kind=%u polls=%u lines=%u stopped=%u muted=%u\n",
        r.result,r.prepared,r.arm_attempt,r.kind,r.armed_kind,r.polls,r.lines,r.stopped,r.muted);
    const struct c790_rt_latch *l[]={&r.cleared,&r.idle,&r.active,&r.complete,&r.final};
    const char *names[]={"CLEAR","IDLE","ACTIVE","COMPLETE","FINAL"};
    for(unsigned i=0;i<5;++i)
        printf("%s CTRL=%08lx ADDR=%08lx:%08lx LEN=%08lx STRIDE=%08lx SIZE=%08lx STATUS=%08lx DEBUG=%08lx DISCARD=%08lx/%08lx/%08lx/%08lx\n",
            names[i],(unsigned long)l[i]->ctrl,(unsigned long)l[i]->hi,
            (unsigned long)l[i]->lo,(unsigned long)l[i]->length,
            (unsigned long)l[i]->stride,(unsigned long)l[i]->size,
            (unsigned long)l[i]->status,(unsigned long)l[i]->debug,
            (unsigned long)l[i]->discard[0],(unsigned long)l[i]->discard[1],
            (unsigned long)l[i]->discard[2],(unsigned long)l[i]->discard[3]);
    if(!r.arm_attempt || !r.stopped || !r.muted || !rt_restart_mapping() ||
       !c790_rt_quiet(&p) || (p.read(C790_CSI+0x28u)&1u)) {
        puts("No safe post-arm inspection. Cold power-cycle.");return 20;
    }
    unsigned stride=(g->width*3u+15u)&~15u, changed=0,rows=0,tail=0,row=0;
    unsigned lines0=pair>=2 && r.frames>=3?g->height:r.lines;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4) {
        unsigned diff=read_le32(rt_base+C790_CAP_OFF+i)!=C790_CAP_FILL;
        if(i<lines0*stride) {
            changed+=diff;row|=diff;
            if((i+4)%stride==0) {rows+=row;row=0;}
        } else tail+=diff;
    }
    uint32_t hash=rt_hash(C790_CAP_OFF),other=rt_hash(C790_FRAME_SLOT2_OFF);
    unsigned guards=rt_restart_guards(1);
    printf("LIVE_MEMORY width=%lu height=%lu stride=%u rows=%u changed=%u tail=%u guards=%u hash=%08lx other=%08lx expected=%08lx\n",
        (unsigned long)g->width,(unsigned long)g->height,stride,rows,changed,tail,guards,
        (unsigned long)hash,(unsigned long)other,(unsigned long)rt_boot.hash);
    unsigned second_ok=1;
    if(pair) {
        unsigned rows2=0,changed2=0,tail2=0,row2=0;
        for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4) {
            unsigned diff=read_le32(rt_base+C790_FRAME_SLOT2_OFF+i)!=C790_CAP_FILL;
            if(i<r.second_lines*stride) {
                changed2+=diff;row2|=diff;
                if((i+4)%stride==0) {rows2+=row2;row2=0;}
            } else tail2+=diff;
        }
        printf("PAIR_MEMORY rows=%u changed=%u tail=%u hash=%08lx\n",
            rows2,changed2,tail2,(unsigned long)other);
        second_ok=r.queued && r.second_lines==g->height &&
            rows2==r.second_lines && changed2 && !tail2;
    } else second_ok=other==rt_boot.hash;
    struct c790_rt_latch final;
    c790_rt_snapshot(&p,&final);
    if(r.result || rows!=lines0 || !changed || tail || guards ||
       (pair>=2 && (r.frames!=c790_live_count(pair) || r.queued!=c790_live_count(pair)-1u ||
         r.slot_frames[0]!=c790_live_count(pair)/2u || r.slot_frames[1]!=c790_live_count(pair)/2u)) ||
       !second_ok || !rt_restart_mapping() ||
       !c790_rt_same_latch(&final,&r.final) || !c790_rt_quiet(&p)) {
        puts("No export; cold power-cycle before any further tests.");return 20;
    }
    if(fresh) {
        /* Only the qualified full second frame of a bounded pair may
         * become a presentation source. Keep the consumed marker. */
        const struct c790_present_image im={g->width,g->height,stride};
        if(pair!=1 || r.frames!=2 || r.queued!=1 ||
           r.slot_frames[0]!=1 || r.slot_frames[1]!=1 ||
           !c790_present_frame_layout(&im)) return 20;
        *fresh=(struct c790_fresh_frame){im,r.final,hash,other,1};
        printf("FRESH_PAIR verified=1 frames=2 slot0=%08lx slot1=%08lx\n",
            (unsigned long)hash,(unsigned long)other);
        return 0;
    }
    if(copy_only) {
        const unsigned count=c790_live_count(pair);
        if(!draw || !draw->clock_valid || !raw || r.early_clears!=count-1u ||
           r.handoff_attempts!=count-2u || r.handoff_done!=count-2u ||
           r.handoff_ack_during || r.drained!=count-1u || r.drain_attempts!=count-1u ||
           r.drain_slots[0]!=count/2u-1u || r.drain_slots[1]!=count/2u ||
           draw->word_copies!=count-1u || draw->verified_copies!=count-1u ||
           r.drawn!=(convert_only?count-1u:0u) || r.draw_attempts!=r.drawn ||
           draw->converted_copies!=r.drawn ||
           draw->painted_copies!=(present?count-1u:0u) ||
           r.overlap_done!=(convert_only?count-2u:0u) ||
           r.overlap_attempts!=r.overlap_done || draw->poll_sleeps) return 20;
        unsigned match[2]={1,1};
        for(unsigned j=0;j<2;++j) {
            const volatile uint8_t *source=(const volatile uint8_t *)(uintptr_t)
                (rt_base+(j?C790_FRAME_SLOT2_OFF:C790_CAP_OFF));
            const uint8_t *saved=raw+j*C790_FRAME_SLOT_LEN;
            for(size_t i=0;i<C790_FRAME_SLOT_LEN;++i)
                if(saved[i]!=source[i]) {match[j]=0;break;}
        }
        unsigned rgbmatch[2]={1,1};
        if(convert_only) for(unsigned j=0;j<2;++j)
            rgbmatch[j]=c790_view_rgb_matches(draw->rgb+j*draw->rgb_size,draw->rgb_size,
                raw+j*C790_FRAME_SLOT_LEN,C790_FRAME_SLOT_LEN,g->width,g->height);
        const unsigned stable=match[0] && match[1] && rgbmatch[0] && rgbmatch[1] && rt_hash(C790_CAP_OFF)==hash &&
            rt_hash(C790_FRAME_SLOT2_OFF)==other && !rt_guards(1);
        c790_rt_snapshot(&p,&final);
        const unsigned verified=stable && rt_mapping_ok() && c790_rt_quiet(&p) &&
            c790_rt_same_latch(&final,&r.final);
        printf("EARLY_COPY_STOP verified=%u slot0_match=%u slot1_match=%u live_copy=%u final_copy=1 live_draw=%u\n",
            verified,match[0],match[1],r.handoff_done,present?draw->painted_copies:0);
        if(convert_only) printf("EARLY_CONVERT_STOP verified=%u converted=%u rgb0_match=%u rgb1_match=%u live_draw=%u\n",
            verified,draw->converted_copies,rgbmatch[0],rgbmatch[1],present?draw->painted_copies:0);
        if(present) {
            printf("EARLY_PRESENT_STOP verified=%u full_draws=%u\n",verified,draw->painted_copies);
            /* Only bring Workbench forward after exact stopped proof.
             * The final RGB buffer remains private and stable. */
            if(verified) return c790_view_finish(draw->rgb+draw->rgb_size);
        }
        return verified?0:20;
    }
    if(cadence) {
        if(!draw || !draw->clock_valid || (pair==7 && r.early_clears!=c790_live_count(pair)-1u) || r.drained || r.drawn ||
           r.drain_attempts || r.draw_attempts || r.handoff_attempts ||
           r.overlap_attempts || draw->poll_sleeps) return 20;
        /* Recheck stopped memory, not a live reader or exported snapshot. */
        const unsigned stable=rt_hash(C790_CAP_OFF)==hash &&
            rt_hash(C790_FRAME_SLOT2_OFF)==other && !rt_guards(1);
        c790_rt_snapshot(&p,&final);
        const unsigned verified=stable && rt_mapping_ok() && c790_rt_quiet(&p) &&
            c790_rt_same_latch(&final,&r.final);
        printf("CADENCE_STOP verified=%u live_copy=0 live_draw=0\n",verified);
        return verified?0:20;
    }
    if(drain) {
        const unsigned count=c790_live_count(pair);
        const int rolling=draw && draw->rolling;
        if((draw && draw->early_queue && (r.handoff_done!=count-2u ||
            r.handoff_attempts!=count-2u ||
            r.handoff_pending+r.handoff_completed!=count-2u)) ||
           (draw && draw->word_copy && draw->word_copies!=count-1u) ||
           (pair==4 && (r.overlap_done!=count-2u || r.overlap_attempts!=count-2u)) ||
           (draw && (r.drawn!=count-1u || r.draw_attempts!=count-1u)) ||
           r.drained!=count-1u || r.drain_attempts!=count-1u ||
           r.drain_slots[0]!=count/2u-1u || r.drain_slots[1]!=count/2u) return 20;
        int valid=1;
        /* Rolling mode validates every frame before drawing and retains
         * only the last two for the independent post-stop comparison. */
        for(unsigned i=rolling?count-3u:0u;i<count-1u;++i) {
            struct c790_view_check check;
            const unsigned index=rolling?((i+1u)&1u):i;
            int ok=c790_view_check_full(raw+index*C790_FRAME_SLOT_LEN,
                C790_FRAME_SLOT_LEN,g->width,g->height,C790_CAP_FILL,&check);
            printf("DRAIN_FRAME index=%u slot=%u rows=%u tail_bytes=%u hash=%08lx valid=%u\n",
                i+2,(i+1)&1u,check.rows,check.tail,(unsigned long)check.hash,ok);
            valid&=ok && (!draw || check.hash==draw->hash[i]);
        }
        /* Final two private snapshots must match the two stopped slots
         * byte-for-byte; earlier snapshots are not expected to match. */
        unsigned match[2]={1,1};
        for(unsigned j=0;j<2;++j) {
            const volatile uint8_t *source=(const volatile uint8_t *)(uintptr_t)
                (rt_base+(j?C790_FRAME_SLOT2_OFF:C790_CAP_OFF));
            const uint8_t *saved=raw+(rolling?j:count-3u+j)*C790_FRAME_SLOT_LEN;
            for(size_t i=0;i<C790_FRAME_SLOT_LEN;++i)
                if(saved[i]!=source[i]) {match[j]=0;break;}
        }
        printf("DRAIN_SNAPSHOT slot0_match=%u slot1_match=%u\n",match[0],match[1]);
        c790_rt_snapshot(&p,&final);
        if(!valid || !match[0] || !match[1] || !rt_mapping_ok() ||
           !c790_rt_quiet(&p) || !c790_rt_same_latch(&final,&r.final) ||
           rt_guards(1) || rt_hash(C790_CAP_OFF)!=hash ||
           rt_hash(C790_FRAME_SLOT2_OFF)!=other) {
            puts("DRAIN: snapshot verification failed; no display.");return 20;
        }
    }
    if(view) {
        const size_t size=c790_view_size(g->width,g->height);
        uint8_t *rgb=draw?draw->rgb:size?malloc(size):NULL;
        if(!rgb) {
            puts("VIEW: snapshot allocation failed; cold power-cycle.");return 20;
        }
        const unsigned slot_index=raw && !drain?0u:1u;
        const unsigned off=slot_index?C790_FRAME_SLOT2_OFF:C790_CAP_OFF;
        const uint32_t expected=slot_index?other:hash;
        const volatile uint8_t *slot=(const volatile uint8_t *)(uintptr_t)(rt_base+off);
        int matched=1;
        if(raw && !drain) {
            if(!r.copy_attempted) restart_copy_slot0(raw);
            for(size_t i=0;i<C790_FRAME_SLOT_LEN;++i)
                if(raw[i]!=slot[i]) {matched=0;break;}
            printf("OVERLAP_SNAPSHOT in_flight=%u byte_match=%u\n",r.copy_ok,matched);
        }
        const volatile uint8_t *snapshot=drain?raw+((draw && draw->rolling)?1u:6u)*C790_FRAME_SLOT_LEN:raw?raw:slot;
        const int copied=matched && c790_view_copy(rgb,size,snapshot,
            C790_FRAME_SLOT_LEN,g->width,g->height,expected);
        c790_rt_snapshot(&p,&final);
        const int valid=copied && rt_mapping_ok() && c790_rt_quiet(&p) &&
            c790_rt_same_latch(&final,&r.final) && !rt_guards(1) &&
            rt_hash(off)==expected;
        int rc=20;
        if(valid) {
            printf("VIEW_SNAPSHOT bytes=%lu slot%u_hash=%08lx verified=1\n",
                   (unsigned long)size,slot_index,(unsigned long)expected);
            rc=draw?c790_view_finish(rgb):c790_view_present(rgb,g->width,g->height);
        } else puts("VIEW: snapshot verification failed; no display.");
        if(!draw) free(rgb);
        return rc;
    }
    if(!pair) return restart_save_raw("RAM:CM5-U11C.1.raw",C790_CAP_OFF);
    const char *path0=pair==3?"RAM:CM5-U12C-slot0.raw":pair==2?"RAM:CM5-U12B-slot0.raw":"RAM:CM5-U12A-slot0.raw";
    const char *path1=pair==3?"RAM:CM5-U12C-slot1.raw":pair==2?"RAM:CM5-U12B-slot1.raw":"RAM:CM5-U12A-slot1.raw";
    if(restart_save_raw(path0,C790_CAP_OFF) ||
       restart_save_raw(path1,C790_FRAME_SLOT2_OFF)) {
        remove(path0);remove(path1);return 20;
    }
    return 0;
}

/* U11A: read-only audit; U11B optionally rehearses disabled descriptors.
 * I2C reads use the
 * bounded temporary controller configuration and restore it afterwards. */
static int restart_audit(int stage,struct c790_fresh_frame *fresh)
{
    const struct c790_phy_ops p={read_le32,0,bridge_value,0,bridge_delay};
    const uint32_t marker[]={1};
    uint32_t q[25],pair[19],r[61];
    struct c790_restart_evidence e={0};
    ULONG n;
    APTR key=open_key("/emu68");
    int ok=match_cells(key,"c790-boot-restart-pair",marker,1) &&
        !property(key,"enable-ppc",&n) && !property(key,"c790-runtime-capture",&n);
    if(stage>=2) ok=ok && match_cells(key,"c790-runtime-restart",marker,1);
    if(rt_overlap_watch && (!fresh || stage!=29)) ok=0;
    if(fresh) ok=ok && stage==29 && match_cells(key,"c790-runtime-present",marker,1);
    const unsigned char *v=property(key,"c790-boot-restart-capture-result",&n);
    ok=ok && c790_audit_cells(v,n,q,25);
    v=property(key,"c790-boot-restart-pair-result",&n);
    ok=ok && c790_audit_cells(v,n,pair,19);
    v=property(key,"c790-boot-restart-result",&n);
    ok=ok && c790_audit_cells(v,n,r,61);
    close_key(key);
    if(!ok || !validated_boot_frame(&rt_base,&rt_boot) ||
       !c790_audit_proof(&rt_boot,q,pair,r,&e)) {
        puts("RESTARTAUDIT: no complete U10D boot proof; no CSI or RAM access.");
        return 20;
    }
    printf("BOOT_PROOF first=%lu second=%lu debug=%08lx end=%08lx:%08lx\n",
        (unsigned long)e.first_lines,(unsigned long)e.second_lines,
        (unsigned long)e.debug,(unsigned long)e.hi,(unsigned long)e.lo);
    if(!rt_overlap_watch) c790_pcie_audit_read(&rt_mapping,read_le32);
    if(!rt_restart_mapping()) {puts("RESTARTAUDIT: mapping mismatch.");return 20;}
    struct c790_rx_snapshot clocks=c790_read_clocks(p.read);
    if(!c790_sys_active(clocks.sys)||!c790_clock_active(clocks.mipi) ||
       p.read(0xf3120004u)!=1 ||
       p.read(0xf3114000u)!=0x3132302au ||
       p.read(0xf3114004u)!=0 || !(p.read(0xf3114008u)&1u) ||
       p.read(0xf3114040u)!=1 || p.read(0xf3114044u)!=1) {
        puts("RESTARTAUDIT: receiver clock/ownership gate.");return 20;
    }
    struct c790_rt_latch l[3]={{0}};
    struct c790_rt_initial s[2]={{0}};
    struct c790_capture cap={.base=rt_base,.length=C790_FRAME_SLOT_LEN};
    for(unsigned i=0;i<2;++i) {
        c790_rt_snapshot(&p,&l[i]);
        c790_rt_sample_initial(&p,&s[i]);
        printf("SAMPLE %u failures=%08lx ctrl=%08lx addr=%08lx:%08lx debug=%08lx status=%08lx len=%08lx stride=%08lx size=%08lx\n",
            i,(unsigned long)s[i].failures,(unsigned long)l[i].ctrl,
            (unsigned long)l[i].hi,(unsigned long)l[i].lo,(unsigned long)l[i].debug,
            (unsigned long)l[i].status,(unsigned long)l[i].length,
            (unsigned long)l[i].stride,(unsigned long)l[i].size);
        printf("  DISCARD=%08lx/%08lx/%08lx/%08lx BRIDGE mask=%03lx link=%02lx/%02lx m=%02lx tx=%08lx conf=%04lx VI=%02lx %lux%lu\n",
            (unsigned long)l[i].discard[0],(unsigned long)l[i].discard[1],
            (unsigned long)l[i].discard[2],(unsigned long)l[i].discard[3],
            (unsigned long)s[i].valid_bridge,(unsigned long)s[i].bridge[4],
            (unsigned long)s[i].bridge[8],(unsigned long)s[i].bridge[0],
            (unsigned long)s[i].bridge[2],(unsigned long)s[i].bridge[1],
            (unsigned long)s[i].bridge[5],(unsigned long)s[i].bridge[6],
            (unsigned long)s[i].bridge[7]);
        if(s[i].failures || s[i].ctrl!=l[i].ctrl ||
           !c790_audit_latch(&rt_boot,&e,&l[i]) || !rt_restart_mapping()) {
            puts("RESTARTAUDIT: stopped-state gate; no RAM access.");return 20;
        }
        if(!i) p.delay(2);
    }
    int stable=c790_rt_same_latch(&l[0],&l[1]);
    int geometry=c790_capture_geometry(&cap,s[1].bridge[6],s[1].bridge[7],s[1].bridge[5]);
    for(unsigned i=5;i<=7;++i) if(s[0].bridge[i]!=s[1].bridge[i]) geometry=0;
    printf("STABILITY latch=%u geometry=%u same_as_boot=%u\n",stable,geometry,
        geometry && cap.width==rt_boot.width && cap.height==rt_boot.height &&
        s[1].bridge[5]==rt_boot.vi);
    if(!stable || !geometry) return 20;
    uint32_t h0=rt_hash(C790_CAP_OFF),h1=rt_hash(C790_FRAME_SLOT2_OFF);
    unsigned guards=rt_restart_guards(0);
    c790_rt_snapshot(&p,&l[2]);
    ok=rt_restart_mapping() && c790_rt_same_latch(&l[1],&l[2]) &&
        c790_rt_channels(&p) && h0==rt_boot.run_slot0_hash &&
        h1==rt_boot.hash && !guards;
    printf("MEMORY slot0=%08lx expected=%08lx slot1=%08lx expected=%08lx guards=%u\n",
        (unsigned long)h0,(unsigned long)rt_boot.run_slot0_hash,
        (unsigned long)h1,(unsigned long)rt_boot.hash,guards);
    printf("RESTARTAUDIT result=%u; no DMA authorization.\n",ok?0u:1u);
    if(!ok || !stage) return ok?0:20;
    const struct c790_phy_ops sp={read_le32,write_le32,bridge_value,0,bridge_delay};
    const struct c790_rt_ops ops={&sp,rt_mapping_ok,0};
    const struct c790_rt_report geom={.width=cap.width,.height=cap.height,
        .vi=s[1].bridge[5]};
    if(fresh) {
        const struct c790_present_image im={geom.width,geom.height,(geom.width*3u+15u)&~15u};
        if(!c790_present_frame_layout(&im) ||
           (rt_overlap_watch && !c790_present_overlap_layout(&im))) {
            puts(rt_overlap_watch?"DISPLAYOVERLAP: requires 720x577 packed PAL source; no DMA.":
                 "DISPLAYFRESH: unsupported source geometry; no DMA.");
            return 20;
        }
        return restart_live(&e,&l[2],&geom,1,0,NULL,0,NULL,fresh);
    }
    if(stage>=19 && stage<=28) {
        /* Stage 27 previews; stage 28 repeats with constant memory. */
        struct restart_draw_context *d=calloc(1,sizeof *d);
        if(!d) return 20;
        d->count=stage==28?C790_LIVE_SUSTAINED_FRAMES:stage==23?2u:C790_LIVE_LONG_FRAMES;
        if(stage>=25) {
            d->raw=malloc(2u*C790_FRAME_SLOT_LEN);
            d->width=geom.width;d->height=geom.height;
            d->rolling=d->word_copy=1;
            if(!d->raw || (((uintptr_t)d->raw | (rt_base+C790_CAP_OFF) |
                (rt_base+C790_FRAME_SLOT2_OFF) | C790_FRAME_SLOT_LEN)&3u)) {
                puts("EARLY_COPY: allocation or alignment failure; no capture.");
                free(d->raw);free(d);return 20;
            }
        }
        if(stage>=26) {
            d->rgb_size=c790_view_size(d->width,d->height);
            if(!d->rgb_size || !(d->rgb=malloc(2u*d->rgb_size))) {
                puts("EARLY_CONVERT: allocation failure; no capture.");
                free(d->raw);free(d);return 20;
            }
        }
        if(stage>=27 && !c790_view_open(geom.width,geom.height,1)) {
            puts("EARLY_PRESENT: preview setup failure; no capture.");
            free(d->rgb);free(d->raw);free(d);return 20;
        }
        d->short_poll=d->quick_poll=d->spin_poll=1;
        d->edge_poll=stage>=20 && stage<=22;
        d->phase_poll=stage==21;
        d->compact_poll=stage==22;
        restart_clock_open(d);
        int rc=20;
        if(d->clock_valid) {
            if(d->edge_poll) puts("SOURCE_BEFORE");
            if(!d->edge_poll || !bridge_status()) {
                rc=restart_live(&e,&l[2],&geom,stage==28?11u:stage==27?10u:stage==26?9u:stage==25?8u:stage==24?7u:stage==23?6u:5u,0,d->raw,stage>=25,d,NULL);
                if(d->edge_poll && !rc) {
                    puts("SOURCE_AFTER");
                    rc=bridge_status();
                }
            }
        }
        else puts("CADENCE: timer unavailable; no capture.");
        restart_clock_close(d);
        if(stage>=27) c790_view_close();
        free(d->rgb);free(d->raw);free(d);
        return rc;
    }
    if(stage>=2) {
        const unsigned rolling=stage>=10;
        uint8_t *raw=stage>=7?malloc((rolling?2u:stage>=8?7u:1u)*C790_FRAME_SLOT_LEN):NULL;
        if(stage>=7 && !raw) {puts("Snapshot allocation failed.");return 20;}
        struct restart_draw_context *d=NULL;
        if(stage>=9) {
            d=calloc(1,sizeof *d);
            if(!d) {free(raw);return 20;}
            d->raw=raw;d->width=geom.width;d->height=geom.height;
            d->rolling=rolling;d->count=rolling?C790_LIVE_LONG_FRAMES:C790_LIVE_RUN_FRAMES;
            d->timing_valid=rolling;d->word_copy=stage==12 || stage==13 || stage>=15;
            d->short_poll=stage>=15;
            d->early_queue=stage>=16;
            d->quick_poll=stage>=17;
            d->spin_poll=stage==18;
            if(d->word_copy && (((uintptr_t)raw | (rt_base+C790_CAP_OFF) |
                (rt_base+C790_FRAME_SLOT2_OFF) | C790_FRAME_SLOT_LEN)&3u)) {
                puts("WORD_COPY: unaligned buffer; no capture.");
                free(d);free(raw);return 20;
            }
            d->rgb_size=c790_view_size(geom.width,geom.height);
            d->rgb=d->rgb_size?malloc(d->rgb_size):NULL;
            if(!d->rgb || !c790_view_open(geom.width,geom.height,1)) {
                puts("DRAW: preview setup failed before capture.");
                free(d->rgb);free(d);free(raw);return 20;
            }
        }
        if(d && stage>=13) restart_clock_open(d);
        if(d && d->short_poll && !d->clock_valid) {
            puts("SHORT_POLL: timer unavailable; no capture.");
            restart_clock_close(d);c790_view_close();free(d->rgb);free(d);free(raw);return 20;
        }
        int rc=restart_live(&e,&l[2],&geom,stage>=11?4u:rolling?3u:stage>=6?2u:(unsigned)(stage-2),
            stage>=6,raw,stage>=8,d,NULL);
        if(d) {restart_clock_close(d);c790_view_close();free(d->rgb);free(d);}
        free(raw);
        return rc;
    }
    struct c790_stage_report sr=c790_stage_run(&ops,&rt_boot,&e,&l[2],&geom,stage_memory_ok);
    for(unsigned j=0;j<2;++j) {
        printf("STAGE %u kind=%u samples=%u\n",j,sr.kind[j],sr.samples[j]);
        for(unsigned i=0;i<sr.samples[j];++i) {
            const struct c790_rt_latch *v=&sr.latch[j][i];
            printf("  LATCH %u CTRL=%08lx ADDR=%08lx:%08lx LEN=%08lx STRIDE=%08lx SIZE=%08lx STATUS=%08lx DEBUG=%08lx\n",
                i,(unsigned long)v->ctrl,(unsigned long)v->hi,(unsigned long)v->lo,
                (unsigned long)v->length,(unsigned long)v->stride,(unsigned long)v->size,
                (unsigned long)v->status,(unsigned long)v->debug);
        }
    }
    printf("RESTARTSTAGE result=%u writes=%u memory=%u; DMA never enabled.\n",
        sr.result,sr.writes,sr.memory);
    puts("Cold power-cycle before another descriptor experiment.");
    return sr.result?20:0;
}
static int rt_prepare_memory_mode(unsigned pair)
{
    if(rt_overlap_watch && !pair) return 0;
    if(rt_hash(C790_CAP_OFF)!=rt_boot.run_slot0_hash ||
       rt_hash(C790_FRAME_SLOT2_OFF)!=rt_boot.hash || rt_restart_guards(0) ||
       !rt_restart_mapping()) return 0;
    write_le32(rt_base,C790_RT_USED);
    if(read_le32(rt_base)!=C790_RT_USED) return 0;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
        write_le32(rt_base+C790_CAP_OFF+i,C790_CAP_FILL);
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
        if(read_le32(rt_base+C790_CAP_OFF+i)!=C790_CAP_FILL) return 0;
    if(pair) {
        for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
            write_le32(rt_base+C790_FRAME_SLOT2_OFF+i,C790_CAP_FILL);
        for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4)
            if(read_le32(rt_base+C790_FRAME_SLOT2_OFF+i)!=C790_CAP_FILL) return 0;
        if(rt_restart_guards(1)) return 0;
    }
    return rt_restart_mapping();
}
static int rt_prepare_memory(void){return rt_prepare_memory_mode(0);}
static int rt_prepare_pair_memory(void){return rt_prepare_memory_mode(1);}
static int runtime_capture(void)
{
    const struct c790_phy_ops p={read_le32,write_le32,bridge_value,
        bridge_set_value,bridge_delay};
    const struct c790_rt_ops o={&p,rt_mapping_ok,rt_prepare_memory};
    const uint32_t marker[]={1};
    APTR key=open_key("/emu68");
    ULONG n;
    int enabled=match_cells(key,"c790-runtime-capture",marker,1) &&
        !property(key,"enable-ppc",&n) && !property(key,"c790-boot-restart",&n);
    close_key(key);
    if(!enabled || !validated_boot_frame(&rt_base,&rt_boot)) {
        puts("RUNTIMECAPTURE: opt-in / qualified no-PPC boot required."); return 20;
    }
    c790_pcie_audit_read(&rt_mapping,read_le32);
    if(!rt_mapping_ok()) { puts("RUNTIMECAPTURE: mapping mismatch.");return 20; }
    if(read_le32(rt_base)!=C790_CAP_FILL) {puts("Runtime test already consumed or guard changed; cold boot.");return 20;}
    puts("One guest-runtime frame. No shared aperture or BME changes. Cold boot after test.");
    fflush(stdout);
    struct c790_rt_report r=c790_rt_run(&o,&rt_boot);
    printf("RUNTIMECAPTURE result=%u touched=%u armed=%u muted=%u stopped=%u polls=%u lines=%u\n",
        r.result,r.touched,r.armed,r.muted,r.stopped,r.polls,r.lines);
    printf("INITIAL ctrl=%08lx addr=%08lx:%08lx\n",
        (unsigned long)r.initial_ctrl,(unsigned long)r.initial_hi,(unsigned long)r.initial_lo);
    for(unsigned i=0;i<r.initial_samples;++i) {
        const struct c790_rt_initial *v=&r.initial[i];
        static const char *names[]={"MUTE","CONFCTL","TX","CSI_STATUS","LINK","VI","WIDTH","HEIGHT","LINK_AFTER"};
        static const char *failures[]={"CTRL","CHANNELS","RX","STOP","MUTE",
            "CONFCTL","TX","CSI_STATUS","LINK","VI","WIDTH","HEIGHT","LINK_AFTER",
            "I2C","MAPPING","CTRL_CHANGE","GEOMETRY"};
        printf("INITIAL_SAMPLE %u failures=%08lx valid_bridge=%03lx\n",
            i+1,(unsigned long)v->failures,(unsigned long)v->valid_bridge);
        printf(" CTRL=%08lx IRQ=%08lx MUX_IRQ=%08lx OTHER=%08lx/%08lx/%08lx RX=%08lx STOP=%08lx\n",
            (unsigned long)v->ctrl,(unsigned long)v->irq,(unsigned long)v->mux_irq,
            (unsigned long)v->other[0],(unsigned long)v->other[1],(unsigned long)v->other[2],
            (unsigned long)v->rx,(unsigned long)v->stop);
        for(unsigned j=0;j<9;++j)
            if(v->valid_bridge&(1u<<j))
                printf(" %s=%08lx\n",names[j],(unsigned long)v->bridge[j]);
            else printf(" %s=unread\n",names[j]);
        printf(" BOOT VI=%08lx WIDTH=%lu HEIGHT=%lu\n",
            (unsigned long)rt_boot.vi,(unsigned long)rt_boot.width,(unsigned long)rt_boot.height);
        for(unsigned j=0;j<17;++j)
            if(v->failures&(1u<<j)) printf(" FAIL %s\n",failures[j]);
    }
    printf("DISCARD cleared=%u samples=%u\n",r.discard_cleared,r.discard_samples);
    for(unsigned i=0;i<r.discard_samples;++i) {
        const struct c790_rt_latch *l=&r.discard[i];
        printf(" DISCARD %u CTRL=%08lx ADDR=%08lx:%08lx STATUS=%08lx DEBUG=%08lx COUNTS=%08lx/%08lx/%08lx/%08lx\n",
            i,(unsigned long)l->ctrl,(unsigned long)l->hi,(unsigned long)l->lo,
            (unsigned long)l->status,(unsigned long)l->debug,(unsigned long)l->discard[0],
            (unsigned long)l->discard[1],(unsigned long)l->discard[2],(unsigned long)l->discard[3]);
    }
    printf("LATCH force_attempted=%u samples=%u initial_debug=%08lx boot_debug=%08lx expected_boot_end=%08lx:%08lx\n",
        r.force_attempted,r.latch_samples,(unsigned long)r.initial_debug,
        (unsigned long)rt_boot.run_last_debug,(unsigned long)rt_boot.run_last_hi,
        (unsigned long)rt_boot.run_last_lo);
    for(unsigned i=0;i<r.latch_samples;++i) {
        const struct c790_rt_latch *l=&r.latch[i];
        printf(" LATCH %u CTRL=%08lx ADDR=%08lx:%08lx LEN=%08lx STRIDE=%08lx SIZE=%08lx\n",
            i,(unsigned long)l->ctrl,(unsigned long)l->hi,(unsigned long)l->lo,
            (unsigned long)l->length,(unsigned long)l->stride,(unsigned long)l->size);
        printf(" STATUS=%08lx DEBUG=%08lx DISCARD=%08lx/%08lx/%08lx/%08lx\n",
            (unsigned long)l->status,(unsigned long)l->debug,(unsigned long)l->discard[0],
            (unsigned long)l->discard[1],(unsigned long)l->discard[2],(unsigned long)l->discard[3]);
    }
    printf("RUNTIME VI=%08lx WIDTH=%lu HEIGHT=%lu STRIDE=%lu geometry_check=%u\n",
        (unsigned long)r.vi,(unsigned long)r.width,(unsigned long)r.height,
        (unsigned long)r.stride,r.geometry_check);
    printf("IDLE ctrl=%08lx addr=%08lx:%08lx ACTIVE ctrl=%08lx addr=%08lx:%08lx\n",
        (unsigned long)r.idle_ctrl,(unsigned long)r.idle_hi,(unsigned long)r.idle_lo,
        (unsigned long)r.active_ctrl,(unsigned long)r.active_hi,(unsigned long)r.active_lo);
    printf("STATUS=%08lx DEBUG=%08lx->%08lx END=%08lx:%08lx STOP=%08lx\n",
        (unsigned long)r.status,(unsigned long)r.debug_before,(unsigned long)r.debug_after,
        (unsigned long)r.end_hi,(unsigned long)r.end_lo,(unsigned long)r.stop_ctrl);
    if(r.result || !r.muted || !r.stopped || !rt_mapping_ok()) {
        static const char *names[]={"pass","gate","initial state","disabled latch","active latch",
            "stream enable","ACK timeout/error","frame evidence","stop/quiet","memory gate","runtime geometry changed"};
        if(r.result<sizeof names/sizeof names[0]) printf("Stage: %s\n",names[r.result]);
        puts("No export. Cold power-cycle before any further CSI tests.");return 20;
    }
    unsigned changed=0,rows=0,tail=0,row=0;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN;i+=4) {
        unsigned diff=read_le32(rt_base+C790_CAP_OFF+i)!=C790_CAP_FILL;
        if(i<r.lines*r.stride) {
            changed+=diff;row|=diff;
            if((i+4)%r.stride==0) {rows+=row;row=0;}
        } else tail+=diff;
    }
    uint32_t hash=rt_hash(C790_CAP_OFF),other=rt_hash(C790_FRAME_SLOT2_OFF);
    unsigned guards=rt_guards(1);
    printf("MEMORY rows=%u changed=%u tail=%u guards=%u hash=%08lx other=%08lx expected=%08lx\n",
        rows,changed,tail,guards,(unsigned long)hash,(unsigned long)other,
        (unsigned long)rt_boot.hash);
    if(rows!=r.lines || !changed || tail || guards || other!=rt_boot.hash ||
       !rt_mapping_ok()) {
        puts("Memory evidence failed; cold power-cycle, no export.");return 20;
    }
    FILE *f=fopen("RetroNFS:Pistorm/CM5-U10A.5.raw","wb");
    if(!f) return 20;
    unsigned count=(unsigned)fwrite((const void *)(uintptr_t)(rt_base+C790_CAP_OFF),
                                      1,C790_FRAME_SLOT_LEN,f);
    if(fclose(f)!=0 || count!=C790_FRAME_SLOT_LEN) return 20;
    puts("Verified bounded runtime frame saved. Cold power-cycle before reusing CSI.");
    return 0;
}

static int capture_frame(void)
{
    const struct c790_phy_ops ops={read_le32,write_le32,bridge_value,
        bridge_set_value,bridge_delay};
    struct c790_capture c={0};
    const struct c790_phy_hooks hooks={&c,c790_capture_prepare,
        c790_capture_observe,c790_capture_finish};
    struct c790_phy_report r;
    volatile uint32_t *mem;
    uint32_t w,h,vi,first,last,w2,h2,i,changed=0,guard=0;
    int pcie;
    FILE *f;
    if(dma_info(&c.base)) return 20;
    pcie=c790_capture_pcie(&c,read_le32);
    printf("PCIE BAR2=%08lx:%08lx REMAP=%08lx:%08lx STATUS=%08lx MISC=%08lx\n",
           (unsigned long)c.pcie[1],(unsigned long)c.pcie[0],
           (unsigned long)c.pcie[3],(unsigned long)c.pcie[2],
           (unsigned long)c.pcie[4],(unsigned long)c.pcie[5]);
    if(!pcie) { puts("PCIE inbound window not confirmed; no DMA or RAM writes."); return 20; }
    if(!bridge_value(0x8520,1,&first)||!bridge_value(0x8522,1,&vi)||
       !bridge_value(0x8582,2,&w)||!bridge_value(0x8588,2,&h)||
       !bridge_value(0x8582,2,&w2)||!bridge_value(0x8588,2,&h2)||
       !bridge_value(0x8520,1,&last)) return 20;
    printf("Timing: %lux%lu repeat=%lux%lu VI=%02lx lock=%02lx/%02lx\n",
           (unsigned long)w,(unsigned long)h,(unsigned long)w2,(unsigned long)h2,
           (unsigned long)vi,(unsigned long)first,(unsigned long)last);
    if((first&0x87u)!=0x87u||(last&0x87u)!=0x87u||
       w!=w2||h!=h2||!c790_capture_geometry(&c,w&0x1fff,h&0x1fff,vi)) {
        puts("Unsupported or changing input geometry; no DMA or RAM writes.");
        return 20;
    }
    printf("CAPTURE %lux%lu stride=%lu length=%lu physical=%08lx encoded=%08lx:%08lx\n",
           (unsigned long)c.width,(unsigned long)c.height,(unsigned long)c.stride,
           (unsigned long)C790_CAP_LEN,(unsigned long)(c.base+C790_CAP_OFF),
           (unsigned long)c.addr_hi,(unsigned long)c.addr_lo);
    puts("One-shot test; cold-power-cycle after this command.");
    fflush(stdout);
    /* Uncached identity mapping reserved by the explicitly enabled overlay.
     * Do not touch RAM on a repeated attempt: check the clock is still off. */
    if(read_le32(0xf30180c4u)!=0) {
        puts("Receiver not in cold state; power-cycle before capture.");
        return 20;
    }
    mem=(volatile uint32_t *)(uintptr_t)c.base;
    for(i=0;i<C790_DMA_SIZE/4u;++i) mem[i]=C790_CAP_FILL;
    for(i=0;i<C790_DMA_SIZE/4u;++i) if(mem[i]!=C790_CAP_FILL) {
        puts("Reserved RAM pattern verification failed; no DMA."); return 20;
    }
    r=c790_phy_run_ex(&ops,&hooks);
    printf("CAPTURE result=%u phy=%u muted=%u touched=%u armed=%u ack=%u stopped=%u polls=%u\n",
           r.result,r.phy_touched,r.muted,c.touched,c.armed,c.ack,c.stopped,c.polls);
    printf("CH status=%08lx debug=%08lx frame_id=%08lx stop_ctrl=%08lx\n",
           (unsigned long)c.status,(unsigned long)c.debug,
           (unsigned long)c.frame_id,(unsigned long)c.ctrl_after);
    for(i=0;i<6;++i) printf("PROGRAM %lu=%08lx\n",(unsigned long)i,
                           (unsigned long)c.programmed[i]);
    printf("IDLE_LATCH=%u CTRL=%08lx ADDR=%08lx:%08lx LEN=%08lx STRIDE=%08lx\n",
           c.idle_latched,(unsigned long)c.idle[0],(unsigned long)c.idle[2],
           (unsigned long)c.idle[1],(unsigned long)c.idle[3],(unsigned long)c.idle[4]);
    printf("ZERO_IDLE=%u QUIET_SAMPLES=%u\n",c.zero_idle,c.quiet_samples);
    for(i=0;i<c.quiet_samples;++i)
        printf("QUIET %lu RX=%08lx STOP=%08lx STATUS=%08lx DISCARD=%08lx/%08lx/%08lx/%08lx\n",
            (unsigned long)i,(unsigned long)c.quiet[i][0],(unsigned long)c.quiet[i][1],
            (unsigned long)c.quiet[i][2],(unsigned long)c.quiet[i][3],
            (unsigned long)c.quiet[i][4],(unsigned long)c.quiet[i][5],
            (unsigned long)c.quiet[i][6]);
    printf("ACTIVE CTRL=%08lx HI=%08lx\n",
           (unsigned long)c.active_ctrl,(unsigned long)c.active_hi);
    for(i=0;i<4;++i) printf("DISCARD %lu=%08lx\n",(unsigned long)i,
                           (unsigned long)c.discard[i]);
    if(!r.muted || !c.stopped || !c.armed || !c.polls) {
        puts("Capture not safely completed; no buffer inspection. Power-cycle.");
        return 20;
    }
    for(i=0;i<C790_DMA_SIZE/4u;++i) if(mem[i]!=C790_CAP_FILL) {
        if(i>=C790_CAP_OFF/4u && i<(C790_CAP_OFF+C790_CAP_LEN)/4u) ++changed;
        else ++guard;
    }
    printf("BUFFER changed_words=%lu guard_changed_words=%lu\n",
           (unsigned long)changed,(unsigned long)guard);
    if(r.result||!c.ack||guard||!changed) {
        puts("Capture evidence incomplete; no raw file. Power-cycle.");
        return 20;
    }
    /* Export exactly the bounded region only after FE_ACK, mute,
     * disabled DMA and intact guards. Inspect channel order on host. */
    f=fopen("RetroNFS:Pistorm/CM5-U5B.3.raw","wb");
    if(!f) { puts("Cannot open raw output."); return 20; }
    i=(uint32_t)fwrite((const void *)(uintptr_t)(c.base+C790_CAP_OFF),1,C790_CAP_LEN,f);
    if(fclose(f)!=0||i!=C790_CAP_LEN) { puts("Raw output incomplete."); return 20; }
    puts("Raw capture saved to RetroNFS:Pistorm/CM5-U5B.3.raw; power-cycle before further tests.");
    return 0;
}

static int link_sample(struct c790_link_sample *s)
{
    return c790_link_read(bridge_value,s);
}
static struct restart_draw_context *settle_timer;
static struct c790_clock_sample settle_now(void)
{
    return restart_clock_read(settle_timer);
}
/* Require the same guest HVS resource exported for VideoCore.card and
 * the verified containing VC7 window before any HVS access. */
static uint32_t hvs_version;
static int screen_hvs_preflight(void)
{
    static const uint32_t window[]={0x10u,0x7c000000u,0xf4000000u,0x02000000u};
    static const uint32_t reg[]={C790_HVS_BASE,0x0001a000u};
    ULONG n;
    APTR key=open_key("/emu68/bcm2712-mmio");
    int ok=match_cells(key,"soc-vc7",window,4);
    close_key(key);
    key=open_key("/emu68/bcm2712-hvs");
    ok=ok && match_cells(key,"reg",reg,2);
    const unsigned char *v=property(key,"version",&n);
    hvs_version=v && n==4?c790_dma_be32(v):0;
    close_key(key);
    ok=ok && ((hvs_version&0xffu)==0x53u || (hvs_version&0xffu)==0x54u);
    printf("HVS preflight=%u base=%08lx dt_version=%08lx\n",
           (unsigned)ok,(unsigned long)C790_HVS_BASE,(unsigned long)hvs_version);
    if(!ok) {
        dump_path("/emu68/bcm2712-mmio");
        dump_path("/emu68/bcm2712-hvs");
    }
    return ok;
}
static struct c790_hvs_sample screen_hvs_sample(void)
{
    return c790_hvs_read(read_le32,hvs_version);
}
static int native_boot_proof(struct c790_frame_report *report)
{
    const uint32_t one[]={1};
    ULONG n=0;
    APTR key=open_key("/emu68");
    struct c790_frame_report f;
    int ok=match_cells(key,"c790-boot-native-full",one,1) &&
        !property(key,"c790-runtime-capture",&n) &&
        !property(key,"c790-runtime-restart",&n) &&
        !property(key,"enable-ppc",&n);
    const unsigned char *p=property(key,"c790-boot-frame-result",&n);
    ok=ok && c790_frame_decode(p,n,&f) && (f.version==10 || f.version==11) &&
        !f.result && !f.phy_result && f.stopped==1 && f.muted==1 &&
        f.command_after==0x142 && !f.guards && !f.first_tail_changed &&
        !f.second_tail_changed && c790_run_export_ok(&f);
    p=property(key,"c790-isolation-result",&n);
    ok=ok && p && n==88 && c790_dma_be32(p)==1 && !c790_dma_be32(p+4) &&
        c790_dma_be32(p+12)==c790_dma_be32(p+20) && !memcmp(p+28,p+68,20);
    close_key(key);
    if(ok && report) *report=f;
    return ok;
}

static int fresh_capture(void *context)
{
    return restart_audit(29,context);
}

static int fresh_memory_ok(const struct c790_fresh_frame *f,unsigned scratch,unsigned scratch2)
{
    const struct c790_phy_ops p={read_le32,0,bridge_value,0,bridge_delay};
    struct c790_rt_latch l;
    if(!f->valid || !rt_mapping_ok() || !c790_rt_quiet(&p) ||
       (p.read(C790_CSI+0x28u)&1u)) return 0;
    c790_rt_snapshot(&p,&l);
    if(!c790_rt_same_latch(&l,&f->latch)) return 0;
    const uint32_t h0=rt_hash(C790_CAP_OFF),h1=rt_hash(C790_FRAME_SLOT2_OFF);
    const unsigned guards=rt_guards_pair(1,scratch,scratch2);
    c790_rt_snapshot(&p,&l);
    const int ok=h0==f->hash0 && h1==f->hash1 && !guards &&
        rt_mapping_ok() && c790_rt_same_latch(&l,&f->latch) && c790_rt_quiet(&p);
    printf("FRESH_MEMORY slot0=%08lx slot1=%08lx guards=%u scratch_bytes=%u scratch2_bytes=%u stopped=%u\n",
        (unsigned long)h0,(unsigned long)h1,guards,scratch,scratch2,(unsigned)ok);
    return ok;
}

static int fresh_boot_proof(void)
{
    const uint32_t one[]={1};
    ULONG n;
    APTR key=open_key("/emu68");
    const int ok=match_cells(key,"c790-runtime-present",one,1) &&
        match_cells(key,"c790-runtime-restart",one,1) &&
        match_cells(key,"c790-boot-restart-pair",one,1) &&
        !property(key,"c790-runtime-capture",&n) &&
        !property(key,"enable-ppc",&n) &&
        !property(key,"c790-boot-native-full",&n);
    close_key(key);
    return ok && validated_boot_frame(&rt_base,&rt_boot) && rt_boot.version==7;
}

struct overlap_context {
    struct c790_fresh_frame f;
    uint32_t active_hash;
    unsigned b_touched,verified;
};
static int overlap_capture(void *context,struct c790_present_watch *watch)
{
    struct overlap_context *c=context;
    if(!c || !watch || rt_overlap_watch) return 20;
    /* Capture into the original two DMA slots only. A is never a
     * DMA destination or a CPU write target during this callback. */
    rt_overlap_watch=watch;
    const int rc=restart_audit(29,&c->f);
    rt_overlap_watch=NULL;
    if(rc || !c790_present_watch_proven(watch) ||
       !c790_present_watch_sample(watch,0,0) ||
       !c790_present_overlap_layout(&c->f.image) ||
       !fresh_memory_ok(&c->f,C790_OVERLAP_BYTES,0) ||
       !c790_present_gray(watch->io) ||
       !c790_present_watch_sample(watch,0,0)) {
        puts("DISPLAYOVERLAP: capture or overlap evidence rejected; no B copy or flip.");
        return 20;
    }
    /* The receiver is stopped and muted; only B is written, and
     * it has never been referenced by the installed list. */
    struct c790_present_copy r;
    const unsigned status=c790_present_copy_frame_to(watch->io,&c->f.image,
        c->f.hash1,C790_PRESENT_ADDR_B,&r);
    c->b_touched=r.touched;
    c->active_hash=r.active_hash;
    printf("DISPLAYOVERLAP copy result=%u dest=%08lx bytes=%u active_hash=%08lx dest_hash=%08lx mismatch=%u touched=%u\n",
        status,(unsigned long)C790_PRESENT_ADDR_B,C790_OVERLAP_BYTES,
        (unsigned long)r.active_hash,(unsigned long)r.dest_hash,r.mismatch,r.touched);
    c->verified=status==C790_PRESENT_COPY_OK &&
        fresh_memory_ok(&c->f,C790_OVERLAP_BYTES,C790_OVERLAP_BYTES) &&
        c790_present_live_frame_check(watch->io,c->active_hash) &&
        c790_present_watch_sample(watch,0,0);
    return c->verified?0:20;
}
static int display_overlap(const struct c790_present_io *io)
{
    const struct c790_present_image im={C790_OVERLAP_W,C790_OVERLAP_H,C790_OVERLAP_PITCH};
    struct overlap_context c={0};
    const struct c790_phy_ops p={read_le32,0,bridge_value,0,bridge_delay};
    unsigned safe=1;
    /* Caller just completed the full boot/restart audit with every
     * guard intact and RTG selected. Recheck before the gray fill. */
    if(!rt_mapping_ok() || !c790_present_rtg(io) ||
       io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END ||
       !c790_rt_quiet(&p) || p.read(C790_CSI+0x28u)!=0 ||
       !stage_memory_ok() || !rt_mapping_ok() ||
       !c790_present_gray_prepare(io)) {
        puts("DISPLAYOVERLAP: A setup failed; no list publication. Cold boot.");
        return 20;
    }
    int rc=20;
    if(stage_memory_except(C790_OVERLAP_BYTES) && rt_mapping_ok() &&
       c790_present_gray(io))
        rc=c790_screen_overlap(io,&im,&safe,overlap_capture,&c);
    if(!safe || !c.verified || !c.b_touched ||
       !rt_mapping_ok() || !c790_present_rtg(io) ||
       io->read(C790_PRESENT_BLANK)!=C790_PRESENT_END ||
       !fresh_memory_ok(&c.f,C790_OVERLAP_BYTES,C790_OVERLAP_BYTES) ||
       !c790_present_live_frame_check(io,c.active_hash)) {
        puts("DISPLAYOVERLAP: unproven capture/display/buffer restoration; retain scratch. Cold power-cycle required.");
        return 20;
    }
    puts("DISPLAYOVERLAP immutable=1 source_match=1");
    /* Both known buffers are retired by the four-advance RTG drain.
     * Prove stopped memory first, then remove only their used extents. */
    for(unsigned i=0;i<C790_OVERLAP_BYTES;i+=4u) {
        io->write(C790_PRESENT_ADDR+i,C790_CAP_FILL);
        io->write(C790_PRESENT_ADDR_B+i,C790_CAP_FILL);
    }
    const int guards_ok=fresh_memory_ok(&c.f,0,0);
    const int mapping_ok=rt_mapping_ok();
    printf("DISPLAYOVERLAP final memory=%u mapping=%u result=%u\n",
        (unsigned)guards_ok,(unsigned)mapping_ok,!rc && guards_ok && mapping_ok?0u:1u);
    if(rc || !guards_ok || !mapping_ok) {
        puts("DISPLAYOVERLAP: failed diagnostic; cold power-cycle before retry.");
        return 20;
    }
    return 0;
}
static int display_test(int frame,int fresh,int dual,int overlap)
{
    const char *name=overlap?"DISPLAYOVERLAP":dual?"DISPLAYFLIP":fresh?"DISPLAYFRESH":frame?"DISPLAYFRAME":"DISPLAYTEST";
    ULONG n=0;
    if(!(fresh?fresh_boot_proof():native_boot_proof(&rt_boot)) || dma_info(&rt_base) ||
       rt_base!=0x3b000000u || rt_boot.base!=rt_base ||
       rt_boot.length!=C790_FRAME_SLOT_LEN || !screen_hvs_preflight() ||
       hvs_version!=C790_PRESENT_VERSION) {
        printf("%s: missing exact qualified boot/layout/D0 proof; no writes.\n",name);
        return 20;
    }
    struct c790_present_image im=frame?
        (struct c790_present_image){rt_boot.width,rt_boot.height,rt_boot.stride}:
        (struct c790_present_image){C790_PRESENT_W,C790_PRESENT_H,C790_PRESENT_PITCH};
    if(!c790_present_layout(&im) || (frame && !c790_present_frame_layout(&im))) {
        printf("%s: unsupported packed frame geometry; no writes.\n",name);
        return 20;
    }
    APTR key=open_key("/emu68");
    const unsigned char *p=property(key,"vc4-mem",&n);
    const struct c790_present_io io={read_le32,write_le32,
        p && n==8?c790_dma_be32(p):0,p && n==8?c790_dma_be32(p+4):0};
    close_key(key);
    c790_pcie_audit_read(&rt_mapping,read_le32);
    unsigned safe=1;
    if(io.read(C790_HVS_BASE)!=C790_PRESENT_VERSION) {
        printf("%s: actual HVS version mismatch; no writes.\n",name);
        return 20;
    }
    printf("%s RTG candidate ctrl=%08lx head=%08lx first=%08lx fb=%08lx pitch=%lu vc=%08lx:%08lx\n",
           name,(unsigned long)io.read(C790_PRESENT_CTRL),(unsigned long)io.read(C790_PRESENT_HEAD),
           (unsigned long)io.read(C790_PRESENT_RTG),(unsigned long)io.read(C790_PRESENT_RTG+24u),
           (unsigned long)io.read(C790_PRESENT_RTG+28u),(unsigned long)io.vcbase,(unsigned long)io.vcsize);
    if(!rt_mapping_ok() || !c790_present_rtg(&io) ||
       io.read(C790_PRESENT_BLANK)!=C790_PRESENT_END ||
       (fresh?restart_audit(0,NULL)!=0:!stage_memory_ok())) {
        printf("%s: live mapping, RTG plane or stopped memory mismatch; no writes.\n",name);
        return 20;
    }
    if(overlap) return display_overlap(&io);
    struct c790_fresh_frame f={0};
    if(fresh) {
        if(c790_screen_capture(&io,fresh_capture,&f) ||
           !fresh_memory_ok(&f,0,0) || !c790_present_rtg(&io) ||
           io.read(C790_PRESENT_BLANK)!=C790_PRESENT_END) {
            puts("DISPLAYFRESH: fresh stopped proof or RTG return failed; no list publication. Cold boot before retry.");
            return 20;
        }
        im=f.image;
    }
    const unsigned bytes=im.pitch*im.height;
    const uint32_t expected=fresh?f.hash1:rt_boot.hash;
    unsigned prepared=0,scratch2=0;
    uint32_t active_hash=0;
    if(frame) {
        struct c790_present_copy r;
        const unsigned status=c790_present_copy_frame(&io,&im,expected,&r);
        printf("%s copy result=%u source=%08lx dest=%08lx width=%u height=%u pitch=%u bytes=%u "
               "slot_hash=%08lx expected=%08lx active_hash=%08lx dest_hash=%08lx nonzero_words=%u tail_errors=%u mismatch=%u touched=%u\n",
               name,status,(unsigned long)C790_PRESENT_SOURCE,(unsigned long)C790_PRESENT_ADDR,
               im.width,im.height,im.pitch,bytes,(unsigned long)r.slot_hash,(unsigned long)expected,
               (unsigned long)r.active_hash,(unsigned long)r.dest_hash,r.nonzero_words,r.tail_errors,r.mismatch,r.touched);
        if(!r.touched) {
            puts(status==C790_PRESENT_COPY_BLACK?
                 "Presentation source is entirely black; no scratch or list writes. Cold boot before retry.":
                 "Presentation source verification rejected; no scratch or list writes.");
            return 20;
        }
        prepared=status==C790_PRESENT_COPY_OK;
        active_hash=r.active_hash;
    } else {
        /* CPU-only temporary pattern in the upper, excluded reservation. */
        for(unsigned i=0;i<bytes;i+=4u)
            write_le32(C790_PRESENT_ADDR+i,c790_present_word(i));
        unsigned bad=0;
        for(unsigned i=0;i<bytes;i+=4u)
            if(read_le32(C790_PRESENT_ADDR+i)!=c790_present_word(i)) ++bad;
        printf("DISPLAYTEST pattern=%08lx bytes=%u mismatch=%u\n",
               (unsigned long)C790_PRESENT_ADDR,bytes,bad);
        prepared=!bad;
    }
    struct c790_present_pair pair={0};
    if(dual && prepared) {
        if(!fresh_memory_ok(&f,bytes,0) || !c790_present_rtg(&io) ||
           io.read(C790_PRESENT_BLANK)!=C790_PRESENT_END) {
            puts("DISPLAYFLIP: stopped proof changed before second buffer; retain scratch. Cold boot.");
            return 20;
        }
        prepared=c790_present_pair_prepare(&io,&im,active_hash,&pair);
        if(pair.touched) scratch2=bytes;
        printf("DISPLAYFLIP buffers result=%u a=%08lx b=%08lx bytes=%u normal=%08lx alternate=%08lx mismatch=%u touched=%u\n",
            !prepared,(unsigned long)C790_PRESENT_ADDR,(unsigned long)C790_PRESENT_ADDR_B,
            bytes,(unsigned long)pair.normal_hash,(unsigned long)pair.alternate_hash,
            pair.mismatch,pair.touched);
    }
    int rc=20;
    /* Check all exact guard extents and both full source slots before
     * publishing any GPU reference. */
    if(prepared && rt_mapping_ok() && (fresh?fresh_memory_ok(&f,bytes,scratch2):stage_memory_except(bytes)) &&
       (!dual || c790_present_pair_check(&io,&im,active_hash,&pair)))
        rc=dual?c790_screen_flip(&io,&im,&safe):c790_screen_present(&io,&im,&safe);
    if(!safe) {
        printf("%s FATAL: display-list restoration unproven; image retained; cold power-cycle required.\n",name);
        return 20;
    }
    if(fresh && (!fresh_memory_ok(&f,bytes,scratch2) ||
       (dual && (!c790_present_rtg(&io) || io.read(C790_PRESENT_BLANK)!=C790_PRESENT_END)))) {
        printf("%s: stopped ownership or guard proof changed; scratch retained. Cold power-cycle.\n",name);
        return 20;
    }
    if(dual && scratch2 && prepared) {
        const int match=c790_present_pair_check(&io,&im,active_hash,&pair);
        printf("DISPLAYFLIP immutable=%u normal=%08lx alternate=%08lx mismatch=%u\n",
            match,(unsigned long)pair.normal_hash,(unsigned long)pair.alternate_hash,pair.mismatch);
        if(!match) rc=20;
    }
    /* No hardware reference was installed, or the exact saved list was
     * restored following confirmed RTG scanout advances. */
    for(unsigned i=0;i<bytes;i+=4u)
        write_le32(C790_PRESENT_ADDR+i,C790_CAP_FILL);
    for(unsigned i=0;i<scratch2;i+=4u)
        write_le32(C790_PRESENT_ADDR_B+i,C790_CAP_FILL);
    const int guards_ok=fresh?fresh_memory_ok(&f,0,0):stage_memory_ok();
    const int mapping_ok=rt_mapping_ok();
    printf("%s final memory=%u mapping=%u result=%u\n",
           name,(unsigned)guards_ok,(unsigned)mapping_ok,!rc && guards_ok && mapping_ok?0u:1u);
    if(!guards_ok || !mapping_ok)
        printf("%s: final containment mismatch; do not retry before cold boot.\n",name);
    return !rc && guards_ok && mapping_ok?0:20;
}

static int screen_link(int settle,int policy,int owner,int follow)
{
    int ok=native_boot_proof(NULL);
    if(!ok) {
        puts("SCREENLINK: requires successful stopped native full-rate boot.");
        return 20;
    }
    uint32_t id;
    if(!bridge_value(0,2,&id) || (id&0xff00u)) {
        puts("SCREENLINK: unexpected or unreadable bridge ID.");
        return 20;
    }
    if((owner || follow) && !screen_hvs_preflight()) return 20;
    if(!settle && !policy && !owner && !follow) return c790_screen_watch_link(link_sample);
    settle_timer=calloc(1,sizeof *settle_timer);
    if(!settle_timer) return 20;
    restart_clock_open(settle_timer);
    int rc=20;
    if(settle_timer->clock_valid)
        rc=follow?c790_screen_follow(link_sample,settle_now,screen_hvs_sample):
           owner?c790_screen_owner(link_sample,settle_now,screen_hvs_sample):
           policy?c790_screen_policy(link_sample,settle_now):
                  c790_screen_settle(link_sample,settle_now);
    else puts(follow?"SCREENFOLLOW: E-Clock unavailable.":owner?"SCREENOWNER: E-Clock unavailable.":policy?"SCREENPOLICY: E-Clock unavailable.":"SCREENSETTLE: E-Clock unavailable.");
    restart_clock_close(settle_timer);
    free(settle_timer);settle_timer=NULL;
    return rc;
}

static int register_preflight(int mode)
{
    const int displayoverlap=mode==47;
    const int displayflip=mode==46;
    const int displayfresh=mode==45 || displayflip || displayoverlap;
    const int displayframe=mode==44 || displayfresh;
    const int display=mode==43 || displayframe;
    const int follow=mode==42;
    const int owner=mode==41;
    const int policy=mode==40;
    const int settle=mode==39;
    const int link=mode==38 || settle || policy || owner || follow || display;
    if(link) mode=displayfresh?5:3;
    static const uint32_t mapping[] = {
        0x1f, 0, 0xf3000000u, 0x00400000u
    };
    static const uint32_t gpio[] = {
        0xc0, 0x400d0000u, 0, 0x0000c000u,
        0xc0, 0x400e0000u, 0, 0x0000c000u,
        0xc0, 0x400f0000u, 0, 0x0000c000u
    };
    static const uint32_t i2c6[] = {
        0xc0, 0x40088000u, 0, 0x1000
    };
    static const uint32_t clocks[] = {0xc0,0x40018000u,0,0x10038u};
    static const uint32_t csi0[] = {
        0xc0,0x40110000u,0,0x100u,0xc0,0x40114000u,0,0x100u,
        0xc0,0x40120000u,0,0x100u,0xc0,0x40124000u,0,0x1000u
    };
    static const uint32_t dsi0[] = {
        0xc0,0x40118000u,0,0x1000u,0xc0,0x4011c000u,0,0x1000u,
        0xc0,0x40120000u,0,0x1000u
    };
    static const struct { unsigned off; const char *name; } regs[] = {
        {0x00, "IC_CON"}, {0x04, "IC_TAR"},
        {0x14, "IC_SS_SCL_HCNT"}, {0x18, "IC_SS_SCL_LCNT"},
        {0x1c, "IC_FS_SCL_HCNT"}, {0x20, "IC_FS_SCL_LCNT"},
        {0x30, "IC_INTR_MASK"}, {0x34, "IC_RAW_INTR_STAT"},
        {0x6c, "IC_ENABLE"}, {0x70, "IC_STATUS"},
        {0x74, "IC_TXFLR"}, {0x78, "IC_RXFLR"},
        {0x80, "IC_TX_ABRT_SOURCE"}, {0x9c, "IC_ENABLE_STATUS"},
        {0xf4, "IC_COMP_PARAM_1"}, {0xf8, "IC_COMP_VERSION"}
    };
    static const unsigned pins[] = {34, 38, 39, 51, 52};
    APTR key = open_key("/emu68/bcm2712-mmio");
    int ok = match_cells(key, "rp1", mapping, 4);
    unsigned i;
    uint32_t type;
    close_key(key);
    key = open_key("/__symbols__");
    ok = ok && symbol_reg_matches(key, "rp1_gpio", gpio, 12) &&
         symbol_reg_matches(key, "i2c_csi_dsi0", i2c6, 4);
    if (mode>=4)
        ok = ok && symbol_reg_matches(key,"rp1_clocks",clocks,4) &&
             symbol_reg_matches_mode(key,"rp1_csi0",csi0,16,1);
    if (mode>=5)
        ok = ok && symbol_reg_matches_mode(key,"rp1_dsi0",dsi0,12,1);
    close_key(key);
    if (!ok) {
        puts("Unexpected RP1 mappings; no MMIO accessed.");
        dump_path("/emu68/bcm2712-mmio");
        key = open_key("/__symbols__");
        if (key) {
            dump_symbol(key,"rp1_gpio");
            dump_symbol(key,"i2c_csi_dsi0");
            if (mode>=4) {
                dump_symbol(key,"rp1_clocks");
                dump_symbol(key,"rp1_csi0");
            }
            if (mode>=5) {
                dump_symbol(key,"rp1_dsi0");
                dump_symbol(key,"dsi0");
            }
            close_key(key);
        }
        return 20;
    }
    key = open_key("/emu68/unicam");
    if (key) {
        ULONG n;
        const unsigned char *p = property(key, "status", &n);
        ok = p && n == 9 && !memcmp(p, "disabled", 9);
        close_key(key);
        if (!ok) {
            puts("Unicam configuration present; disable its overlay and reboot.");
            return 20;
        }
    }

    if (display) return display_test(displayframe,displayfresh,displayflip,displayoverlap);
    if (mode==2) return bridge_init();
    if (mode==3) return link?screen_link(settle,policy,owner,follow):bridge_status();
    if (mode>=9 && mode<=37) return restart_audit(mode-9,NULL);
    if (mode==8) return runtime_capture();
    if (mode==7) return capture_frame();
    if (mode==6) return receiver_phy();
    if (mode>=4) return receiver_status(mode==5);
    if (mode==1) {
        const struct c790_io io = {read_le32, write_le32};
        struct c790_report r;
        puts("CM5-U2B: temporary I2C6 chip ID transaction.");
        /* No AmigaOS task switches during the bounded transaction.
         * Do not disable interrupts or call DOS while forbidden. */
        Forbid();
        r = c790_chip_id(&io);
        Permit();
        printf("Controller type=%08lx, result=%u, touched=%d, restored=%d\n",
               (unsigned long)r.type, (unsigned)r.result, r.touched, r.restored);
        printf("RAW=%08lx ABRT=%08lx STATUS=%08lx TX=%lu RX=%lu\n",
               (unsigned long)r.raw, (unsigned long)r.abort_source,
               (unsigned long)r.status, (unsigned long)r.tx, (unsigned long)r.rx);
        if (r.result==C790_OK || r.result==C790_WRONG_ID)
            printf("TC358743 CHIPID=%04lx (revision=%02lx)\n",
                   (unsigned long)r.id, (unsigned long)(r.id&255u));
        if (r.touched && !r.restored)
            puts("RESTORE FAILED: power-cycle before any further tests.");
        if (!r.touched)
            puts("Preconditions not met; no writes performed.");
        if (r.result==C790_OK && r.restored) {
            puts("PASS: TC358743 response and original configuration restored.");
            return 0;
        }
        return 20;
    }

    puts("CM5-U2A: read-only register inspection; no pin or I2C changes.");
    /* RP1 bank 2 covers GPIO34..53. GPIO51/52 are another possible
     * I2C6 mux route: report them but never configure them. */
    for (i = 0; i < sizeof(pins)/sizeof(pins[0]); ++i) {
        unsigned pin = pins[i], local = pin - 34;
        uint32_t status = read_le32(0xf30d8000u + 8u*local);
        uint32_t ctrl = read_le32(0xf30d8004u + 8u*local);
        uint32_t pad = read_le32(0xf30f8004u + 4u*local);
        printf("GPIO%u status=%08lx ctrl=%08lx pad=%08lx fsel=%u\n",
               pin, (unsigned long)status, (unsigned long)ctrl,
               (unsigned long)pad, (unsigned)(ctrl & 31u));
    }
    printf("RIO2 OUT=%08lx OE=%08lx IN=%08lx\n",
           (unsigned long)read_le32(0xf30e8000u),
           (unsigned long)read_le32(0xf30e8004u),
           (unsigned long)read_le32(0xf30e8008u));

    type = read_le32(0xf30880fcu);
    printf("I2C6 IC_COMP_TYPE=%08lx\n", (unsigned long)type);
    if (type != 0x44570140u) {
        puts("Unexpected controller ID; stopping without further I2C reads.");
        return 20;
    }
    for (i = 0; i < sizeof(regs)/sizeof(regs[0]); ++i)
        printf("I2C6 %-19s %08lx\n", regs[i].name,
               (unsigned long)read_le32(0xf3088000u + regs[i].off));
    puts("Preflight complete. No I2C transaction or register writes performed.");
    return 0;
}

int main(int argc, char **argv)
{
    if(argc==2 && c790_cli_match(argv[1],"SCREENWATCH")) {
        puts("C790Probe CM5-U17E");
        return c790_screen_watch();
    }
    if(argc==2 && c790_cli_match(argv[1],"SCREENTEST")) {
        puts("C790Probe CM5-U17E");
        return c790_screen_test();
    }
    static const char *const syms[] = {
        "rp1", "rp1_clocks", "rp1_gpio", "rp1_csi0", "rp1_csi1",
        "rp1_dsi0", "dsi0",
        "i2c_csi_dsi0", "i2c_csi_dsi1", "rp1_i2c0", "rp1_i2c6",
        "rp1_i2c0_0_1", "rp1_i2c6_38_39", "cam0_clk", "cam1_clk",
        "cam0_reg", "cam1_reg", "hvs"
    };
    ULONG n;
    unsigned i;
    int bcm2712 = 0;
    APTR root, symbols, mmio, emu68;
    const unsigned char *p;

    int displayoverlap = argc == 2 && c790_cli_match(argv[1], "DISPLAYOVERLAP");
    int displayflip = argc == 2 && c790_cli_match(argv[1], "DISPLAYFLIP");
    int displayfresh = displayoverlap || displayflip || (argc == 2 && c790_cli_match(argv[1], "DISPLAYFRESH"));
    int displayframe = argc == 2 && c790_cli_match(argv[1], "DISPLAYFRAME");
    int displaytest = argc == 2 && c790_cli_match(argv[1], "DISPLAYTEST");
    int screenfollow = argc == 2 && c790_cli_match(argv[1], "SCREENFOLLOW");
    int screenowner = argc == 2 && c790_cli_match(argv[1], "SCREENOWNER");
    int screenpolicy = argc == 2 && c790_cli_match(argv[1], "SCREENPOLICY");
    int screensettle = argc == 2 && c790_cli_match(argv[1], "SCREENSETTLE");
    int screenlink = displayfresh || displayframe || displaytest || screenfollow || screenowner || screenpolicy || screensettle || (argc == 2 && c790_cli_match(argv[1], "SCREENLINK"));
    int mmio_requested = argc == 2 && c790_cli_match(argv[1], "MMIO");
    int read_id = argc == 2 && c790_cli_match(argv[1], "READID");
    int init = argc == 2 && c790_cli_match(argv[1], "INIT");
    int status = argc == 2 && c790_cli_match(argv[1], "STATUS");
    int rxcheck = argc == 2 && c790_cli_match(argv[1], "RXCHECK");
    int rxtrial = argc == 2 && c790_cli_match(argv[1], "RXTRIAL");
    int rxphy = argc == 2 && c790_cli_match(argv[1], "RXPHY");
    int dmainfo = argc == 2 && c790_cli_match(argv[1], "DMAINFO");
    int dmaaudit = argc == 2 && c790_cli_match(argv[1], "DMAAUDIT");
    int runtimecapture = argc == 2 && c790_cli_match(argv[1], "RUNTIMECAPTURE");
    int restarttimed = argc == 2 && c790_cli_match(argv[1], "RESTARTTIMED");
    int restarttimedbyte = argc == 2 && c790_cli_match(argv[1], "RESTARTTIMEDBYTE");
    int restartmicro = argc == 2 && c790_cli_match(argv[1], "RESTARTMICRO");
    int restartearlystress = argc == 2 && c790_cli_match(argv[1], "RESTARTEARLYSTRESS");
    int restartearlyview = argc == 2 && c790_cli_match(argv[1], "RESTARTEARLYVIEW");
    int restartearlyrgb = argc == 2 && c790_cli_match(argv[1], "RESTARTEARLYRGB");
    int restartearlycopy = argc == 2 && c790_cli_match(argv[1], "RESTARTEARLYCOPY");
    int restartearlylong = argc == 2 && c790_cli_match(argv[1], "RESTARTEARLYLONG");
    int restartearly = argc == 2 && c790_cli_match(argv[1], "RESTARTEARLY");
    int restartrearm = argc == 2 && c790_cli_match(argv[1], "RESTARTREARM");
    int restartphase = argc == 2 && c790_cli_match(argv[1], "RESTARTPHASE");
    int restartedge = argc == 2 && c790_cli_match(argv[1], "RESTARTEDGE");
    int restartcadence = argc == 2 && c790_cli_match(argv[1], "RESTARTCADENCE");
    int restartspin = argc == 2 && c790_cli_match(argv[1], "RESTARTSPIN");
    int restartquick = argc == 2 && c790_cli_match(argv[1], "RESTARTQUICK");
    int restarthandoff = argc == 2 && c790_cli_match(argv[1], "RESTARTHANDOFF");
    int restartfast = argc == 2 && c790_cli_match(argv[1], "RESTARTFAST");
    int restartpipe = argc == 2 && c790_cli_match(argv[1], "RESTARTPIPE");
    int restartlive = argc == 2 && c790_cli_match(argv[1], "RESTARTLIVE");
    int restartdraw = argc == 2 && c790_cli_match(argv[1], "RESTARTDRAW");
    int restartdrain = argc == 2 && c790_cli_match(argv[1], "RESTARTDRAIN");
    int restartoverlap = argc == 2 && c790_cli_match(argv[1], "RESTARTOVERLAP");
    int restartview = argc == 2 && c790_cli_match(argv[1], "RESTARTVIEW");
    int restartlong = argc == 2 && c790_cli_match(argv[1], "RESTARTLONG");
    int restartrun = argc == 2 && c790_cli_match(argv[1], "RESTARTRUN");
    int restartpair = argc == 2 && c790_cli_match(argv[1], "RESTARTPAIR");
    int restartcapture = argc == 2 && c790_cli_match(argv[1], "RESTARTCAPTURE");
    int restartstage = argc == 2 && c790_cli_match(argv[1], "RESTARTSTAGE");
    int restartaudit = argc == 2 && c790_cli_match(argv[1], "RESTARTAUDIT");
    int runtimeaudit = argc == 2 && c790_cli_match(argv[1], "RUNTIMEAUDIT");
    int bootframe = argc == 2 && c790_cli_match(argv[1], "BOOTFRAME");
    int capture = argc == 2 && c790_cli_match(argv[1], "CAPTURE");
    if (argc != 1 && !screenlink && !mmio_requested && !read_id && !init && !status && !rxcheck && !rxtrial && !rxphy && !dmainfo && !dmaaudit && !capture && !bootframe && !runtimeaudit && !runtimecapture && !restartaudit && !restartstage && !restartcapture && !restartpair && !restartrun && !restartlong && !restartview && !restartoverlap && !restartdrain && !restartdraw && !restartlive && !restartpipe && !restartfast && !restarttimed && !restarttimedbyte && !restartmicro && !restarthandoff && !restartquick && !restartspin && !restartcadence && !restartedge && !restartphase && !restartrearm && !restartearly && !restartearlylong && !restartearlycopy && !restartearlyrgb && !restartearlyview && !restartearlystress) {
        puts("Usage: C790Probe [DISPLAYOVERLAP|DISPLAYFLIP|DISPLAYFRESH|DISPLAYFRAME|DISPLAYTEST|SCREENFOLLOW|SCREENOWNER|SCREENPOLICY|SCREENSETTLE|SCREENLINK|SCREENWATCH|SCREENTEST|MMIO|READID|INIT|STATUS|RXCHECK|RXTRIAL|RXPHY|DMAINFO|DMAAUDIT|CAPTURE|BOOTFRAME|RUNTIMEAUDIT|RUNTIMECAPTURE|RESTARTAUDIT|RESTARTSTAGE|RESTARTCAPTURE|RESTARTPAIR|RESTARTRUN|RESTARTLONG|RESTARTVIEW|RESTARTOVERLAP|RESTARTDRAIN|RESTARTDRAW|RESTARTLIVE|RESTARTPIPE|RESTARTFAST|RESTARTTIMED|RESTARTTIMEDBYTE|RESTARTMICRO|RESTARTHANDOFF|RESTARTQUICK|RESTARTSPIN|RESTARTCADENCE|RESTARTEDGE|RESTARTPHASE|RESTARTREARM|RESTARTEARLY|RESTARTEARLYLONG|RESTARTEARLYCOPY|RESTARTEARLYRGB|RESTARTEARLYVIEW|RESTARTEARLYSTRESS]");
        return 20;
    }
    puts("C790Probe CM5-U17E");
    dtbase = OpenResource("devicetree.resource");
    if (!dtbase) {
        puts("devicetree.resource unavailable");
        return 20;
    }
    root = open_key("/");
    p = property(root, "compatible", &n);
    if (!p || !n || n > 1024) {
        puts("Root compatible property unavailable");
        close_key(root);
        return 20;
    }
    /* The compatible field is a sequence of NUL-terminated strings. */
    for (i = 0; i < n;) {
        const unsigned char *end = memchr(p+i, 0, n-i);
        if (!end) break;
        if (!strcmp((const char *)p+i, "brcm,bcm2712")) {
            bcm2712 = 1;
            break;
        }
        i = (unsigned)(end-p)+1;
    }
    dump_prop(root, "model", 1);
    dump_prop(root, "compatible", 1);
    close_key(root);
    if (!bcm2712) {
        puts("Not a BCM2712 device tree; stopping.");
        return 20;
    }

    if(!displayfresh && (screenlink || read_id || init || rxtrial || rxphy || capture || status || rxcheck || mmio_requested)) {
        const uint32_t marker[]={1};
        APTR key=open_key("/emu68");
        int runtime=match_cells(key,"c790-runtime-capture",marker,1) ||
            match_cells(key,"c790-boot-restart-pair",marker,1);
        close_key(key);
        if(runtime) {puts("Legacy CSI diagnostics disabled for qualified runtime/restart boot.");return 20;}
    }
    /* Serialize all CSI/bridge commands in this diagnostic tool. The
     * marker also rejects old mutating experiments during a U10A boot. */
    if(screenlink || mmio_requested || read_id || init || status || rxcheck || rxtrial || rxphy || capture || runtimecapture || restartaudit || restartstage || restartcapture || restartpair || restartrun || restartlong || restartview || restartoverlap || restartdrain || restartdraw || restartlive || restartpipe || restartfast || restarttimed || restarttimedbyte || restartmicro || restarthandoff || restartquick || restartspin || restartcadence || restartedge || restartphase || restartrearm || restartearly || restartearlylong || restartearlycopy || restartearlyrgb || restartearlyview || restartearlystress) {
        static char lockname[]="C790Probe.RuntimeCapture";
        struct MsgPort *port=CreateMsgPort();
        if(!port) return 20;
        Forbid();
        if(FindPort(lockname)) {Permit();DeleteMsgPort(port);return 20;}
        port->mp_Node.ln_Name=lockname;
        AddPort(port);
        Permit();
        int rc=register_preflight(displayoverlap?47:displayflip?46:displayfresh?45:displayframe?44:displaytest?43:screenfollow?42:screenowner?41:screenpolicy?40:screensettle?39:screenlink?38:restartearlystress?37:restartearlyview?36:restartearlyrgb?35:restartearlycopy?34:restartearlylong?33:restartearly?32:restartrearm?31:restartphase?30:restartedge?29:restartcadence?28:restartspin?27:restartquick?26:restarthandoff?25:restartmicro?24:restarttimedbyte?23:restarttimed?22:restartfast?21:restartpipe?20:restartlive?19:restartdraw?18:restartdrain?17:restartoverlap?16:restartview?15:restartlong?14:restartrun?13:restartpair?12:restartcapture?11:restartstage?10:restartaudit?9:runtimecapture?8:capture?7:rxphy?6:rxtrial?5:rxcheck?4:init?2:status?3:read_id?1:0);
        RemPort(port);DeleteMsgPort(port);
        return rc;
    }
    if (dmainfo) return dma_info(NULL);
    if (dmaaudit) return dma_audit();
    if (bootframe) return export_boot_frame();
    if (runtimeaudit) return runtime_audit();

    mmio = open_key("/emu68/bcm2712-mmio");
    puts("\n/emu68/bcm2712-mmio");
    dump_prop(mmio, "rp1", 0);
    dump_prop(mmio, "soc-vc7", 0);
    dump_prop(mmio, "soc-axi", 0);
    close_key(mmio);
    emu68 = open_key("/emu68");
    puts("\n/emu68");
    dump_prop(emu68, "unicam-mem", 0);
    close_key(emu68);
    emu68 = open_key("/emu68/unicam");
    puts("\n/emu68/unicam");
    dump_prop(emu68, "status", 1);
    dump_prop(emu68, "type", 0);
    dump_prop(emu68, "full-size", 0);
    dump_prop(emu68, "mode", 0);
    dump_prop(emu68, "bpp", 0);
    close_key(emu68);
    symbols = open_key("/__symbols__");
    if (!symbols) {
        puts("No /__symbols__ node; stopping.");
        return 20;
    }
    for (i = 0; i < sizeof(syms)/sizeof(syms[0]); ++i)
        dump_symbol(symbols, syms[i]);
    close_key(symbols);
    puts("\nDevice-tree discovery complete. No hardware was touched.");
    return 0;
}
