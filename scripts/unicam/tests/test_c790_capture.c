#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../src/bcm2712/c790_boot_frame.h"
#include "../../../src/bcm2712/c790_preview.h"
#include "../../../src/bcm2712/c790_sequence.h"
#include "../../../src/bcm2712/c790_live_preview.h"

static uint32_t regs[64];
static unsigned writes,latches,idle_latches,stops,delay_count,mode,pciebad,stream;
static uint16_t cmd;
static unsigned bme_writes, bad_window, reject_master, ack_cleared, second_fail, pointer_mode;
static unsigned burst_model,completed,burst_ack,burst_lines,burst_stall,burst_breach;
static uint32_t burst_ptr;
static unsigned bad_ptr,latch_cost,slow_poll;
static uint64_t fake_ticks;
static void simulate_frame(void);
static uint64_t ticks(void){return fake_ticks;}
static uint32_t frequency(void){return 1000000;}
static struct c790_iso_window aperture={0x3b000007u,0x10,0x3b000001u,0,7u<<27};
static uint32_t iso_read(unsigned off)
{
    switch(off) {
    case C790_ISO_LO:return aperture.lo^(bad_window?1u:0u);
    case C790_ISO_HI:return aperture.hi;
    case C790_ISO_RLO:return aperture.rlo;
    case C790_ISO_RHI:return aperture.rhi;
    case C790_ISO_MISC:return aperture.misc;
    default:assert(0);return 0;
    }
}
static void iso_write(unsigned off,uint32_t v){(void)off;(void)v;assert(0);}
static uint16_t command(void){return cmd;}
static void set_command(uint16_t v)
{
    if(v&4u) {
        assert((latches==1 && !stream) || (burst_model && latches==completed && !burst_ack));
        ++bme_writes;
        if(reject_master) return;
    }
    cmd=v;
}
static int quiet(void){return 1;}
static void delay_us(unsigned us){assert(us==10||us==5||us==1000||us==25||us==50||us==100||us==200);fake_ticks+=us+(us==5?slow_poll:0u);if(us==5) simulate_frame();}
static const struct c790_iso_ops iso={iso_read,iso_write,command,set_command,quiet,delay_us};
static uint32_t buffer[C790_DMA_SIZE/4u];
static uint32_t mem_read(unsigned off){assert(off<C790_DMA_SIZE && !(off&3));if(burst_model) assert(!(cmd&4));return buffer[off/4];}
static void mem_write(unsigned off,uint32_t v){assert(off<C790_DMA_SIZE && !(off&3));if(burst_model) assert(!(cmd&4));buffer[off/4]=v;}
static void barrier(void){}
static unsigned snapshots, reject_snapshot, snapshot_period, deferred, presents, reject_present, concurrent, trial_target, counter_saturate;
static uint32_t saved_hash, pair_hash[2];
static uint8_t live_display[640u*240u];
static struct c790_preview_report live_pr;
static uint8_t sample[C790_SEQ_CAP];
static int snapshot(unsigned slot,const struct c790_frame_report *r)
{
    unsigned previous=4u+snapshot_period*(snapshots+1u);
    assert(completed==previous);
    assert(slot==((snapshots&1)?C790_FRAME_SLOT2_OFF:C790_CAP_OFF));
    if(concurrent && snapshots+1u<trial_target) {
        assert((cmd&4u) && latches==completed+1u);
        /* Complete the other slot while the old slot is CPU-owned. */
        fake_ticks+=5;
        simulate_frame();
        assert(completed==previous+1u && burst_ack);
    } else assert(!(cmd&4u));
    uint32_t hash;
    struct c790_frame_report f=*r;
    f.width=800; f.length=C790_FRAME_SLOT_LEN;
    assert(c790_sequence_copy((const uint8_t *)buffer+slot,&f,sample,&hash));
    assert(hash==c790_preview_hash(sample,400u*301u*3u,1,400u*301u*3u));
    assert(sample[0]==previous);
    saved_hash=hash;
    pair_hash[slot==C790_FRAME_SLOT2_OFF]=hash;
    if(snapshot_period==1u && !deferred) {
        live_pr=(struct c790_preview_report){.width=320,.height=240,
            .pitch=640,.bytes=sizeof live_display};
        assert(c790_live_draw(sample,400,301,hash,live_display,&live_pr));
    }
    ++snapshots;
    return !reject_snapshot;
}
static int present(void)
{
    assert(deferred && snapshots==presents+1u);
    if(concurrent && snapshots<trial_target) {
        assert(completed==5u+snapshots && (cmd&4u) && latches==completed);
    } else {
        assert(completed==4u+snapshots);
        assert((snapshots==trial_target) ? !(cmd&4u) : ((cmd&4u) && latches==completed+1u));
    }
    live_pr=(struct c790_preview_report){.width=320,.height=240,
        .pitch=640,.bytes=sizeof live_display};
    assert(c790_live_draw(sample,400,301,saved_hash,live_display,&live_pr));
    ++presents;
    return presents!=reject_present;
}

