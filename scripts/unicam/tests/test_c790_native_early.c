#include <assert.h>
#include <stdio.h>
#include "../../../src/bcm2712/c790_boot_frame.h"

static unsigned mapping_bad;
static const struct c790_iso_window aperture={0x3b000007u,0x10,0x3b000001u,0,7u<<27};
static uint32_t rd_iso(unsigned off)
{
    switch(off) {
    case C790_ISO_LO:return aperture.lo^(mapping_bad?1u:0u);
    case C790_ISO_HI:return aperture.hi;
    case C790_ISO_RLO:return aperture.rlo;
    case C790_ISO_RHI:return aperture.rhi;
    case C790_ISO_MISC:return aperture.misc;
    default:assert(0);return 0;
    }
}
static uint16_t cmd;
static uint64_t clock_us;
static unsigned target,width,height,stride,queued,completed,active,phase,fault,fault_frame;
static uint32_t status,debug,lo;
static uint32_t base(unsigned slot){return slot?0x03b28000u:0x03b10000u;}
static uint32_t end(unsigned slot){return base(slot)+height*stride-1u;}
static uint16_t get_cmd(void){return cmd;}
static void set_cmd(uint16_t v){cmd=v;}
static int quiet(void){return 1;}
static uint64_t ticks(void){return clock_us;}
static uint32_t freq(void){return 1000000u;}
static void delay(unsigned us)
{
    clock_us+=us;
    if(us!=5 || !(cmd&4u) || completed==queued || status&C790_FE_ACK) return;
    clock_us+=fault==5?30000u:9750u;
    if(fault==3 && completed==fault_frame) return;
    if(!phase) {
        status|=1u;lo=base(completed&1u)+1u;phase=1;
        if(completed==fault_frame) {
            if(fault==7) status|=C790_ERRORS;
            if(fault==8) status|=0x10u;
            if(fault==9) debug=(debug&0xffff0000u)|((debug+height+1u)&0xffffu);
            if(fault==10) debug+=0x20000u;
            if(fault==11) lo=base(completed&1u)-1u;
        }
        return;
    }
    assert(queued==completed+2 || completed==target-1u);
    lo=end(completed&1u);
    debug=((debug+0x10000u)&0xffff0000u)|((debug+height)&0xffffu);
    ++completed;status|=C790_FE_ACK|0x10u;
    if(completed==fault_frame && fault==1) {
        lo=base(completed&1u)+stride-1;debug++;status|=1u;
    }
    if(completed==fault_frame && fault==2) status|=C790_ERRORS;
    if(completed==fault_frame && fault==4) clock_us+=60000000u;
    if(completed==fault_frame && fault==6) mapping_bad=1;
    phase=2;
}
static uint32_t read_csi(uint32_t a)
{
    switch(a) {
    case C790_CSI:return status;
    case C790_CSI+0x28:return active;
    case C790_CSI+0x2c:return lo;
    case C790_CSI+0x3c:return 1;
    case C790_CSI+0x30:return stride;
    case C790_CSI+0x34:return C790_FRAME_SLOT_LEN>>4;
    case C790_CSI+0x38:return debug;
    case C790_CSI+0x40:return height<<16|width;
    case C790_CSI+0x48:return completed;
    default:return 0;
    }
}
static void write_csi(uint32_t a,uint32_t v)
{
    if(a==C790_CSI) {
        if(v==1u) assert(phase==1 && queued==completed+2);
        if(v&C790_FE_ACK) phase=0;
        status&=~v;return;
    }
    if(a==C790_CSI+0x2c) {
        assert(cmd&4u);
        assert(v==base(queued&1u));
        assert(queued==completed || (phase==1 && queued==completed+1));
        assert(!(status&(C790_FE_ACK|0x10u|C790_ERRORS)));
        ++queued;return;
    }
    assert((a==C790_CSI+0x34 && v==C790_FRAME_SLOT_LEN>>4) ||
           (a==C790_CSI+0x30 && v==stride) || (a==C790_CSI+0x3c && v==1u));
}
int main(void)
{
    struct c790_iso_ops iso={.read=rd_iso,.command=get_cmd,.set_command=set_cmd,
        .quiet=quiet,.delay=delay};
    const struct c790_phy_ops phy={.read=read_csi,.write=write_csi};
    const struct c790_frame_mem mem={.ticks=ticks,.frequency=freq,.native_early=1};
    for(unsigned version=8;version<=10;++version)
    for(unsigned geometry=0;geometry<2;++geometry)
    for(unsigned seed=0;seed<2;++seed) for(fault=0;fault<=11;++fault) {
        target=c790_run_target(version);
        if(version!=8 && fault==5) continue;
        width=geometry?800:720;height=geometry?601:577;stride=((width*3u+15u)&~15u)>>4;
        cmd=0x142;clock_us=0;mapping_bad=0;queued=completed=phase=0;active=C790_CH_ACTIVE;
        debug=seed?0x000408b9u:0xfff0ff00u;lo=end(1);status=C790_FE_ACK|0x10u;
        fault_frame=version==9?3:version==8 && fault>=7?383:37;
        struct c790_frame_report r={.version=version,.run_prepared=1,.height=height,
            .width=width,.stride=stride*16u,.length=C790_FRAME_SLOT_LEN,.base=0x3b000000u};
        struct c790_frame_context c={.iso=&iso,.window=aperture,.cmd=0x142,.report=&r,.mem=&mem,
            .capture={.base=r.base,.length=r.length,.width=width,.height=height,.stride=stride*16u,
                .debug=debug,.status=status,.ack=1}};
        assert(c790_native_early_run(&phy,&c,freq())==!fault);
        if(!fault) {
            assert(cmd==0x142 && queued==target && completed==target &&
                r.run_completed==target && r.run_attempt==target && !r.run_fault &&
                r.run_gap_le25==target-1u && r.run_elapsed_us>target*19000u &&
                r.run_elapsed_us<target*20000u && r.run_last_lo==end(1));
            /* New ABI is diagnostic-only; never authorizes guest restart. */
            r.burst[3].debug=r.run_first_debug;
            r.run_slot0_rows=r.second_rows=height;
            r.run_slot0_changed=r.changed=1;
            assert(c790_run_export_ok(&r));
            if(version==10 && seed) assert((r.run_last_debug&0xffffu)<(uint32_t)(target*height) &&
                (r.run_last_debug>>16)==124u);
            r.result=C790_FRAME_PASS;assert(!c790_frame_export_ok(&r));
        } else if(fault>=7) {
            assert(r.run_fault==104u+fault && r.run_completed==fault_frame &&
                   queued==fault_frame+1u && c.reject.poll==2 &&
                   c.reject.status==status && c.reject.valid==(fault<9?1u:2u));
            if(fault>=9) assert(c.reject.lo==lo && c.reject.hi==1 && c.reject.debug==debug);
        } else if(fault==5) {
            assert(clock_us>=60000000u && r.run_completed>900 && r.run_completed<1200 &&
                r.run_fault && queued<=r.run_completed+2);
        } else {
            assert(r.run_completed==(fault==3?fault_frame:fault_frame-1u) && queued<=fault_frame+2u);
            assert(r.run_fault==((fault==1 || fault==6)?6u:fault==3?110u:5u));
        }
    }
    puts("CM5-U15A.4: FS rejection evidence at frame 384, 8, 120 and 1200 native early-queued frames, both geometries and initial counter seeds, counter wraps, late pointer, errors, stalled FS, mapping drift and overall deadline passed");
}
