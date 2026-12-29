#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../src/bcm2712/c790_dma_path_test.h"

static struct c790_iso_window win;
static const struct c790_iso_window original={21,0x10,1,0,0xa8263480};
static uint16_t cmd;
static uint32_t regs[0x200/4],page[1024],excluded_page[1024];
static unsigned launches,mode;
static struct c790_path_report report;
static struct c790_path_prearm_report prearm;
static const unsigned offsets[]={0x100,0x104,0x108,0x10c,0x110,0x114,
    0x118,0x11c,0x120,0x124,0x128,0x12c,0x180,0x184,0x190,0x194};
static unsigned narrow_bme,irq_writes;
static uint32_t *field(unsigned off)
{
    switch(off) {
    case C790_ISO_LO:return &win.lo;
    case C790_ISO_HI:return &win.hi;
    case C790_ISO_RLO:return &win.rlo;
    case C790_ISO_RHI:return &win.rhi;
    case C790_ISO_MISC:return &win.misc;
    default:assert(0);return 0;
    }
}
static uint32_t ir(unsigned off){return *field(off);}
static void iw(unsigned off,uint32_t v)
{
    assert(!(cmd&4u) && !(regs[C790_PATH_CHEN/4]&255));
    *field(off)=v;
}
static uint16_t command(void){return cmd;}
static void set_command(uint16_t v)
{
    if(v&4u) assert(c790_iso_equal(win,original) ||
                   ((win.lo==0x3b000008 || win.lo==0x3b000007) && win.rlo==0x3b000001));
    if((v&4u) && !c790_iso_equal(win,original)) ++narrow_bme;
    cmd=v;
}
static int quiet(void){return !(regs[C790_PATH_CHEN/4]&255);}
static void delay(unsigned us){assert(us==10||us==1000);}
static uint32_t rd(unsigned off)
{
    assert(off<sizeof regs && !(off&3));
    assert(off!=0x184 && off!=0x194 && off!=C790_PATH_IRQ+4);
    if(off==0x180 || off==0x190) {
        if(!(regs[C790_PATH_CFG/4]&1u)) return UINT32_MAX;
        return regs[off/4]|C790_PATH_IRQ_RESERVED;
    }
    return regs[off/4];
}
static void wr(unsigned off,uint32_t v)
{
    assert(off<sizeof regs && !(off&3));
    assert(off!=0x184 && off!=0x194 && off!=C790_PATH_CLR+4);
    if(off==0x180 || off==0x190) {
        assert((regs[C790_PATH_CFG/4]&3u)==1u && !(v&C790_PATH_IRQ_RESERVED));
        ++irq_writes;
    }
    if(off==C790_PATH_CHEN) {
        if(v==0x101) {
            assert(cmd&4u);
            const int negative=rd(0x108)==0x3b500200;
            assert((win.lo==0x3b000008 || win.lo==0x3b000007) && win.rlo==0x3b000001);
            assert(rd(0x100)==0x3b100100 && rd(0x104)==0x10);
            assert(rd(0x108)==(negative?0x3b500200:0x3b100200) && rd(0x10c)==0x10);
            assert(!rd(0x110) && !rd(0x114) && rd(0x118)==0x1250);
            assert(!rd(0x128) && !rd(0x12c) && !(rd(0x190)&C790_PATH_IRQ_DEFINED));
            assert(rd(0x180)==(C790_PATH_ERR|2u|C790_PATH_IRQ_RESERVED));
            assert(rd(0x190)==C790_PATH_IRQ_RESERVED);
            ++launches;
            if(mode==35 && win.lo==0x3b000007 && !negative) {
                regs[C790_PATH_IRQ/4]=2;
                regs[off/4]=0;
                return;
            }
            if(mode==2) { regs[off/4]=1; return; }
            if(mode==3) { regs[C790_PATH_IRQ/4]=0x100; return; }
            if(negative) {
                if(mode==31) excluded_page[C790_PATH_DST/4]=page[C790_PATH_SRC/4];
                if(mode==32) { regs[C790_PATH_IRQ/4]=0x100; return; }
                if(mode==33) page[3]^=1;
                if(mode==34) { regs[off/4]=1; return; }
            } else page[C790_PATH_DST/4]=page[C790_PATH_SRC/4];
            if(mode==4) page[3]^=1;
            regs[C790_PATH_IRQ/4]=2;
            regs[off/4]=0;
            return;
        }
        assert(v==0x100);
        regs[off/4]=0;
        return;
    }
    if(off==C790_PATH_CLR) { assert(v==C790_PATH_IRQ_DEFINED); regs[C790_PATH_IRQ/4]&=~v; return; }
    if(mode==1 && off==0x108 && v==0x3b100200) return;
    if(mode>=10 && mode<26 && off==offsets[mode-10] &&
       v!=0x10000000u) return;
    if(mode==6 && off==C790_PATH_CFG && v==1u) return;
    regs[off/4]=v;
}
static uint32_t *memword(unsigned off)
{
    assert(!(off&3));
    if(off<4096) return &page[off/4];
    assert(off>=C790_PATH_EXCLUDED && off<C790_PATH_EXCLUDED+4096);
    return &excluded_page[(off-C790_PATH_EXCLUDED)/4];
}
static uint32_t mr(unsigned off){return *memword(off);}
static void mw(unsigned off,uint32_t v)
{
    assert(!(cmd&4u));
    *memword(off)=v;
}
static void barrier(void){}
static int inside(const struct c790_iso_ops *iso)
{
    const struct c790_path_ops o={rd,wr,mr,mw,barrier};
    if(!c790_path_run(iso,&o,&report,&prearm)) return 0;
    if(mode<30 || report.result!=C790_PATH_PASS) return 1;
    struct c790_path_report neg={0};
    struct c790_path_prearm_report pre={0};
    int safe=c790_path_negative(iso,&o,&neg,&pre);
    report=neg; prearm=pre;
    return safe;
}
static struct c790_iso_report run(unsigned m)
{
    const struct c790_iso_ops iso={ir,iw,command,set_command,quiet,delay};
    struct c790_iso_report r={.version=1,.base=C790_PATH_BASE};
    memset(regs,0,sizeof regs); memset(page,0,sizeof page); memset(excluded_page,0,sizeof excluded_page);
    memset(&report,0,sizeof report);
    prearm=(struct c790_path_prearm_report){.version=2};
    narrow_bme=irq_writes=0;
    regs[C790_PATH_CFG/4]=m==7?0:2;
    regs[0x180/4]=0x100;
    regs[0x190/4]=0x200;
    regs[0x100/4]=0x1234; /* original idle descriptor is restored */
    win=original; cmd=0x146; launches=0; mode=m;
    if(m==5) regs[C790_PATH_IRQ/4]=2;
    if(m>=10 && m<26) regs[offsets[m-10]/4]=0x10000000u;
    c790_iso_run_with(&iso,&r,inside);
    return r;
}
int main(void)
{
    uint32_t mem[]={0,0x01000000,0,0x39e00000,0,0x42000000,0,0x32600000};
    assert(!c790_path_memory_layout(mem,sizeof mem));
    mem[7]=0x36600000;
    assert(!c790_path_memory_layout(mem,sizeof mem));
    mem[7]=0x39600000;
    assert(c790_path_memory_layout(mem,sizeof mem));
    assert(mem[7]-0x36600000u==24u*(2u<<20));
    assert(!c790_path_memory_layout(mem,sizeof mem-4));
    assert(!c790_path_memory_layout(0,sizeof mem));
    for(unsigned i=0;i<8;++i) {
        uint32_t saved=mem[i];
        mem[i]^=1u;
        assert(!c790_path_memory_layout(mem,sizeof mem));
        mem[i]=saved;
    }
    mem[5]=0x3b000000;
    assert(!c790_path_memory_layout(mem,sizeof mem));
    puts("CM5-U5E.3: early boot layout accepted; guest layouts, altered cells and malformed lengths rejected");
    struct c790_path_layout_report l={
        .version=1,.mem_bytes=32,.vc_bytes=8,.cma_bytes=8,
        .mem={0,0x01000000,0,0x39e00000,0,0x42000000,0,0x39600000},
        .vc={0x3c000000,0x01000000},.cma={0x3ba00000,0x00400000}};
    assert(sizeof l==76 && !c790_path_layout_failures(&l));
    l.mem[7]=0x32600000;
    assert(c790_path_layout_failures(&l)==C790_LAYOUT_MEM);
    l.mem[7]=0x36600000;
    assert(c790_path_layout_failures(&l)==C790_LAYOUT_MEM);
    l.mem[7]=0x39600000;
    assert(!c790_path_layout_failures(&l));
    l.mem_bytes=UINT32_MAX;
    assert(c790_path_layout_failures(&l)==C790_LAYOUT_MEM);
    l.mem_bytes=32; l.vc[0]^=1;
    assert(c790_path_layout_failures(&l)==C790_LAYOUT_VC);
    l.vc[0]^=1; l.cma_bytes=4;
    assert(c790_path_layout_failures(&l)==C790_LAYOUT_CMA);
    l.cma_bytes=8; l.ppc_property=1;
    assert(c790_path_layout_failures(&l)==C790_LAYOUT_PPC);
    l.ppc_property=0; l.ppc_enabled=1;
    assert(c790_path_layout_failures(&l)==C790_LAYOUT_PPC);
    l.mem[0]=1; l.vc_bytes=0; l.cma[1]=0;
    assert(c790_path_layout_failures(&l)==15u);
    puts("CM5-U5E.2: boot layout evidence ABI and independent/combined reject masks passed");
    struct c790_iso_report r=run(0);
    assert(r.result==C790_ISO_PASS && report.result==C790_PATH_PASS);
    assert(launches==1 && report.observed==C790_PATH_WORD && !report.guard_errors);
    assert(sizeof prearm==212 && prearm.stage==C790_PREARM_ARMED &&
           prearm.mismatch==0 && narrow_bme==1);
    assert(c790_iso_equal(win,original) && cmd==0x146 && rd(0x100)==0x1234);
    r=run(1);
    assert(r.result==C790_ISO_PASS && report.result==C790_PATH_DESCRIPTOR && !launches);
    r=run(2);
    assert(r.result==C790_ISO_RESTORE_FATAL && report.result==C790_PATH_TIMEOUT);
    assert(launches==1 && !(cmd&4) && win.lo==0x3b000008);
    r=run(3);
    assert(r.result==C790_ISO_RESTORE_FATAL && report.result==C790_PATH_ERROR);
    assert(launches==1 && !(cmd&4) && win.lo==0x3b000008);
    r=run(4);
    assert(r.result==C790_ISO_PASS && report.result==C790_PATH_DATA && report.guard_errors==1);
    r=run(5);
    assert(r.result==C790_ISO_PASS && report.result==C790_PATH_BUSY && !launches);
    r=run(6);
    assert(r.result==C790_ISO_PASS && report.result==C790_PATH_DESCRIPTOR);
    assert(prearm.stage==C790_PREARM_CFG && prearm.cfg==2 && !narrow_bme && !irq_writes);
    for(unsigned i=0;i<16;++i) {
        if(i==13 || i==15) continue;
        r=run(10+i);
        assert(r.result==C790_ISO_PASS && report.result==C790_PATH_DESCRIPTOR);
        assert(prearm.stage==C790_PREARM_REGS && prearm.mismatch==(1u<<i));
        uint32_t stuck=0x10000000u|((i==12||i==14)?C790_PATH_IRQ_RESERVED:0);
        assert(prearm.actual[i]==stuck && prearm.saved[i]==stuck);
        assert(prearm.actual[i]!=prearm.expected[i] && !launches && !narrow_bme);
        assert(c790_iso_equal(win,original) && cmd==0x146);
    }
    puts("CM5-U5E.5: controller CFG and all 14 implemented word mismatch gates passed");
    r=run(7);
    assert(r.result==C790_ISO_PASS && report.result==C790_PATH_PASS);
    assert(prearm.version==2 && prearm.actual[12]==0x07ffffe6u);
    assert(prearm.actual[14]==0x07c08004u && prearm.mismatch==0);
    assert(prearm.saved[12]==(0x100|C790_PATH_IRQ_RESERVED));
    assert(prearm.saved[14]==(0x200|C790_PATH_IRQ_RESERVED));
    assert(regs[0x180/4]==0x100 && regs[0x190/4]==0x200 && !regs[C790_PATH_CFG/4]);
    assert(rd(0x180)==UINT32_MAX && rd(0x190)==UINT32_MAX);
    assert(launches==1 && narrow_bme==1 && irq_writes==5);
    puts("CM5-U5E.5: observed RP1 reserved bits, disabled readback, 32-bit IRQ access and enabled restoration passed");
    puts("CM5-U5E: bounded DMA descriptor, one-word transfer, guard check, no-arm reject and fatal containment passed");
    for(unsigned m=30;m<=34;++m) {
        r=run(m);
        assert(launches==3 && report.dst==0x3b500200 && prearm.stage==C790_PREARM_ARMED);
        if(m==32 || m==34) {
            assert(r.result==C790_ISO_RESTORE_FATAL && !(cmd&4u) && win.lo==0x3b000007);
            assert(report.result==(m==32?C790_PATH_ERROR:C790_PATH_TIMEOUT));
        } else {
            assert(r.result==C790_ISO_PASS && cmd==0x146 && c790_iso_equal(win,original));
            assert(report.result==(m==30?C790_PATH_BLOCKED:C790_PATH_BREACH));
            assert(report.guard_errors==(m==30?0:1));
            assert(report.observed==(m==31?C790_PATH_WORD:C790_PATH_FILL));
        }
    }
    r=run(35);
    assert(r.result==C790_ISO_PASS && launches==2 && report.result==C790_PATH_DATA);
    assert(report.dst==0x3b100200 && c790_iso_equal(win,original));
    puts("CM5-U6B: positive control rejection, excluded sentinel, dropped write, breach, DMA error and timeout containment passed");
    return 0;
}
