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
#include "../../../src/bcm2712/c790_native_snapshot.h"
static unsigned copies,inject;
static void fence(void){}
static int copy_slot(unsigned slot,const struct c790_frame_report *r)
{
    assert(slot==((copies&1u)?C790_FRAME_SLOT2_OFF:C790_CAP_OFF));
    ++copies;
    assert(completed==copies && r->run_completed==copies);
    if(copies==target) assert(!(cmd&4u) && queued==copies);
    else assert((cmd&4u) && queued==copies+1 && !(status&C790_FE_ACK));
    if(inject==2 && copies==32) status|=C790_FE_ACK;
    return !(inject==1 && copies==32) && !(inject==3 && copies==target);
}
static uint8_t private_data[C790_FULL_CAP*2u];
static uint8_t display[640u*240u];
static uint64_t view_ticks(void){static uint64_t t;return t+=123;}
static void corrupt_view(void){display[0]^=1;}
static uint64_t slow_ticks(void){static uint64_t t;return t+=6000;}
static void verify_pair(struct c790_frame_report *r)
{
    const unsigned frames=c790_run_target(r->version);
    struct c790_private_report v={.version=1,.count=frames,.max_us=100};
    r->stopped=r->muted=1;
    for(unsigned n=0;n<2;++n) {
        uint32_t h=2166136261u;
        unsigned i=0;
        for(;i<r->stride*r->height;++i) {
            uint8_t b=(uint8_t)(i+n);
            private_data[n*C790_FULL_CAP+i]=b;
            h=(h^b)*16777619u;
        }
        v.hash[n]=h;
        for(;i<r->length;i+=4) h=c790_frame_hash_word(h,C790_CAP_FILL);
        if(n) r->hash=h; else r->run_slot0_hash=h;
    }
    assert(c790_private_verify(private_data,r,&v) && v.verified==2);
    struct c790_preview_report screen={.version=1,.width=320,.height=240,
        .pitch=640,.bytes=sizeof display};
    struct c790_view_report view;
#define VIEW(fn) c790_view_pair(private_data,r,&v,display,screen,view_ticks,1000000,fn,&view)
    static uint8_t input[C790_FRAME_SLOT_LEN];
    const unsigned bytes=r->height*r->stride;
    for(unsigned i=bytes;i<sizeof input;++i)
        input[i]=(uint8_t)(C790_CAP_FILL>>(8u*(i&3u)));
    if(r->version==10) {
        assert(VIEW(fence) && !view.result && view.drawn==2 && view.verified==2 &&
               view.max_draw_us==123 && view.max_verify_us==123);
        assert(!VIEW(corrupt_view) && view.result==3 && !view.verified);
        v.hash[1]^=1;
        assert(!VIEW(fence) && view.result==2 && view.verified==1);
        v.hash[1]^=1;
        r->stopped=0;
        assert(!VIEW(fence) && view.result==1 && !view.drawn);
        r->stopped=1;
#undef VIEW
        struct c790_half_report h={.version=1};
        struct c790_private_report half={.version=1};
#define STEP() c790_half_step(input,r,private_data,&half,display,screen,view_ticks,1000000,fence,&h)
        r->run_completed=2;
        assert(!STEP());
        for(unsigned n=1;n<=120;++n) {
            r->run_completed=n;
            if((n&1) || n==120)
                for(unsigned j=0;j<bytes;++j) input[j]=(uint8_t)(j+(n>=119?n-119:n));
            if(n==2) {
                input[sizeof input-1]^=1;
                assert(!STEP() && !h.drawn);
                input[sizeof input-1]^=1;
                private_data[0]^=1;
                assert(!STEP() && !h.drawn);
                private_data[0]^=1;
            }
            assert(STEP());
            assert(!STEP());
            if(!(n&1) && n<120)
                assert(h.last_hash==c790_preview_hash(display,640,240,640));
        }
        assert(h.drawn==59 && h.changes && half.count==61 && h.max_draw_us==123);
        assert(sizeof h==64 && !h.fallback && h.final_us==123);
        for(unsigned k=0;k<2;k++)
            assert(h.timing[k].count==30 && h.timing[k].sum_us==3690 && h.timing[k].max_us==123);
        --h.drawn;
        assert(!c790_half_verify(private_data,r,&half,&h));
        ++h.drawn;
        assert(c790_half_verify(private_data,r,&half,&h) && half.verified==2);
    }
#undef STEP
    struct c790_full_report full={.version=1,.width=320,.height=240};
    struct c790_private_report pair={.version=1};
#define FULL(clock) c790_full_step(input,r,private_data,&pair,display,screen,clock,1000000,fence,&full)
    assert(sizeof full==40 && !FULL(view_ticks));
    r->run_completed=1;
    input[sizeof input-1]^=1;
    assert(!FULL(view_ticks) && !pair.count);
    input[sizeof input-1]^=1;
    assert(FULL(slow_ticks) && full.skipped==1 && !full.drawn && pair.count==1);
    full=(struct c790_full_report){.version=1,.width=320,.height=240};
    pair=(struct c790_private_report){.version=1};
    for(unsigned n=1;n<=frames;++n) {
        r->run_completed=n;
        if(n==1 || n>=frames-1)
            for(unsigned j=0;j<bytes;++j) input[j]=(uint8_t)(j+(n==frames));
        assert(FULL(view_ticks) && full.drawn==n && pair.count==n);
        assert(!FULL(view_ticks));
        if(n==1 || n>=frames-1)
            assert(full.last_hash==c790_preview_hash(display,640,240,640));
    }
    assert(full.max_draw_us==123 && full.max_total_us==246 && full.changes==1);
    assert(!c790_full_complete(&full,&pair,r->version));
    assert(c790_private_verify(private_data,r,&pair) && c790_full_complete(&full,&pair,r->version));
    assert(!c790_full_complete(&full,&pair,r->version==11?10:11));
    full.skipped=1;
    assert(!c790_full_complete(&full,&pair,r->version));
#undef FULL
    v.verified=0;private_data[C790_FULL_CAP+1]^=1;
    assert(!c790_private_verify(private_data,r,&v) && v.verified==1);
    private_data[C790_FULL_CAP+1]^=1;v.verified=0;r->hash^=1;
    assert(!c790_private_verify(private_data,r,&v));
}
static void compare_group(void)
{
    static uint64_t raw[C790_FRAME_SLOT_LEN/8+1],ref[C790_FULL_CAP/8+1],out[C790_FULL_CAP/8+1];
    uint8_t *a=(uint8_t *)raw,*b=(uint8_t *)ref,*d=(uint8_t *)out;
    for(unsigned g=0;g<4;++g) {
        struct c790_frame_report f={.width=g<2?720:800,.height=(g<2?576:600)+(g&1),
            .length=C790_FRAME_SLOT_LEN};
        f.stride=f.width*3u;
        unsigned bytes=f.stride*f.height;
        for(unsigned j=0;j<bytes;++j) a[j]=(uint8_t)((j*179u)^(j>>9));
        for(unsigned j=bytes;j<f.length;++j) a[j]=(uint8_t)(C790_CAP_FILL>>(8u*(j&3u)));
        uint32_t u,v;
        d[bytes]=73;
        assert(c790_snapshot_copy(a,&f,b,&u,1) && c790_group_copy(a,&f,d,&v));
        assert(u==v && d[bytes]==73);
        for(unsigned j=0;j<bytes;++j) assert(a[j]==d[j] && b[j]==d[j]);
        assert(!c790_group_copy(a+1,&f,d,&v) && !c790_group_copy(a,&f,d+1,&v));
        a[f.length-1]^=1;
        assert(!c790_group_copy(a,&f,d,&v));
        a[f.length-1]^=1;
        struct c790_half_report h={.drawn=1};
        struct c790_private_report c={.count=1};
        struct c790_preview_report screen={0};
        f.run_completed=3;
        assert(c790_half_step(a,&f,d+1,&c,display,screen,view_ticks,1000000,fence,&h));
        assert(h.fallback==1 && h.timing[0].count==1 && !h.timing[1].count && c.hash[0]==u);
    }
}
int main(void)
{
    assert(c790_boot_version(3,0)==11 && c790_boot_version(2,0)==10);
    unsigned char raw_report[sizeof(struct c790_frame_report)]={0};
    struct c790_frame_report decoded;
    raw_report[3]=11;
    assert(c790_frame_decode(raw_report,sizeof raw_report,&decoded) &&
           decoded.version==11 && c790_run_target(decoded.version)==1200);
    raw_report[3]=12;
    assert(!c790_frame_decode(raw_report,sizeof raw_report,&decoded));
    compare_group();
    puts("CM5-U15F: full-rate 120 copies and draws, hashes, order, late-copy skip, tail and final pair passed");
    puts("CM5-U15E: four grouped-copy geometries, hash, tail, bounds, fallback and timing passed");
    struct c790_iso_ops iso={.read=rd_iso,.command=get_cmd,.set_command=set_cmd,
        .quiet=quiet,.delay=delay};
    const struct c790_phy_ops phy={.read=read_csi,.write=write_csi};
    const struct c790_frame_mem mem={.ticks=ticks,.frequency=freq,.native_early=1};
    for(unsigned version=8;version<=11;++version)
    for(unsigned geometry=0;geometry<2;++geometry)
    for(unsigned seed=0;seed<2;++seed) for(fault=0;fault<=11;++fault) {
        target=c790_run_target(version);
        if(version!=8 && fault==5) continue;
        width=geometry?800:720;height=geometry?601:577;stride=((width*3u+15u)&~15u)>>4;
        cmd=0x142;clock_us=0;mapping_bad=0;queued=completed=phase=0;active=C790_CH_ACTIVE;
        debug=seed?0x000408b9u:0xfff0ff00u;lo=end(1);status=C790_FE_ACK|0x10u;
        fault_frame=version==9?3:(version==8 || version==11) && fault>=7?383:37;
        struct c790_frame_report r={.version=version,.run_prepared=1,.height=height,
            .width=width,.stride=stride*16u,.length=C790_FRAME_SLOT_LEN,.base=0x3b000000u};
        struct c790_frame_context c={.iso=&iso,.window=aperture,.cmd=0x142,.report=&r,.mem=&mem,
            .capture={.base=r.base,.length=r.length,.width=width,.height=height,.stride=stride*16u,
                .debug=debug,.status=status,.ack=1}};
        struct c790_frame_mem trial=mem;
        if(version==11) {
            assert(!c790_native_early_run(&phy,&c,freq()) && !queued);
            trial.native_early=3;trial.snapshot=copy_slot;trial.snapshot_period=1;
            trial.barrier=fence;c.mem=&trial;copies=inject=0;
        }
        assert(c790_native_early_run(&phy,&c,freq())==!fault);
        if(version==11 && !fault) assert(copies==1200);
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
            if(version==10 || version==11) {
                if(version==10 || (!geometry && !seed)) verify_pair(&r);
                struct c790_frame_mem m=mem;
                m.native_early=version==11?3:2;m.snapshot=copy_slot;m.barrier=fence;m.snapshot_period=1;
                c.mem=&m;
                for(inject=0;inject<4;++inject) {
                    copies=queued=completed=phase=0;clock_us=0;cmd=0x142;
                    lo=end(1);status=C790_FE_ACK|0x10u;
                    c.capture.debug=debug;c.capture.status=status;
                    r=(struct c790_frame_report){.version=version,.run_prepared=1};
                    assert(c790_native_early_run(&phy,&c,freq())==!inject);
                    assert(copies==((inject==1 || inject==2)?32u:target));
                    assert(r.run_fault==(inject?119u+inject:0u));
                }
            }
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
    puts("CM5-U15G: 1200 full draws, target isolation, counter wraps, frame 384 faults and final pair passed");
    puts("CM5-U15D: 120 completions, 61 copies, 59 draws, order, tail, source and final pair passed");
    puts("CM5-U15C: stopped pair presentation, timing, source and readback corruption rejection passed");
    puts("CM5-U15B: 120 alternating copies, final BME off, late ACK, failed copy, private and stopped hash mismatch passed");
    puts("CM5-U15A.4: FS rejection evidence at frame 384, 8, 120 and 1200 native early-queued frames, both geometries and initial counter seeds, counter wraps, late pointer, errors, stalled FS, mapping drift and overall deadline passed");
}