static uint32_t rd(uint32_t a)
{
    switch(a) {
    case 0xf6124034:return pciebad?0:21;
    case 0xf6124038:return 0x10;
    case 0xf61240b4:return 1;
    case 0xf61240b8:return 0;
    case 0xf6124068:return 0x30;
    case 0xf6124008:return 21u<<27;
    }
    if(a==0xf312002cu) return 0;
    if(a==0xf3114048u) return mode==9 || (mode==10 && latches)?0x30000:0x10000;
    if(a==0xf311404cu) return 0x10001;
    assert(a>=C790_CSI && a<C790_CSI+0x100);
    if(burst_model && stream) {
        if(a==C790_CSI) return burst_ack?C790_FE_ACK:0;
        if(a==C790_CSI+0x2c) return burst_ptr;
        if(a==C790_CSI+0x3c) return 1;
        if(a==C790_CSI+0x38) return (completed<<16)|(counter_saturate && burst_lines>0xffffu?0xffffu:burst_lines&0xffffu);
        if(a==C790_CSI+0x48) return completed<<16;
    }
    if(a==C790_CSI && latches && stream)
        return mode==2 || (ack_cleared && (latches==1 || second_fail))?0:mode==3?0x400000:C790_FE_ACK;
    if(stream && pointer_mode) {
        if(a==C790_CSI+0x2c) return 0x03b1671fu+
            (pointer_mode==2 && latches>1)+(pointer_mode==3);
        if(a==C790_CSI+0x3c) return 1;
        if(a==C790_CSI+0x38) return pointer_mode==4?0x000200b0:0x000100b0;
        if(a==C790_CSI+0x34 && pointer_mode==5 && latches>1) return 0;
    }
    if(a==C790_CSI+0x34 && mode==4) return 0;
    if(a==C790_CSI+0x3c && (!idle_latches || mode==5)) return 0;
    if((a==C790_CSI+0x3c || a==C790_CSI+0x2c) &&
       ((mode>=7 && mode<=11) && (!latches || mode==8))) return 0;
    if(a==C790_CSI+0x28 && mode==6 && regs[0x28/4]==C790_CH_ACTIVE) return 0xdead;
    if(a==C790_CSI+0x2c && mode==12 && latches) return 0x1234;
    return regs[(a-C790_CSI)/4];
}
static void wr(uint32_t a,uint32_t v)
{
    ++writes;
    if(a==C790_CSI+0x28) {
        assert(v==0||v==8||v==C790_CH_ACTIVE);
        assert(!(v&0x10));
    }
    if(a==C790_CSI+0x2c) {
        assert(v==0x03b10000u || v==0x03b28000u); /* 0x10_3b100000 >> 4, low word */
        assert((regs[0x34/4]==C790_CAP_LEN/16 || regs[0x34/4]==C790_FRAME_SLOT_LEN/16) &&
               regs[0x30/4]==150 && regs[0x3c/4]==1);
        if(regs[0x28/4]==8) ++stops;
        else if(regs[0x28/4]==0) ++idle_latches;
        else { assert(regs[0x28/4]==C790_CH_ACTIVE && idle_latches); ++latches; if(latches>=6) fake_ticks+=latch_cost; }
    }
    assert(a>=C790_CSI && a<C790_CSI+0x100);
    if(a==C790_CSI) { regs[0]&=~v; if(stream && (v&C790_FE_ACK)) { ack_cleared=1; burst_ack=0; } }
    else regs[(a-C790_CSI)/4]=v;
}
static void simulate_frame(void) {
    if(!burst_model || !stream || !(cmd&4) || latches<=completed ||
       (burst_stall && latches==burst_stall)) return;
    assert(latches==completed+1 && !burst_ack);
    unsigned slot=(completed&1)?C790_FRAME_SLOT2_OFF:C790_CAP_OFF;
    unsigned rows=completed?601:176;
    for(unsigned i=0;i<rows*2400u;i+=4) {
        if(completed<6) assert(buffer[(slot+i)/4]==C790_CAP_FILL);
        buffer[(slot+i)/4]=completed+1;
    }
    if(burst_breach && latches==burst_breach) buffer[0]=0;
    burst_ptr=(0x3b000000u+slot+rows*2400u-16u)>>4;
    if(bad_ptr==latches) ++burst_ptr;
    burst_lines+=rows;++completed;burst_ack=1;
}
static void pause(unsigned n){delay_count+=n;fake_ticks+=(uint64_t)n*20000;simulate_frame();}
static int bridge_read(uint16_t a,unsigned n,uint32_t *v)
{
    (void)n;
    switch(a) {
    case 0x857f:*v=0xd0;break;
    case 0x0004:*v=0x0e24;break;
    case 0x0238:*v=0;break;
    case 0x0410:*v=mode==11?0x200:0;break;
    default:assert(0);
    }
    return 1;
}
static int bridge_write(uint16_t a,unsigned n,uint32_t v)
{
    (void)n;
    assert((a==0x857f && v==0xd0)||(a==0x0004 && v==0x0e24)||
           (a==0x0238 && v==0));
    return 1;
}
static struct c790_capture setup(void)
{
    struct c790_capture c={0};
    memset(regs,0,sizeof regs);
    regs[0x28/4]=0x08020000;
    writes=latches=idle_latches=stops=delay_count=mode=pciebad=stream=ack_cleared=second_fail=pointer_mode=burst_model=completed=burst_ack=burst_lines=burst_stall=burst_breach=burst_ptr=0;
    fake_ticks=bad_ptr=latch_cost=slow_poll=0;
    c.base=0x3b000000;
    assert(c790_capture_geometry(&c,800,601,0));
    assert(c.addr_hi==1 && c.addr_lo==0x03b10000u);
    return c;
}
/* Independent byte-at-a-time reference, odd borders/pitches and
 * alignment combinations. Compare every visible byte and untouched padding. */
