/* SPDX-License-Identifier: MIT
 * CM5-U1: read-only device-tree discovery for experimental C790 support.
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * No peripheral accesses, no capture, no resource or clock configuration.
 */
#include <exec/types.h>
#include <proto/exec.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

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

int main(void)
{
    static const char *const syms[] = {
        "rp1", "rp1_clocks", "rp1_gpio", "rp1_csi0", "rp1_csi1",
        "i2c_csi_dsi0", "i2c_csi_dsi1", "rp1_i2c0", "rp1_i2c6",
        "rp1_i2c0_0_1", "rp1_i2c6_38_39", "cam0_clk", "cam1_clk",
        "cam0_reg", "cam1_reg", "hvs"
    };
    ULONG n;
    unsigned i;
    int bcm2712 = 0;
    APTR root, symbols, mmio, emu68;
    const unsigned char *p;

    puts("C790Probe CM5-U1 (device tree only; no MMIO or I2C)");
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
