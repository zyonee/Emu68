#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_runtime_capture.h"
#include "../../../src/bcm2712/c790_boot_restart.h"

static const uint32_t fixture[102]={
    0x00000007u,0x00000000u,0x3b000000u,0x000002d0u,0x00000241u,0x00000870u,
    0x00170000u,0x0000008fu,0x00000000u,0x0000008fu,0x00000000u,0x000002d0u,
    0x00000241u,0x00000000u,0x00000000u,0x00000000u,0x00000001u,0x00000142u,
    0x00000001u,0x00000001u,0x01800111u,0x00f425e1u,0xbd850000u,0x000000bau,
    0x00000001u,0x0004c11cu,0x00000000u,0x5be54ebdu,0x03b22641u,0x00000001u,
    0x2000b201u,0x00010000u,0x00010001u,0x01800111u,0x0001022eu,0x9c7f0000u,
    0x00000001u,0x00049908u,0x28fdb3f5u,0x00000001u,0x00000001u,0x0000022eu,
    0x00000241u,0x00000000u,0x00000000u,0x03b22641u,0x00000001u,0x00017000u,
    0x00000087u,0x00000003u,0x00000004u,0x00000004u,0x00000004u,0x00000000u,
    0x01800111u,0x0001022eu,0x9c7f0000u,0x0000022eu,0x00049908u,0x28fdb3f5u,
    0x00000000u,0x01800111u,0x0002046fu,0xf6c60000u,0x00000241u,0x0004c11cu,
    0x5be54ebdu,0x00000000u,0x01800111u,0x000306b0u,0x18d00000u,0x00000241u,
    0x0004c11cu,0x5be54ebdu,0x00000000u,0x01800111u,0x000408f1u,0xdd970000u,
    0x00000241u,0x0004c11cu,0x5be54ebdu,0x00000000u,0x00000001u,0x000000f0u,
    0x000000f0u,0x00000000u,0x000408f1u,0x00f425e1u,0x03b3b046u,0x00000001u,
    0x0047e400u,0x00004c74u,0x00004c80u,0x00000241u,0x0004c11cu,0x5be54ebdu,
    0x00007d56u,0x00000015u,0x000000efu,0x00000000u,0x00000000u,0x00476630u,
};
static uint32_t regs[64], conf, mute, tx, debug;
static uint16_t cmd;
static uint32_t ram[C790_DMA_SIZE/4u], backup[2u*C790_FRAME_SLOT_LEN/4u];
static unsigned master_enables,ram_writes,transfers,pair_queued;
static uint64_t ticks;
static unsigned writes,arms,mem,mode,stream,stops,bridge_reads,link_reads,force_latches,discard_reads,discard_writes;
static uint32_t rd(uint32_t a)
{
    switch(a) {
    case 0xf3018014:return 2;
    case 0xf3018018:return 1;
    case 0xf3018020:return 4;
    case 0xf30180c4:return 0x10000800;
    case 0xf30180c8:case 0xf30180d0:case 0xf3120004:return 1;
    case 0xf312002c:return 0;
    case 0xf3114000:return 0x3132302a;
    case 0xf3114004:return 0;
    case 0xf3114008:case 0xf3114040:case 0xf3114044:return 1;
    case 0xf3114048:return mode==7?0:0x10000;
    case 0xf311404c:return 0x10001;
    default:
        assert(a>=C790_CSI && a<C790_CSI+sizeof regs);
        if(a==C790_CSI+0x38u) return debug;
        if(a==C790_CSI+0x0cu && mode==22 && ++discard_reads==2)
            ++regs[0x0c/4];
        return regs[(a-C790_CSI)/4];
    }
}
static void wr(uint32_t a,uint32_t v)
{
    assert(a>=C790_CSI && a<C790_CSI+sizeof regs);
    ++writes;
    if(a==C790_CSI){regs[0]&=~v;return;}
    if(a==C790_CSI+0x0cu || a==C790_CSI+0x10u) {
        assert(!arms && !mem && v==0 && !stream);
        ++discard_writes;
        if(mode==25) return;
        if(mode==27 || mode==28 || mode==29)
            v=regs[(a-C790_CSI)/4]&0xff000000u;
        if(mode==28) v|=1;
    }
    if(a==C790_CSI+0x28 && v==C790_CH_ACTIVE) {++arms;assert(mode>=30 ? !mem : mem==1);}
    if(a==C790_CSI+0x28 && v==8) {
        ++stops;
        if(mode==20) ++debug;
    }
    if(mode>=16 && mode<30 && a==C790_CSI+0x2c) {
        if(stops && !arms) ++force_latches;
        if((mode!=17 && mode!=26) || force_latches<2) v=0x03b3b046u;
    }
    if(mode==1 && a==C790_CSI+0x2c) v=0;
    if(mode>=30 && a==C790_CSI+0x2c) {
        if(mode==30 || (mode==31 && !arms) || (mode>=36 && mode<46 && mode!=37)) v=0x03b3b046u;
        if(mode==33 || (mode==45 && arms)) v=0x03b3b045u;
        if(mode>=46) {
            if(transfers==1 && stream && cmd==0x146) {
                ++pair_queued;
                if(mode==50) v=0x03b3b045u;
                else if(mode!=47) v=regs[0x2c/4];
            } else if(mode!=47) v=regs[0x2c/4];
        }
    }
    if(mode==2 && a==C790_CSI+0x28 && v==C790_CH_ACTIVE) v=0;
    regs[(a-C790_CSI)/4]=v;
}
static int bread(uint16_t reg,unsigned n,uint32_t *v)
{
    (void)n;
    ++bridge_reads;
    if(mode==8 && reg==0x238) return 0;
    switch(reg) {
    case 0x857f:*v=mute;break;case 4:*v=conf;break;
    case 0x238:*v=tx;break;case 0x410:*v=0;break;
    case 0x8520:++link_reads;*v=0x8f;break;case 0x8522:*v=mode==12?1:0;break;
    case 0x8582:*v=mode==10?800:mode==11?1024:720;break;
    case 0x8588:
        *v=mode==10?601:
            (mode==7 || (mode==9 && link_reads>2) ||
             (mode==13 && link_reads>4) ||
             (mode==14 && link_reads>6) ||
             (mode==15 && link_reads>8))?576:577;
        break;
    default:assert(0);
    }
    return 1;
}
static int bwrite(uint16_t reg,unsigned n,uint32_t v)
{
    (void)n;
    switch(reg) {
    case 0x857f:mute=v;break;
    case 4:conf=v;if(v==0xe27){assert(arms && (mode>=36 ? cmd==0x146 : mem));stream=1;}else stream=0;break;
    case 0x238:tx=v;break;
    default:assert(0);
    }
    return 1;
}
static void delay(unsigned n)
{
    (void)n;
    if(mode==23 && discard_writes==2) {
        regs[0]|=0x01000000u;
        regs[0x0c/4]=0x24000001u;
    }
    if(mode==29 && discard_writes==2) {
        ++discard_reads;
        if(discard_reads==2) regs[0x0c/4]^=0x01000000u;
    }
    if(stream && mode<36 && mode!=3 && !(regs[0]&C790_FE_ACK)) {
        regs[0]=C790_FE_ACK;
        unsigned h=mode==10?601:577, stride=mode==10?2400:2160;
        debug+=0x10000u+h;
        uint64_t end=(0x103b100000ULL+(uint64_t)h*stride-16u)>>4;
        regs[0x2c/4]=(uint32_t)end;
        regs[0x3c/4]=(uint32_t)(end>>32);
        if(mode==4) regs[0x2c/4]^=1;
    }
}
static int mapping(void){return mode!=5;}
static int prepare(void){++mem;return mode!=6;}
static uint32_t iso_read(unsigned off)
{
    switch(off) {
    case C790_ISO_LO:return 0x3b000007;
    case C790_ISO_HI:return 0x10;
    case C790_ISO_RLO:return 0x3b000001;
    case C790_ISO_RHI:return 0;
    case C790_ISO_MISC:return 7u<<27;
    default:assert(0);return 0;
    }
}
static uint16_t iso_cmd(void){return cmd;}
static void iso_set(uint16_t v)
{
    assert(v==0x142 || (mode>=36 && v==0x146));
    if(v==0x146) {++master_enables;assert(arms && ram_writes);
        if(mode==43) return;
    }
    cmd=v;
}
static void iso_delay(unsigned us)
{
    if(mode>=46) {
        if(us!=5 || !stream || cmd!=0x146 || transfers>=2 ||
           (transfers==1 && (!pair_queued || mode==48 || mode==50))) return;
        unsigned second=transfers++;
        unsigned lines=second?(mode==49?576u:577u):(mode==47?577u:5u);
        unsigned off=second?C790_FRAME_SLOT2_OFF:C790_CAP_OFF;
        for(unsigned i=0;i<lines*2160u;i+=4) ram[(off+i)/4]=2u+second;
        if(second && mode==51) ram[0]=0;
        if(second && mode==52) return;
        debug=(((debug>>16)+1u)<<16)|((debug+lines)&0xffffu);
        regs[0]=C790_FE_ACK;
        uint64_t end=(0x103b000000ULL+off+(uint64_t)lines*2160u-16u)>>4;
        regs[0x2c/4]=(uint32_t)end;
        regs[0x3c/4]=(uint32_t)(end>>32);
        return;
    }
    if(mode<36 || us!=5 || !stream || cmd!=0x146 || transfers || mode==38)
        return;
    ++transfers;
    unsigned lines=mode==36?400u:577u;
    unsigned off=mode==41?C790_FRAME_SLOT2_OFF:C790_CAP_OFF;
    for(unsigned i=0;i<lines*2160u;i+=4) ram[(off+i)/4]=2u;
    if(mode==40) ram[0]=0;
    if(mode==44) return;
    debug+=0x10000u+lines;
    regs[0]=C790_FE_ACK;
    uint64_t end=(0x103b100000ULL+(uint64_t)lines*2160u-16u)>>4;
    regs[0x2c/4]=(uint32_t)end+(mode==39);
    regs[0x3c/4]=(uint32_t)(end>>32);
}
static uint64_t timer(void){return ++ticks*5u;}
static uint32_t freq(void){return 1000000u;}
static void write_mem(unsigned off,uint32_t v)
{
    assert(cmd==0x142 && ((off>=C790_CAP_OFF &&
           off<C790_CAP_OFF+C790_FRAME_SLOT_LEN) ||
           (mode>=46 && off>=C790_FRAME_SLOT2_OFF &&
           off<C790_FRAME_SLOT2_OFF+C790_FRAME_SLOT_LEN)));
    ++ram_writes;
    if(mode==42 && ram_writes==1) return;
    ram[off/4]=v;
}
static int iso_quiet(void){return 1;}
static uint32_t read_mem(unsigned off)
{
    if(mode>=36) {assert(cmd==0x142);return ram[off/4];}
    if(mode==35 && arms && !off) return 0;
    if(off==C790_CAP_OFF || off==C790_FRAME_SLOT2_OFF) return 1;
    return C790_CAP_FILL;
}
static void barrier(void){}
static void restart_tests(const struct c790_phy_ops *p,struct c790_frame_report f)
{
    const struct c790_iso_ops iso={.read=iso_read,.command=iso_cmd,
        .set_command=iso_set,.quiet=iso_quiet};
    const struct c790_frame_mem m={.read=read_mem,.barrier=barrier};
    struct c790_frame_report scan={.height=f.height,.stride=f.stride};
    mode=30;arms=0;c790_frame_scan(&m,&scan);
    f.run_slot0_hash=scan.first_hash;f.hash=scan.hash;
    f.run_slot0_changed=scan.first_changed;f.changed=scan.changed;
    assert(c790_frame_export_ok(&f));
    assert(sizeof(struct c790_restart_report)==244);
    for(mode=30;mode<=35;++mode) {
        for(unsigned i=0;i<64;++i) regs[i]=0;
        conf=0xe24;mute=0xd0;tx=0;debug=f.run_last_debug;
        regs[0x2c/4]=f.run_last_lo;regs[0x3c/4]=f.run_last_hi;
        regs[0]=0x01800111u;regs[0x0c/4]=0x24016d46;
        regs[0x10/4]=0x36000107;
        writes=arms=mem=stream=stops=bridge_reads=link_reads=0;
        cmd=mode==34?0x146:0x142;
        struct c790_restart_report r={.version=1};
        int ok=c790_boot_restart(&iso,p,&m,&f,&r);
        assert(cmd==0x142 && !stream && !mem && !tx && mute==0xd0);
        if(mode<=32) {
            assert(ok && r.result==C790_RESTART_PASS && arms==1 && r.stopped);
            assert(r.idle_kind==(mode==32?1:2));
            assert(r.active_kind==(mode==30?2:1));
        } else if(mode==33) {
            assert(ok && r.result==C790_RESTART_IDLE && !arms && r.stopped);
        } else if(mode==34) {
            assert(!ok && r.result==C790_RESTART_FATAL && !writes);
        } else {
            assert(!ok && r.result==C790_RESTART_FATAL && r.guards==1);
        }
    }
    puts("CM5-U10B: isolated muted restart, stale/exact latches, bad address, BME refusal and guard containment passed");
}
static void restart_capture_tests(const struct c790_phy_ops *p,struct c790_frame_report f)
{
    const struct c790_iso_ops iso={.read=iso_read,.command=iso_cmd,
        .set_command=iso_set,.quiet=iso_quiet,.delay=iso_delay};
    const struct c790_frame_mem m={.read=read_mem,.write=write_mem,
        .barrier=barrier,.ticks=timer,.frequency=freq};
    assert(sizeof(struct c790_restart_capture_report)==100);
    for(mode=36;mode<=45;++mode) {
        cmd=0x142;
        for(unsigned i=0;i<C790_DMA_SIZE/4u;++i) ram[i]=C790_CAP_FILL;
        for(unsigned i=0;i<f.height*f.stride;i+=4) {
            ram[(C790_CAP_OFF+i)/4]=1;
            ram[(C790_FRAME_SLOT2_OFF+i)/4]=1;
        }
        struct c790_frame_report scan={.height=f.height,.stride=f.stride};
        c790_frame_scan(&m,&scan);
        f.run_slot0_hash=scan.first_hash;f.hash=scan.hash;
        f.run_slot0_changed=scan.first_changed;f.changed=scan.changed;
        assert(c790_frame_export_ok(&f));
        for(unsigned i=0;i<64;++i) regs[i]=0;
        conf=0xe24;mute=0xd0;tx=0;debug=f.run_last_debug;
        regs[0x2c/4]=f.run_last_lo;regs[0x3c/4]=f.run_last_hi;
        regs[0]=0x01800111u;regs[0x0c/4]=0x2401818f;
        regs[0x10/4]=0x36000108;
        writes=arms=mem=stream=stops=bridge_reads=link_reads=0;
        master_enables=ram_writes=transfers=0;ticks=0;
        struct c790_restart_report r={.version=1};
        struct c790_restart_capture_report q={.version=1,.result=C790_RC_NOT_RUN};
        int ok=c790_boot_restart_ex(&iso,p,&m,&f,&r,&q,backup);
        assert(cmd==0x142 && !stream && !tx && mute==0xd0);
        if(mode==36 || mode==37) {
            assert(ok && q.result==C790_RC_PASS && q.restored && q.ack &&
                q.lines==(mode==36?400u:577u) && q.rows==q.lines &&
                q.master_kind==(mode==36?2:1) && master_enables==1);
        } else if(mode==38 || mode==42 || mode==43) {
            assert(ok && q.result==(mode==38?C790_RC_ACK:
                mode==42?C790_RC_MEMORY:C790_RC_MASTER) && q.restored);
            assert(master_enables==(mode==42?0:1));
        } else if(mode==45) {
            assert(ok && r.result==C790_RESTART_ACTIVE &&
                q.result==C790_RC_NOT_RUN && !master_enables && !ram_writes);
        } else {
            assert(!ok && q.result==C790_RC_FATAL && !q.restored &&
                master_enables==1);
            if(mode==40) assert(q.guards==1);
        }
        if(ok) {
            scan=(struct c790_frame_report){.height=f.height,.stride=f.stride};
            c790_frame_scan(&m,&scan);
            assert(scan.first_hash==f.run_slot0_hash && scan.hash==f.hash &&
                   !scan.guards && !scan.first_tail_changed && !scan.second_tail_changed);
        }
    }
    puts("CM5-U10C: isolated stale/exact restart capture, partial/full frame, idle timeout, failed fill/BME, pointer/guard/slot rejection and restoration passed");
}
static void restart_pair_tests(const struct c790_phy_ops *p,struct c790_frame_report f)
{
    const struct c790_iso_ops iso={.read=iso_read,.command=iso_cmd,
        .set_command=iso_set,.quiet=iso_quiet,.delay=iso_delay};
    const struct c790_frame_mem m={.read=read_mem,.write=write_mem,
        .barrier=barrier,.ticks=timer,.frequency=freq};
    assert(sizeof(struct c790_restart_pair_report)==76);
    for(mode=46;mode<=52;++mode) {
        cmd=0x142;
        for(unsigned i=0;i<C790_DMA_SIZE/4u;++i) ram[i]=C790_CAP_FILL;
        for(unsigned i=0;i<f.height*f.stride;i+=4) {
            ram[(C790_CAP_OFF+i)/4]=1;
            ram[(C790_FRAME_SLOT2_OFF+i)/4]=1;
        }
        struct c790_frame_report scan={.height=f.height,.stride=f.stride};
        c790_frame_scan(&m,&scan);
        f.run_slot0_hash=scan.first_hash;f.hash=scan.hash;
        f.run_slot0_changed=scan.first_changed;f.changed=scan.changed;
        assert(c790_frame_export_ok(&f));
        for(unsigned i=0;i<64;++i) regs[i]=0;
        conf=0xe24;mute=0xd0;tx=0;debug=f.run_last_debug;
        regs[0x2c/4]=f.run_last_lo;regs[0x3c/4]=f.run_last_hi;
        regs[0]=0x01800111u;regs[0x0c/4]=0x2401818f;
        regs[0x10/4]=0x36000108;
        writes=arms=mem=stream=stops=bridge_reads=link_reads=0;
        master_enables=ram_writes=transfers=pair_queued=0;ticks=0;
        struct c790_restart_report r={.version=1};
        struct c790_restart_capture_report q={.version=1,.result=C790_RC_NOT_RUN};
        struct c790_restart_pair_report pair={.version=1,.result=C790_RP_NOT_RUN};
        int ok=c790_boot_restart_mode(&iso,p,&m,&f,&r,&q,backup,&pair);
        assert(cmd==0x142 && !stream && !tx && mute==0xd0 && master_enables==1);
        if(mode==46 || mode==47) {
            assert(ok && q.result==C790_RC_PASS && pair.result==C790_RP_PASS &&
                q.restored && pair.restored && pair.backup && pair.prepared &&
                pair.queued && pair.ack && pair.lines==577 && pair.rows==577 &&
                pair.kind==(mode==47?1u:2u) && q.lines==(mode==47?577u:5u));
        } else if(mode==48 || mode==50) {
            assert(ok && q.result==C790_RC_PASS && q.restored && pair.restored &&
                pair.result==(mode==48?C790_RP_ACK:C790_RP_QUEUE));
        } else {
            assert(!ok && q.result==C790_RC_FATAL && pair.result==C790_RP_FATAL &&
                !q.restored && !pair.restored);
        }
        if(ok) {
            scan=(struct c790_frame_report){.height=f.height,.stride=f.stride};
            c790_frame_scan(&m,&scan);
            assert(scan.first_hash==f.run_slot0_hash && scan.hash==f.hash &&
                   !scan.guards && !scan.first_tail_changed && !scan.second_tail_changed);
        }
    }
    puts("CM5-U10D: isolated two-slot restart, partial/full, stale/exact, second timeout, bad latch, partial second, guard and missing ACK passed");
}
int main(void)
{
    unsigned char dt[408];
    struct c790_frame_report f;
    for(unsigned i=0;i<102;++i)
        for(unsigned j=0;j<4;++j)dt[4*i+j]=(uint8_t)(fixture[i]>>(24-8*j));
    assert(c790_frame_decode(dt,sizeof dt,&f)&&c790_frame_export_ok(&f));
    const struct c790_phy_ops p={rd,wr,bread,bwrite,delay};
    const struct c790_rt_ops o={&p,mapping,prepare};
    for(mode=0;mode<=29;++mode) {
        for(unsigned i=0;i<64;++i) regs[i]=0;
        conf=0xe24;mute=0xd0;tx=0;debug=0x00f425e1;
        writes=arms=mem=stream=stops=bridge_reads=link_reads=force_latches=discard_reads=discard_writes=0;
        if(mode>=16) {
            regs[0x2c/4]=mode==19?0x03b3b045u:f.run_last_lo;
            regs[0x3c/4]=f.run_last_hi;
            debug=f.run_last_debug+(mode==18);
        }
        if(mode>=21) {
            regs[0]=0x01800000;
            regs[0x0c/4]=0x24016d46;
            regs[0x10/4]=0x36000107;
            if(mode==24) regs[0]|=0x00200000;
        }
        struct c790_rt_report r=c790_rt_run(&o,&f);
        if(mode==0) assert(!r.result && r.lines==577 && r.stopped && r.muted);
        else if(mode==10) {
            assert(!r.result && r.lines==601 && r.width==800 && r.height==601 && r.stride==2400);
            assert(regs[0x30/4]==150 && regs[0x40/4]==((601u<<16)|800u));
        } else if(mode==17 || mode==26) {
            assert(!r.result && r.force_attempted && r.latch_samples==5);
            assert(r.lines==577 && r.stopped && r.muted && arms==1 && mem==1);
        } else assert(r.result);
        if(mode==1) assert(r.result==C790_RT_LATCH&&!arms&&!mem);
        if(mode==2) assert(r.result==C790_RT_ARM&&stops);
        if(mode==3) assert(r.result==C790_RT_ACK&&stops);
        if(mode==4) assert(r.result==C790_RT_EVIDENCE&&stops);
        if(mode==5) assert(!writes&&!mem&&!arms);
        if(mode==6) assert(!arms&&mem);
        if(mode==7) {
            assert(r.result==C790_RT_IDLE && r.initial_samples==1);
            assert(r.initial[0].failures==C790_RT_BAD_RX);
            assert(r.initial[0].valid_bridge==0x1ff && !writes&&!mem&&!arms);
        }
        if(mode==8) {
            assert(r.result==C790_RT_IDLE && r.initial_samples==1);
            assert(r.initial[0].failures==C790_RT_BAD_I2C);
            assert(r.initial[0].valid_bridge==3 && bridge_reads==3);
            assert(!writes&&!mem&&!arms);
        }
        if(mode==9) {
            assert(r.result==C790_RT_IDLE && r.initial_samples==2);
            assert(!r.initial[0].failures && r.initial[1].failures==C790_RT_BAD_HEIGHT);
            assert(!writes&&!mem&&!arms);
        }
        if(mode==11 || mode==12) {
            assert(r.result==C790_RT_IDLE && r.initial_samples==1);
            assert(r.initial[0].failures==C790_RT_BAD_GEOMETRY);
            assert(!writes&&!mem&&!arms);
        }
        if(mode>=13 && mode<=15) {
            assert(r.result==C790_RT_GEOMETRY && r.geometry_check==mode-12);
            assert(mem && r.stopped && r.muted);
            if(mode==13) assert(!arms);
            else assert(arms && stops);
        }
        if(mode==16) {
            assert(r.result==C790_RT_LATCH && r.force_attempted && r.latch_samples==4);
            assert(!arms && !mem && r.stopped && r.muted);
        }
        if(mode==18 || mode==19) {
            assert(r.result==C790_RT_LATCH && !r.force_attempted && r.latch_samples==1);
            assert(!arms && !mem);
        }
        if(mode==20) {
            assert(r.result==C790_RT_LATCH && r.force_attempted && r.latch_samples==2);
            assert(!arms && !mem);
        }
        if(mode==21 || mode==26 || mode==27) {
            assert(r.discard_cleared && r.discard_samples==4 && discard_writes==2);
            assert(r.force_attempted);
            if(mode==21 || mode==27) assert(r.result==C790_RT_LATCH&&!arms&&!mem);
        }
        if((mode>=22 && mode<=25) || mode==28 || mode==29) {
            assert(r.result==C790_RT_LATCH && !r.discard_cleared && !r.force_attempted);
            assert(!arms && !mem);
            if(mode==22 || mode==24) assert(!discard_writes);
            else assert(discard_writes==2);
        }
        assert(!stream);
    }
    restart_tests(&p,f);
    restart_capture_tests(&p,f);
    restart_pair_tests(&p,f);
    puts("CM5-U10A: warm capture, exact idle/active latch, timeout, malformed pointer, mapping and memory refusal passed");
    puts("CM5-U10A.1: complete initial-state evidence, I2C failure and changing geometry passed");
    puts("CM5-U10A.2: observed 800x601 runtime geometry, unsupported and interlaced rejection, pre-arm, pre-stream and post-stop drift passed");
    puts("CM5-U10A.3: retained boot pointer, disabled FORCE/double latch, exact recovery, unexpected pointer/debug rejection passed");
    puts("CM5-U10A.4: exact historical discard clear, fresh activity, overflow and failed clear rejection passed");
    puts("CM5-U10A.5: retained DT/VC metadata accepted, nonzero count and post-clear metadata drift rejected");
    return 0;
}