static void test_fast_preview(void)
{
    static uint8_t src[800u*601u*3u+601u*16u+8u];
    static uint8_t dst[3856u*1080u+8u];
    const unsigned cases[][6]={
        {720,577,1920,1080,3840,0},
        {360,289,1920,1080,3846,1},
        {800,601,321,240,646,2},
        {720,576,800,600,1604,3},
        {360,288,641,480,1288,4},
        {800,600,640,481,1282,7}
    };
    for(unsigned n=0;n<sizeof cases/sizeof cases[0];++n) {
        unsigned sw=cases[n][0],sh=cases[n][1],w=cases[n][2],h=cases[n][3];
        unsigned pitch=cases[n][4],off=cases[n][5],stride=(sw*3u+15u)&~15u;
        uint8_t *s=src+off,*d=dst+off;
        uint32_t source=2166136261u;
        for(unsigned i=0;i<stride*sh;++i) {
            s[i]=(uint8_t)((i*73u)^(i>>5)^(i>>13));
            source=(source^s[i])*16777619u;
        }
        assert(c790_preview_hash(s,stride*sh,1,stride*sh)==source);
        memset(dst,0xa5,sizeof dst);
        struct c790_preview_report p={.width=w,.height=h,.pitch=pitch,.bytes=pitch*h};
        assert(c790_preview_blit_pixels(s,sw,sh,stride,stride*sh,source,d,&p));
        unsigned dw=w,dh=h;
        if(w*sh>h*sw) dw=h*sw/sh; else dh=w*sh/sw;
        assert(p.draw_w==dw && p.draw_h==dh && p.x==(w-dw)/2u && p.y==(h-dh)/2u);
        uint32_t hash=2166136261u;
        for(unsigned y=0;y<h;++y) {
            for(unsigned x=0;x<w;++x) {
                uint16_t v=0;
                if(x>=p.x && x-p.x<dw && y>=p.y && y-p.y<dh) {
                    const uint8_t *pixel=s+(y-p.y)*sh/dh*stride+3u*((x-p.x)*sw/dw);
                    v=(uint16_t)(((pixel[2]&0xf8u)<<8)|((pixel[1]&0xfcu)<<3)|(pixel[0]>>3));
                }
                assert(d[y*pitch+2*x]==(uint8_t)v && d[y*pitch+2*x+1]==(uint8_t)(v>>8));
                hash=(hash^(uint8_t)v)*16777619u;
                hash=(hash^(uint8_t)(v>>8))*16777619u;
            }
            for(unsigned x=2u*w;x<pitch;++x) assert(d[y*pitch+x]==0xa5);
        }
        assert(p.dst_hash==hash && c790_preview_verify(d,&p));
        for(unsigned i=0;i<off;++i) assert(dst[i]==0xa5);
        assert(d[pitch*h]==0xa5);
        d[pitch*(h-1)+2*w-1]^=1;
        p.result=C790_PREVIEW_READBACK;
        assert(!c790_preview_verify(d,&p));
    }
    puts("CM5-U8C: byte-exact wide preview and hash, odd borders, pitches, aligned and unaligned paths passed");
}
int main(void)
{
    test_fast_preview();
    const struct c790_phy_ops o={rd,wr,bridge_read,bridge_write,pause};
    struct c790_capture c=setup();
    assert(c790_capture_pcie(&c,rd));
    pciebad=1;
    assert(!c790_capture_pcie(&c,rd));
    assert(!c790_capture_geometry(&c,800,601,1));
    assert(!c790_capture_geometry(&c,1920,1080,0));
    assert(c790_capture_prepare(&o,&c)&&latches==1&&c.armed&&idle_latches==1);
    assert(c.programmed[2]==0 && c.idle[2]==1 && c.active_hi==1);
    stream=1;
    assert(c790_capture_observe(&o,&c)&&c.ack);
    assert(c790_capture_finish(&o,&c)&&stops==2&&c.stopped);
    c=setup(); mode=2;
    assert(c790_capture_prepare(&o,&c));
    stream=1;
    assert(!c790_capture_observe(&o,&c)&&c.polls==30);
    assert(c790_capture_finish(&o,&c)&&stops==2);
    c=setup(); mode=3;
    assert(c790_capture_prepare(&o,&c));
    stream=1;
    assert(!c790_capture_observe(&o,&c)&&c.polls==1);
    assert(c790_capture_finish(&o,&c));
    c=setup(); mode=4;
    assert(!c790_capture_prepare(&o,&c)&&!c.armed&&!latches);
    assert(c790_capture_finish(&o,&c)&&!stops);
    c=setup(); mode=5;
    assert(!c790_capture_prepare(&o,&c)&&!c.armed&&!latches&&idle_latches==1);
    assert(c.idle[2]==0 && c790_capture_finish(&o,&c)&&!stops);
    c=setup(); mode=6;
    assert(!c790_capture_prepare(&o,&c)&&c.armed&&!latches&&idle_latches==1);
    assert(c790_capture_finish(&o,&c)&&stops==2);
    c=setup(); mode=7; /* both zero until active latch, quiet */
    assert(c790_capture_prepare(&o,&c)&&c.zero_idle&&c.quiet_samples==3);
    assert(c.armed&&c.active_hi==1&&c.programmed[5]==c.addr_lo);
    assert(!stream&&c790_capture_finish(&o,&c)&&stops==2);
    c=setup(); mode=8; /* both persist zero; never permit source release */
    assert(!c790_capture_prepare(&o,&c)&&c.zero_idle&&c.armed);
    assert(c.quiet_samples==3&&!stream&&!c.polls);
    assert(c790_capture_finish(&o,&c)&&stops==2);
    c=setup(); mode=9; /* RX not quiet before arm */
    assert(!c790_capture_prepare(&o,&c)&&!c.armed&&c.quiet_samples==1);
    assert(c790_capture_finish(&o,&c)&&!stops);
    c=setup(); mode=10; /* RX not quiet after arm */
    assert(!c790_capture_prepare(&o,&c)&&c.armed&&c.quiet_samples==3);
    assert(c790_capture_finish(&o,&c)&&stops==2);
    c=setup(); mode=11; /* bridge unable to verify mute */
    assert(!c790_capture_prepare(&o,&c)&&!c.armed&&!c.quiet_samples);
    assert(c790_capture_finish(&o,&c)&&!stops);
    c=setup(); regs[0x28/4]|=1;
    assert(!c790_capture_prepare(&o,&c)&&!writes);
    puts("CM5-U5B.2: idle/active latch, muted-arm quiet gates, persistent-zero rejection, ACK/timeout/error and cleanup passed");
    /* The boot latch hook never authorizes TX, even on exact readback. */
    assert(sizeof(struct c790_latch_report)==216);
    struct c790_latch_context trial={0};
    trial.capture=setup();
    assert(!c790_latch_prepare(&o,&trial) && trial.exact && trial.capture.armed);
    assert(c790_latch_finish(&o,&trial) && trial.capture.stopped && !stream);
    trial=(struct c790_latch_context){0}; trial.capture=setup(); mode=8;
    assert(!c790_latch_prepare(&o,&trial) && !trial.exact && trial.capture.armed);
    assert(c790_latch_finish(&o,&trial) && trial.capture.stopped && !stream);
    trial=(struct c790_latch_context){0}; trial.capture=setup(); mode=9;
    assert(!c790_latch_prepare(&o,&trial) && !trial.exact && !trial.capture.armed && !writes);
    puts("CM5-U6A: muted boot latch never starts TX, exact/zero address and quiet rejection passed");
    for(unsigned m=0;m<13;++m) {
        struct c790_frame_report rep={0};
        struct c790_frame_context f={.iso=&iso,.window=aperture,.cmd=0x142,.report=&rep};
        f.capture=setup(); f.capture.length=C790_FRAME_SLOT_LEN; cmd=0x142; bme_writes=bad_window=reject_master=0;
        mode=8;
        if(m==1) bad_window=1;
        if(m==2) mode=12;
        if(m==3) mode=10;
        if(m==4) reject_master=1;
        const int ready=c790_frame_prepare(&o,&f);
        assert(ready==(m==0||m>=5));
        assert(bme_writes==(m==0||m>=4));
        if(ready) {
            assert(cmd==0x146 && f.bme_armed);
            stream=1;
            if(m==5) second_fail=1;
            if(m==6) bad_window=1;
            if(m>=7) pointer_mode=m==12?1:m-6;
            if(m==12) second_fail=1;
            assert(c790_frame_observe(&o,&f)==(m==0||m==7));
            assert(rep.first_ack);
            assert(rep.second_attempted==(m!=6));
            assert(rep.second_armed==(m==0||m==5||m==7||m==12));
            if(m==7||m==11||m==12) assert(rep.second_address_kind==3);
            if(m>=8&&m<=10) assert(!rep.second_address_kind);
            assert(latches==(m==6?1:2));
            if(m==6) bad_window=0;
            stream=0;
        }
        assert(c790_frame_finish(&o,&f)==(m!=1));
        assert(cmd==0x142);
    }
    /* Exact 720x577 / 176-row U7A hardware evidence. */
    c=setup();
    c.length=C790_FRAME_SLOT_LEN;
    assert(c790_capture_geometry(&c,720,577,0));
    c.addr_lo=0x03b28000u;
    c.programmed[5]=0x03b15ccfu; c.active_hi=1;
    struct c790_frame_report observed={.first_debug=0x000100b0,
        .first_end_lo=0x03b15ccf,.first_end_hi=1};
    assert(c790_frame_second_address(&c,&observed)==3);
    --observed.first_end_lo;
    assert(!c790_frame_second_address(&c,&observed));
    ++observed.first_end_lo; ++c.programmed[5];
    assert(!c790_frame_second_address(&c,&observed));
    --c.programmed[5]; observed.first_debug=0x10000;
    assert(!c790_frame_second_address(&c,&observed));
    observed.first_debug=0x10242;
    assert(!c790_frame_second_address(&c,&observed));
    /* Export report is fixed-size and decoded independent of alignment. */
    assert(sizeof(struct c790_frame_report)==408);
    struct c790_frame_report fr={.version=6,.base=0x3b000000,.width=720,.height=577,
        .stride=2160,.length=C790_FRAME_SLOT_LEN,.link=0x8f,.link_after=0x8f,
        .width_after=720,.height_after=577,.bme_armed=1,.command_after=0x142,
        .muted=1,.stopped=1,.ack=1,.status=0x100,.changed=1,.first_ack=1,.second_attempted=1,.second_armed=1,
        .second_address_kind=1,.second_length_read=C790_FRAME_SLOT_LEN/16,.second_stride_read=135};
    fr.burst_count=fr.burst_attempt=fr.burst_stage=4;
    fr.second_rows=577;
    fr.run_prepared=1; fr.run_attempt=fr.run_completed=60;
    fr.run_first_ack_us=1000; fr.run_gap_le25=59; fr.run_gap_sum_us=59000;
    fr.run_elapsed_us=60000; fr.run_min_gap_us=fr.run_max_gap_us=1000;
    fr.run_slot0_rows=577; fr.run_slot0_changed=1;
    fr.run_last_debug=(60u<<16)|60u*577u;
    const uint64_t end=(0x1000000000ULL+fr.base+C790_FRAME_SLOT2_OFF+577u*2160u-16u)>>4;
    fr.run_last_lo=(uint32_t)end; fr.run_last_hi=(uint32_t)(end>>32);
    for(unsigned i=0;i<4;++i)
        fr.burst[i]=(struct c790_burst_entry){.status=0x100,.rows=577,.changed=1};
    assert(c790_frame_export_ok(&fr));
    --fr.run_gap_le25; assert(!c790_frame_export_ok(&fr)); ++fr.run_gap_le25;
    ++fr.run_last_lo; assert(!c790_frame_export_ok(&fr)); --fr.run_last_lo;
    --fr.run_completed; assert(!c790_frame_export_ok(&fr)); ++fr.run_completed;
    fr.burst[2].rows=576; assert(!c790_frame_export_ok(&fr)); fr.burst[2].rows=577;
    fr.guards=1; assert(!c790_frame_export_ok(&fr)); fr.guards=0;
    fr.width_after=800; assert(!c790_frame_export_ok(&fr)); fr.width_after=720;
    fr.second_address_kind=3; fr.first_debug=0x100b0; fr.first_rows=175;
    assert(!c790_frame_export_ok(&fr)); fr.first_rows=176;
    assert(c790_frame_export_ok(&fr));
    /* A 240-frame report must carry the new version and exact wrap
     * arithmetic, plus the complete cadence histogram. */
    fr.version=7;fr.run_attempt=fr.run_completed=240;
    fr.run_last_debug=(240u<<16)|((240u*577u)&0xffffu);
    fr.run_gap_le25=239;fr.run_gap_sum_us=239000;fr.run_elapsed_us=240000;
    assert(c790_frame_export_ok(&fr));
    ++fr.run_last_debug;assert(!c790_frame_export_ok(&fr));--fr.run_last_debug;
    fr.version=6;assert(!c790_frame_export_ok(&fr));fr.version=7;
    fr.run_attempt=fr.run_completed=60;assert(!c790_frame_export_ok(&fr));
    fr.run_attempt=fr.run_completed=240;
    /* Restore existing version-6 fixture for the unaligned decode test. */
    fr.version=6;fr.run_attempt=fr.run_completed=60;
    fr.run_last_debug=(60u<<16)|60u*577u;
    fr.run_gap_le25=59;fr.run_gap_sum_us=59000;fr.run_elapsed_us=60000;
    assert(c790_frame_export_ok(&fr));
    assert(c790_wrapped_lines(0x0010ff00,0x00110141,577)==577);
    assert(c790_wrapped_lines(0xffffff00,0x00000141,577)==577);
    assert(!c790_wrapped_lines(0x0010ff00,0x00120141,577));
    assert(!c790_wrapped_lines(0x0010ff00,0x0011ffff,577));
    /* Static preview: exact BGR memory byte order, padded pitch, preserved aspect,
     * hash-before-write, no overlapping buffers, readback mismatch. */
    const uint8_t red[]={0,0,255}, green[]={0,255,0}, blue[]={255,0,0};
    const uint8_t white[]={255,255,255}, mixed[]={0x18,0x80,0xe8};
    assert(c790_preview_bgr888_to_rgb565(red)==0xf800);
    assert(c790_preview_bgr888_to_rgb565(green)==0x07e0);
    assert(c790_preview_bgr888_to_rgb565(blue)==0x001f);
    assert(c790_preview_bgr888_to_rgb565(white)==0xffff);
    assert(c790_preview_bgr888_to_rgb565(mixed)==0xec03);
    static uint8_t rgb[C790_FRAME_SLOT_LEN], display[1604u*600u];
    for(unsigned y=0;y<577;++y)
        for(unsigned x=0;x<720;++x) rgb[y*2160+3*x+(y>=288?0:2)]=255;
    fr.hash=c790_preview_hash(rgb,sizeof rgb,1,sizeof rgb);
    struct c790_preview_report pr={.version=1,.width=800,.height=600,
        .pitch=1604,.bytes=sizeof display};
    memset(display,0xa5,sizeof display);
    ++fr.hash; assert(!c790_preview_blit(rgb,&fr,display,&pr) &&
        pr.result==C790_PREVIEW_SOURCE && display[0]==0xa5); --fr.hash;
    --pr.bytes; assert(!c790_preview_blit(rgb,&fr,display,&pr) &&
        pr.result==C790_PREVIEW_LAYOUT); ++pr.bytes;
    assert(!c790_preview_blit(rgb,&fr,rgb,&pr));
    assert(c790_preview_blit(rgb,&fr,display,&pr));
    assert(c790_preview_hash(rgb,sizeof rgb,1,sizeof rgb)==fr.hash);
    assert(pr.x==26 && pr.y==0 && pr.draw_w==748 && pr.draw_h==600);
    assert(display[0]==0 && display[1]==0);
    assert(display[2*pr.x]==0 && display[2*pr.x+1]==0xf8);
    assert(display[599*pr.pitch+2*pr.x]==0x1f &&
           display[599*pr.pitch+2*pr.x+1]==0);
    for(unsigned y=0;y<600;++y)
        for(unsigned x=1600;x<1604;++x) assert(display[y*1604+x]==0xa5);
    display[0]=1;assert(!c790_preview_verify(display,&pr));
    display[0]=0;assert(c790_preview_verify(display,&pr) && !pr.result);
    puts("CM5-U8A.1: BGR888 to RGB565 preview, primary colours, bounds, aspect, pitch, source hash and readback passed");
    uint32_t cells[102]; unsigned char bytes[409];
    memcpy(cells,&fr,sizeof fr);
    for(unsigned i=0;i<102;++i)
        for(unsigned j=0;j<4;++j)
            bytes[1+i*4+j]=(unsigned char)(cells[i]>>(24-8*j));
    struct c790_frame_report decoded;
    assert(c790_frame_decode(bytes+1,408,&decoded) &&
           !memcmp(&fr,&decoded,sizeof fr));
    assert(!c790_frame_decode(bytes+1,407,&decoded));
    assert(c790_frame_hash_word(2166136261u,0x04030201u)==0x5734a87du);
    const struct c790_frame_mem mem={mem_read,mem_write,barrier,ticks,frequency,0,0,0,0,0,0,0,0};
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4) mem_write(i,C790_CAP_FILL);
    struct c790_frame_report scan={.stride=2160,.height=577};
    c790_frame_scan(&mem,&scan);
    assert(!scan.changed && !scan.guards);
    uint32_t blank_hash=scan.hash;
    mem_write(C790_CAP_OFF,0x01020304);
    mem_write(C790_FRAME_SLOT2_OFF,0x01020304);
    mem_write(C790_FRAME_SLOT2_OFF+C790_FRAME_SLOT_LEN,0);
    scan=(struct c790_frame_report){.stride=2160,.height=577}; c790_frame_scan(&mem,&scan);
    assert(scan.changed==1 && scan.first_changed==1 && scan.first_rows==1 && scan.second_rows==1 && scan.guards==1 && scan.hash!=blank_hash);
    for(unsigned i=0;i<C790_DMA_SIZE;i+=4) mem_write(i,C790_CAP_FILL);
    for(unsigned i=0;i<2160u*256u;i+=4) mem_write(C790_CAP_OFF+i,0);
    for(unsigned i=0;i<2160u*577u;i+=4) mem_write(C790_FRAME_SLOT2_OFF+i,0);
    scan=(struct c790_frame_report){.stride=2160,.height=577}; c790_frame_scan(&mem,&scan);
    assert(scan.first_rows==256 && scan.second_rows==577 && !scan.guards &&
           !scan.first_tail_changed && !scan.second_tail_changed);
    mem_write(C790_FRAME_SLOT2_OFF+2160u*577u,0);
    scan=(struct c790_frame_report){.stride=2160,.height=577}; c790_frame_scan(&mem,&scan);
    assert(scan.second_tail_changed==1 && !scan.guards);
    assert(c790_burst_lines(0x10241,0x20482,577)==577);
    assert(!c790_burst_lines(0x10241,0x30482,577));
    for(unsigned m=0;m<3;++m) {
        struct c790_frame_report rep={.height=601,.stride=2400};
        struct c790_frame_context f={.iso=&iso,.window=aperture,.cmd=0x142,.report=&rep,.mem=&mem};
        f.capture=setup(); f.capture.length=C790_FRAME_SLOT_LEN;
        cmd=0x142; bme_writes=bad_window=reject_master=0; mode=8;
        burst_model=1; if(m==1) burst_stall=3; if(m==2) burst_breach=3;
        for(unsigned i=0;i<C790_DMA_SIZE;i+=4) mem_write(i,C790_CAP_FILL);
        assert(c790_frame_prepare(&o,&f));
        stream=1;
        assert(c790_burst_observe(&o,&f)==(m==0));
        assert(rep.burst_count==(m==0?4:2));
        if(!m) {
            assert(completed==4 && rep.burst[0].rows==176);
            for(unsigned i=1;i<4;++i) assert(rep.burst[i].rows==601);
            assert(rep.burst[0].hash!=rep.burst[2].hash &&
                   rep.burst[1].hash!=rep.burst[3].hash && cmd==0x142);
        }
        if(m==2) assert(rep.burst_fault);
        stream=0;assert(c790_frame_finish(&o,&f)&&cmd==0x142);
    }
    for(unsigned m=0;m<4;++m) {
        struct c790_frame_report rep={.height=601,.stride=2400};
        struct c790_frame_context f={.iso=&iso,.window=aperture,.cmd=0x142,.report=&rep,.mem=&mem};
        f.capture=setup(); f.capture.length=C790_FRAME_SLOT_LEN;
        cmd=0x142; bme_writes=bad_window=reject_master=0; mode=8;
        burst_model=1; latch_cost=3;
        if(m==1) {burst_stall=7;slow_poll=5;}
        if(m==2) burst_breach=7;
        if(m==3) bad_ptr=7;
        for(unsigned i=0;i<C790_DMA_SIZE;i+=4) mem_write(i,C790_CAP_FILL);
        assert(c790_frame_prepare(&o,&f));
        stream=1;
        assert(c790_run_capture(&o,&f)==(m==0||m==2));
        assert(rep.burst_count==4 && rep.run_prepared==1);
        if(m==0||m==2) {
            assert(completed==64 && rep.run_completed==60 && !rep.run_fault && cmd==0x142);
            assert(rep.run_elapsed_us==477 && rep.run_min_gap_us==8 && rep.run_max_gap_us==8);
            assert(rep.run_first_ack_us==5 && rep.run_gap_sum_us==472 && rep.run_max_rearm_us==3 && rep.run_gap_le25==59 && !rep.run_gap_le50 && !rep.run_gap_over50);
            struct c790_frame_report final={.height=601,.stride=2400};
            c790_frame_scan(&mem,&final);
            assert(final.first_rows==601 && final.second_rows==601);
            assert(final.guards==(m==2));
        } else {
            assert(rep.run_completed==2 && rep.run_attempt==3);
            assert(rep.run_fault==(m==1?5:6));
            if(m==1) assert(f.capture.polls==10001);
        }
        stream=0;assert(c790_frame_finish(&o,&f)&&cmd==0x142);
    }
    for(unsigned m=0;m<16;++m) {
        struct c790_frame_report rep={.height=601,.stride=2400};
        struct c790_frame_mem smem=mem;
        smem.snapshot=snapshot;
        smem.snapshot_period=snapshot_period=m<2?5u:1u;
        deferred=m>=4;
        smem.present=deferred?present:0;
        concurrent=m>=7;smem.concurrent_copy=concurrent;
        struct c790_rearm_sweep sweep={0};
        smem.sweep=m>=14?&sweep:0;
        smem.endurance=m>=11;counter_saturate=m==13;trial_target=smem.endurance?C790_ENDURANCE_FRAMES:C790_RUN_FRAMES;
        presents=0;reject_present=(m==5||m==8)?1u:(m==6||m==9)?60u:(m==12||m==15)?120u:0u;
        struct c790_frame_context f={.iso=&iso,.window=aperture,.cmd=0x142,.report=&rep,.mem=&smem};
        f.capture=setup(); f.capture.length=C790_FRAME_SLOT_LEN;
        cmd=0x142; bme_writes=bad_window=reject_master=0; mode=8;
        burst_model=1; snapshots=0; reject_snapshot=m==10 || (m<4 && (m&1u));
        for(unsigned i=0;i<C790_DMA_SIZE;i+=4) mem_write(i,C790_CAP_FILL);
        assert(c790_frame_prepare(&o,&f));
        stream=1;
        assert(c790_run_capture(&o,&f)==(!reject_snapshot && !reject_present && !counter_saturate));
        if(counter_saturate) {
            assert(rep.run_fault==6 && rep.run_attempt==106 && rep.run_completed==105);
            stream=0;assert(c790_frame_finish(&o,&f)&&cmd==0x142);
            counter_saturate=0;
            continue;
        }
        assert(cmd==0x142);
        if(reject_present) {
            assert(rep.run_fault==10 && presents==reject_present);
            assert(rep.run_completed==((m==5||m==8)?2u:(m==12||m==15)?121u:60u));
            if(m==15) assert(sweep.version==1 && !sweep.complete &&
                sweep.bin[0].count==39 && sweep.bin[1].count==40 &&
                sweep.bin[2].count==40 && sweep.bin[3].count==1 &&
                !sweep.bin[4].count && !sweep.bin[5].count);
        } else if(!reject_snapshot) {
            assert(snapshots==trial_target/snapshot_period && rep.run_completed==trial_target && !rep.run_fault);
            if(deferred) assert(presents==trial_target);
            if(smem.endurance) {
                assert(rep.version==7 && completed==244 && burst_lines>2u*65536u);
                assert((rep.run_last_debug&0xffffu)==(burst_lines&0xffffu));
                assert(rep.run_gap_le25==239u);
                if(m==14) {
                    unsigned sum=0,count=0;
                    assert(sweep.version==1 && sweep.complete);
                    for(unsigned g=0;g<C790_SWEEP_GROUPS;++g) {
                        const struct c790_rearm_bin *b=&sweep.bin[g];
                        assert(b->count==(g?40u:39u));
                        assert(b->delay_us==c790_sweep_delay(g) && b->fast==b->count);
                        assert(b->rearm_min_us>=b->delay_us && b->rearm_max_us>=b->rearm_min_us);
                        assert(b->gap_min_us>=b->delay_us && b->gap_sum_us>=b->gap_min_us*b->count);
                        sum+=b->gap_sum_us;count+=b->count;
                    }
                    assert(count==239 && sum==rep.run_gap_sum_us);
                    assert(sweep.bin[5].rearm_max_us==sweep.bin[0].rearm_max_us);
                }
            }
            if(concurrent) {
                assert(bme_writes==4);
                struct c790_frame_report fr=rep;
                fr.width=800;fr.length=C790_FRAME_SLOT_LEN;
                uint8_t *slot0=(uint8_t *)buffer+C790_CAP_OFF;
                uint8_t *slot1=(uint8_t *)buffer+C790_FRAME_SLOT2_OFF;
                assert(c790_sequence_verify_pair(slot0,slot1,&fr,sample,pair_hash));
                slot0[0]^=1;
                assert(!c790_sequence_verify_pair(slot0,slot1,&fr,sample,pair_hash));
                slot0[0]^=1;
                slot1[0]^=1;
                assert(!c790_sequence_verify_pair(slot0,slot1,&fr,sample,pair_hash));
                slot1[0]^=1;
            }
        } else {
            assert(snapshots==1 && rep.run_completed==(concurrent?2u:snapshot_period) && rep.run_fault==(concurrent?10u:9u));
        }
        stream=0;assert(c790_frame_finish(&o,&f)&&cmd==0x142);
        if(snapshot_period==1 && !reject_snapshot && !reject_present) {
            assert(c790_preview_verify(live_display,&live_pr));
            live_display[0]^=1;
            assert(!c790_preview_verify(live_display,&live_pr));
        }
    }
    puts("CM5-U13P: isolated rearm delay sweep, grouped timing, partial failure, unchanged capture and restored BME passed");
    puts("CM5-U9A: 240-frame capture across two line-counter wraps, saturation rejection and post-wrap draw failure passed");
    puts("CM5-U8F: disjoint slot copy during other-slot completion, continuous BME, and failure cleanup passed");
    puts("CM5-U8E: deferred CPU presentation after next latch, in-flight/final failure and cleanup passed");
    puts("CM5-U8D: all 60 BME-off live draws, callback rejection and final readback mismatch passed");
    {
        static _Alignas(8) uint8_t input[C790_FRAME_SLOT_LEN+1u];
        static uint8_t reference[C790_SEQ_CAP];
        static _Alignas(8) uint8_t full[C790_FULL_CAP+2u];
        for(unsigned w=720;w<=800;w+=80)
            for(unsigned odd=0;odd<2;++odd)
                for(unsigned unaligned=0;unaligned<2;++unaligned) {
                    unsigned h=(w==720?576u:600u)+odd;
                    struct c790_frame_report f={.width=w,.height=h,
                        .stride=w*3u,.length=C790_FRAME_SLOT_LEN};
                    uint8_t *src=input+unaligned;
                    unsigned n=0;
                    for(unsigned i=0;i<f.stride*h;++i)
                        src[i]=(uint8_t)(i*97u+(i>>7));
                    for(unsigned i=f.stride*h;i<f.length;++i)
                        src[i]=(uint8_t)(C790_CAP_FILL>>(8u*(i&3u)));
                    for(unsigned y=0;y<h;y+=2)
                        for(unsigned x=0;x<w;x+=2)
                            for(unsigned k=0;k<3;++k)
                                reference[n++]=src[y*f.stride+x*3u+k];
                    uint32_t hash;
                    assert(c790_sequence_copy(src,&f,sample,&hash));
                    assert(!memcmp(reference,sample,n));
                    assert(hash==c790_preview_hash(reference,n,1,n));
                    const unsigned bytes=f.stride*h;
                    for(unsigned off=0;off<2;++off) {
                        memset(full,0xee,sizeof full);
                        assert(c790_snapshot_copy(src,&f,full+off,&hash,1));
                        assert(!memcmp(src,full+off,bytes));
                        assert(hash==c790_preview_hash(src,bytes,1,bytes));
                        assert(full[off+bytes]==0xee);
                        if(off) assert(full[0]==0xee);
                        uint32_t expected[2]={hash,hash};
                        assert(c790_snapshot_verify_pair(src,src,&f,full+off,expected,1));
                        expected[1]^=1;
                        assert(!c790_snapshot_verify_pair(src,src,&f,full+off,expected,1));
                        struct c790_preview_report q={.version=1,.width=800,
                            .height=600,.pitch=1604,.bytes=sizeof display};
                        assert(c790_live_draw(full+off,w,h,hash,display,&q));
                        assert(c790_preview_verify(display,&q));
                    }
                    src[f.length-1u]^=1u;
                    assert(!c790_sequence_copy(src,&f,sample,&hash));
                    assert(!c790_snapshot_copy(src,&f,full,&hash,1));
                }
        puts("CM5-U9B: full-resolution BGR copy, alignment, byte bounds, pair hashes, draw and tail rejection passed");
        puts("CM5-U8E: wide snapshot copy matches scalar reference, both widths/heights/alignments, final tail corruption rejected");
    }
    /* Reject a corrupt tail, validate half-resolution BGR and render it. */
    memset(rgb,0,sizeof rgb);
    for(unsigned i=577u*2160u;i<sizeof rgb;++i)
        rgb[i]=(uint8_t)(C790_CAP_FILL>>(8u*(i&3u)));
    rgb[2]=255;
    uint32_t hash;
    assert(c790_sequence_copy(rgb,&fr,sample,&hash));
    assert(sample[0]==0 && sample[1]==0 && sample[2]==255);
    assert(c790_preview_blit_pixels(sample,360,289,1080,1080u*289u,hash,display,&pr));
    assert(display[2*pr.x]==0 && display[2*pr.x+1]==0xf8);
    assert(c790_preview_verify(display,&pr));
    rgb[577u*2160u]^=1;
    assert(!c790_sequence_copy(rgb,&fr,sample,&hash));
    puts("CM5-U8B: completed-slot BME-off snapshots, failure, BGR decimation, tail reject and replay passed");
    struct c790_frame_report cadence={0};
    c790_run_record_gap(&cadence,19621);
    c790_run_record_gap(&cadence,39117);
    c790_run_record_gap(&cadence,60000);
    assert(cadence.run_gap_le25==1 && cadence.run_gap_le50==1 &&
           cadence.run_gap_over50==1 && cadence.run_min_gap_us==19621 &&
           cadence.run_max_gap_us==60000 && cadence.run_gap_sum_us==118738);
    puts("CM5-U7D: rapid polling, elapsed timeout, ACK cadence, rearm and report validation passed");
    puts("CM5-U7C: timed 60-frame run, no RAM access with BME enabled, timeout, pointer mismatch and final guards passed");
    puts("CM5-U7B: four-frame reuse, blocked-BME refill, cumulative counters, timeout and breach containment passed");
    puts("CM5-U7A.1: exact completed-frame pointer, mismatch, fresh ACK, timeout, aperture and export ABI passed");
    return 0;
}
