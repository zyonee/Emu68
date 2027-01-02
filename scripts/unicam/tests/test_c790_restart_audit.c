#include <assert.h>
#include <stdio.h>
#include "../amiga/c790_restart_live.h"
#include "../amiga/c790_hvs_present.h"
static struct c790_rt_latch hw;
static unsigned writes,mode,checks,memcalls;
static uint32_t rd(uint32_t a)
{
    switch(a) {
    case 0xf3114048:return 0x10000;
    case 0xf311404c:return 0x10001;
    case 0xf312002c:return 0;
    case C790_CSI:return hw.status;
    case C790_CSI+0x28:return hw.ctrl;
    case C790_CSI+0x2c:return hw.lo;
    case C790_CSI+0x3c:return hw.hi;
    case C790_CSI+0x34:return hw.length;
    case C790_CSI+0x30:return hw.stride;
    case C790_CSI+0x40:return hw.size;
    case C790_CSI+0x38:return hw.debug;
    case C790_CSI+8:case C790_CSI+12:case C790_CSI+16:case C790_CSI+20:
        return hw.discard[(a-C790_CSI-8)/4];
    case C790_CSI+0x20:case C790_CSI+0x68:
    case C790_CSI+0xa8:case C790_CSI+0xe8:return 0;
    default:assert(0);return 0;
    }
}
static void wr(uint32_t a,uint32_t v)
{
    const unsigned off[]={0x40,0x34,0x30,0x3c,0x2c};
    assert(!hw.ctrl && writes<10 && a==C790_CSI+off[writes%5]);
    ++writes;
    switch(a-C790_CSI) {
    case 0x40:hw.size=v;break;
    case 0x34:hw.length=v;break;
    case 0x30:hw.stride=v;break;
    case 0x3c:assert(v==1);if(mode!=1) hw.hi=v;break;
    case 0x2c:
        assert(v==(writes==5?0x03b10000u:0x03b28000u));
        if(mode!=1) hw.lo=v;
        if(mode==2) ++hw.lo;
        break;
    default:assert(0);
    }
    if(mode==3 && writes==1) hw.ctrl=1;
}
static int bread(uint16_t a,unsigned bytes,uint32_t *v)
{
    (void)bytes;
    switch(a) {
    case 0x857f:*v=0xd0;break;
    case 4:*v=0xe24;break;
    case 0x238:case 0x410:case 0x8522:*v=0;break;
    case 0x8520:*v=0x8f;break;
    case 0x8582:*v=(mode==8 || (mode==9 && writes))?800:720;break;
    case 0x8588:*v=mode==8?601:577;break;
    default:assert(0);
    }
    return 1;
}
static void delay(unsigned d)
{
    assert(d==2);
    if(mode==5) ++hw.debug;
    if(mode==6) ++hw.discard[1];
}
static int mapping(void){++checks;return mode!=4 || writes==0;}
static int memory_ok(void){++memcalls;return mode!=7;}
static void test_stage(const struct c790_frame_report *f,
                       const struct c790_restart_evidence *e,
                       const struct c790_rt_latch *l)
{
    const struct c790_phy_ops p={rd,wr,bread,0,delay};
    const struct c790_rt_ops o={&p,mapping,0};
    for(mode=0;mode<=9;++mode) {
        struct c790_rt_report g={.width=720,.height=577,.vi=0};
        if(mode==8) {g.width=800;g.height=601;}
        hw=*l;writes=checks=memcalls=0;
        struct c790_stage_report r=c790_stage_run(&o,f,e,l,&g,memory_ok);
        assert(writes==r.writes && checks);
        if(mode==0 || mode==1 || mode==8) {
            assert(!r.result && r.memory && memcalls==1 && writes==10);
            assert(r.kind[0]==(mode==1?C790_STAGE_RETAINED:C790_STAGE_EXACT));
            assert(r.kind[1]==r.kind[0]);
            assert(hw.size==l->size && hw.stride==l->stride && hw.length==l->length);
            assert(r.latch[0][0].size==((g.height<<16)|g.width));
        } else {
            assert(r.result && !r.memory && memcalls==(mode==7));
            assert(writes==((mode==3 || mode==4 || mode==9)?1:mode==7?10:5));
        }
    }
    mode=0;hw=*l;hw.ctrl=1;writes=memcalls=0;
    const struct c790_rt_report g={.width=720,.height=577,.vi=0};
    assert(c790_stage_run(&o,f,e,&hw,&g,memory_ok).result==C790_STAGE_GATE);
    assert(!writes && !memcalls);
    puts("CM5-U11B: disabled-only 720x577/800x601 staging, retained/exact pointer, restore, ownership, mapping, debug, discard and memory gates passed");
}
static unsigned lm,la,ls,lf,lt,lmut,lconf,lp,lq,lframes;
static unsigned pipe_case,pipe_mapping_fail,pipe_queue_samples;
static unsigned compact_fault,compact_maps,compact_reads;
static unsigned early_case,early_progress,early_static;
static unsigned stream_case,stream_phase,stream_static,stream_clears;
static unsigned stream_target=120,stream_fault_frame=95;
static unsigned edge_debug_reads;
static void stream_next_line(void)
{
    hw.status|=1u;
    hw.lo=(lframes&1u?0x03b28000u:0x03b10000u)+hw.stride-1u;
    ++hw.debug;
}
static void live_delay(unsigned d);
static uint32_t live_rd(uint32_t a)
{
    ++compact_reads;
    if(stream_case==17 && lframes==37 && (hw.status&C790_FE_ACK) &&
       a==C790_CSI+0x38u && ++edge_debug_reads==2) stream_next_line();
    if(pipe_case==3 && a==C790_CSI+0x28u && lq>=2 && lframes==lq &&
       ++pipe_queue_samples==2) live_delay(1);
    if(a==C790_CSI+0x24) return 1;
    if(a==C790_CSI+0x44) return 0;
    return rd(a);
}
static void live_wr(uint32_t a,uint32_t v)
{
    ++writes;
    if(a==C790_CSI){
        if(stream_case && hw.ctrl==C790_CH_ACTIVE && lconf==0xe27) {
            if(v==1u) {
                assert(stream_phase==1 && lq==lframes+1 && (hw.status&1u));
                if(stream_case==3 && lframes==95) return;
                ++stream_clears;
            } else {
                assert(v==(C790_FE_ACK|0x10u) && stream_phase==2);
                if(stream_case==9 && lframes==95) return;
                stream_phase=0;
                if(stream_case==15 && lframes==37) stream_phase=1;
                if(stream_case==14) {
                    /* Next FS arrives before prior ACK is cleared. */
                    stream_phase=1;
                    hw.status|=1u;
                    hw.lo=(lframes&1u?0x03b28000u:0x03b10000u)+1u;
                }
            }
        }
        if((lm!=26 || lframes!=3) && (lm!=36 || lframes!=95)) hw.status&=~v;
        if(lframes==95 && lq==94 && (v&C790_FE_ACK)) {
            if(compact_fault==1) ++hw.stride;
            if(compact_fault==2) pipe_mapping_fail=1;
            if(compact_fault==3) hw.status|=C790_FE_ACK;
        }
        return;
    }
    if(a==C790_CSI+0x0c || a==C790_CSI+0x10) {
        assert(!hw.ctrl && !v);
        if(lm!=4) hw.discard[(a-C790_CSI-8)/4]&=0xff000000u;
        return;
    }
    if(a==C790_CSI+0x28) {
        if(v==C790_CH_ACTIVE) {++la;assert(memcalls==1 && !lt && lmut==0xd0);}
        else {assert(v==8 && la);++ls;}
        hw.ctrl=v;return;
    }
    if(a==C790_CSI+0x2c) {
        assert(v==0x03b10000 || (lp && v==0x03b28000));
        if(ls) {hw.ctrl=0;return;}
        if(stream_case && lconf==0xe27) {
            assert(stream_phase==1 && lq==lframes && stream_static==3);
            assert(v==(lframes&1u?0x03b10000u:0x03b28000u));
            assert((hw.status&1u) && !(hw.status&(C790_FE_ACK|0x10u)));
            ++lq;stream_static=0;
            return; /* active pointer remains in the current slot */
        }
        if(early_case && lconf==0xe27 && v==0x03b28000u) {
            assert(!lframes && !lq && early_progress==1 && early_static==3);
            assert((hw.status&1u) && !(hw.status&(0x10u|C790_FE_ACK)));
            ++lq;
            if(early_case==12) hw.lo=0x03b50000u;
            return; /* active pointer stays in slot0 */
        }
        if(lp && lframes) {
            assert(hw.ctrl==C790_CH_ACTIVE && lframes==lq+1 && !(hw.status&C790_FE_ACK));
            assert(v==(lframes&1?0x03b28000u:0x03b10000u));
            ++lq;
            if(lm!=11 && lm!=18 && lm!=25 && lm!=29 && lm!=30)
                hw.lo=v+(lm==14 || (lm==23 && lq==4) || (lm==37 && lq==95));
            pipe_queue_samples=0;
            return;
        }
        if(lm!=1 && lm!=2 && lm!=5 && lm!=6 && lm!=7) hw.lo=v;
        if(lm==3 || (lm==8 && hw.ctrl==C790_CH_ACTIVE)) ++hw.lo;
        return;
    }
    if(stream_case && hw.ctrl==C790_CH_ACTIVE && lconf==0xe27) {
        assert(stream_phase==1 && lq==lframes && stream_static<3);
        assert(a==C790_CSI+(stream_static==0?0x34u:stream_static==1?0x30u:0x3cu));
        ++stream_static;
        if(stream_case==5 && lframes==95 && stream_static==3) hw.status|=0x10u;
    } else if(early_case && hw.ctrl==C790_CH_ACTIVE && lconf==0xe27) {
        assert(!lframes && !lq && early_progress==1);
        assert(a==C790_CSI+(early_static==0?0x34u:early_static==1?0x30u:0x3cu));
        ++early_static;
        if(early_case==8 && early_static==3) hw.status|=0x10u;
    } else assert(!hw.ctrl || (lp && lframes && lframes==lq+1 && !(hw.status&C790_FE_ACK)));
    switch(a-C790_CSI) {
    case 0x40:hw.size=v;break;
    case 0x34:hw.length=v;break;
    case 0x30:hw.stride=v;break;
    case 0x3c:assert(v==1);hw.hi=v;break;
    default:assert(0);
    }
}
static int live_bread(uint16_t a,unsigned bytes,uint32_t *v)
{
    switch(a) {
    case 0x857f:*v=lmut;return 1;
    case 4:*v=lconf;return 1;
    case 0x238:*v=lt;return 1;
    case 0x8582:*v=(lm==2 || lm==25 || lm==30)?800:720;return 1;
    case 0x8588:*v=(lm==2 || lm==25 || lm==30)?601:577;return 1;
    default:return bread(a,bytes,v);
    }
}
static int live_bwrite(uint16_t a,unsigned bytes,uint32_t v)
{
    (void)bytes;
    switch(a) {
    case 0x857f:lmut=v;return 1;
    case 4:lconf=v;if(v==0xe27){assert(la && !ls);++lf;}return 1;
    case 0x238:lt=v;return 1;
    default:assert(0);return 0;
    }
}
static void live_delay(unsigned d)
{
    (void)d;
    if(stream_case && hw.ctrl==C790_CH_ACTIVE && lconf==0xe27) {
        if(hw.status&C790_FE_ACK || lframes==stream_target) return;
        const unsigned addr=(lframes&1u)?0x03b28000u:0x03b10000u;
        if(!stream_phase) {
            if(stream_case==4 && lframes==stream_fault_frame) return;
            stream_phase=1;
            hw.status=1u;
            hw.lo=stream_case==6 && lframes==stream_fault_frame?0x03b50000u:addr+1u;
            hw.hi=1;
            return;
        }
        if(stream_phase!=1 || (lq!=lframes+1 && lframes!=stream_target-1u) ||
           (stream_case==7 && lframes==stream_fault_frame)) return;
        unsigned lines=lframes?(lm==30?601u:577u):273u;
        hw.status|=0x110u; /* FS is independently W1C */
        if(stream_case==12 && lframes==stream_fault_frame) hw.status|=C790_ERRORS;
        hw.debug=((hw.debug+0x10000u)&0xffff0000u)|
            ((hw.debug+lines-(stream_case==15 && lframes==37))&0xffffu);
        if(stream_case==13 && lframes==stream_fault_frame) hw.debug+=0x10000u;
        hw.lo=addr+lines*hw.stride-1u;
        if(stream_case==8 && lframes==stream_fault_frame) ++hw.lo;
        ++lframes;stream_phase=2;
        if(stream_case==16 && lframes==37) stream_next_line();
        return;
    }
    if(early_case && hw.ctrl==C790_CH_ACTIVE && lconf==0xe27) {
        if(hw.status&C790_FE_ACK) return;
        if(!early_progress) {
            ++early_progress;
            if(early_case==2) return; /* no FS */
            hw.status=1u;
            if(early_case==3) hw.status|=0x10u;
            if(early_case==11) hw.status|=C790_ERRORS;
            hw.lo=early_case==4?0x03b50000u:0x03b10001u;
            hw.hi=1;
            return;
        }
        if(!lq || lframes==2 || (lframes==1 && early_case==6)) return;
        unsigned lines=lframes?577u:273u;
        hw.status=0x111u;
        hw.debug=((hw.debug+0x10000u)&0xffff0000u)|((hw.debug+lines)&0xffffu);
        hw.lo=(lframes?0x03b28000u:0x03b10000u)+lines*hw.stride-1u;
        if(!lframes && early_case==5) ++hw.lo;
        if(lframes && early_case==7) ++hw.lo;
        ++lframes;
        return;
    }
    if(hw.ctrl==C790_CH_ACTIVE && lconf==0xe27 &&
       !(hw.status&C790_FE_ACK) && lm!=5 &&
       (!lp || !lframes || (lq && lframes==lq && lm!=13)) &&
       !(lm==20 && lframes==4) && !(lm==31 && lframes==95)) {
        unsigned lines=lq?(lm==12?570:(lm==25 || lm==30)?601:577):(lm==2?601:273);
        if((lm==19 && lframes==4) || (lm==38 && lframes==95)) --lines;
        ++lframes;
        hw.status=C790_FE_ACK;
        if((lm==21 && lframes==5) || (lm==32 && lframes==96)) hw.status|=C790_ERRORS;
        /* Independent wrapping frame and line counters, no carry. */
        hw.debug=((hw.debug+0x10000u)&0xffff0000u)|((hw.debug+lines)&0xffffu);
        if((lm==22 && lframes==5) || (lm==33 && lframes==96)) hw.debug+=0x10000u;
        hw.lo=(lq&1?0x03b28000u:0x03b10000u)+lines*hw.stride-1u+
            (lm==6 || (lq && lm==15) || (lm==27 && lframes==5) || (lm==34 && lframes==96));
        hw.hi=1;
    }
}
static int live_mapping(void){++compact_maps;return !(stream_case==10 && lframes==95 && !ls) && !(early_case==10 && early_progress && !ls) && !pipe_mapping_fail && (lm!=9 || !writes) && (lm!=16 || !lq) && (lm!=24 || lq<4) && (lm!=35 || lq<95);}
static int live_prepare(void){++memcalls;return lm!=7;}
static unsigned copy_calls,copy_case;
static int live_copy(void *context)
{
    assert(context==&copy_calls && !copy_calls && !ls && lframes==7 && lq==7);
    assert(hw.ctrl==C790_CH_ACTIVE && hw.lo==0x03b28000u &&
           !(hw.status&C790_FE_ACK));
    ++copy_calls;
    if(copy_case==1) return 0;
    if(copy_case==2) hw.lo=0x03b10000u;
    if(copy_case==3) live_delay(1); /* frame finishes during CPU copy */
    if(copy_case==4) hw.status|=C790_ERRORS;
    return 1;
}
static unsigned drain_case,drain_calls;
static int live_drain(void *context,unsigned frame,unsigned slot)
{
    assert(context==&drain_calls && frame==drain_calls+2 &&
           lframes==frame && lq==frame-1 && slot==((frame-1)&1u));
    assert(hw.ctrl==C790_CH_ACTIVE && !ls && (hw.status&C790_FE_ACK));
    assert(hw.lo==(slot?0x03b28000u:0x03b10000u)+(hw.size>>16)*hw.stride-1u);
    ++drain_calls;
    if(frame==96 && drain_case==8) return 0;
    /* Discards from the still-running source can change without a
     * new descriptor; completion identity must not change. */
    hw.discard[1]++;
    if(frame==4) {
        if(drain_case==1) return 0;
        if(drain_case==2) ++hw.lo;
        if(drain_case==3) ++hw.debug;
        if(drain_case==4) hw.status&=~C790_FE_ACK;
        if(drain_case==5) hw.status|=C790_ERRORS;
        if(drain_case==6) ++hw.stride;
    }
    return 1;
}
static unsigned stream_copy_case,stream_copy_calls;
static int live_stream_copy(void *context,unsigned frame,unsigned slot)
{
    assert(context==&stream_copy_calls && frame==stream_copy_calls+2 &&
           lframes==frame && slot==((frame-1u)&1u));
    assert(hw.ctrl==C790_CH_ACTIVE && !ls);
    if(frame==stream_target) {
        assert(lq==stream_target-1u && stream_phase==2 && (hw.status&C790_FE_ACK));
    } else {
        const unsigned active=slot?0x03b10000u:0x03b28000u;
        assert(lq==frame && stream_phase==1 && (hw.status&1u) &&
               !(hw.status&(0x10u|C790_FE_ACK)) &&
               hw.lo>active && hw.lo<active+(hw.size>>16)*hw.stride-1u);
    }
    ++stream_copy_calls;
    if(frame==stream_fault_frame) {
        if(stream_copy_case==3) return 0;
        if(stream_copy_case==4) hw.status|=0x110u; /* current EOF during copy */
        if(stream_copy_case==5) hw.lo=0x03b50000u;
        if(stream_copy_case==6) --hw.lo;
        if(stream_copy_case==7) ++hw.stride;
        if(stream_copy_case==8) pipe_mapping_fail=1;
        if(stream_copy_case==9) hw.status&=~1u;
        if(stream_copy_case==10) hw.status|=C790_ERRORS;
    }
    if(frame==stream_target && stream_copy_case==11) return 0;
    return 1;
}
static unsigned stream_rgb_case,stream_rgb_calls;
static int live_stream_rgb(void *context,unsigned frame,unsigned slot)
{
    assert(context==&stream_copy_calls && frame==stream_rgb_calls+2 &&
           stream_copy_calls==stream_rgb_calls+1 && slot==((frame-1u)&1u));
    assert(hw.ctrl==C790_CH_ACTIVE && !ls && lframes==frame);
    if(frame==stream_target) assert(lq==stream_target-1u && stream_phase==2 && (hw.status&C790_FE_ACK));
    else {
        assert(lq==(frame==stream_target-1u?stream_target-1u:frame+1) && stream_phase==1 &&
               !(hw.status&C790_FE_ACK));
        if(frame<stream_target-1u) assert(!(hw.status&1u));
    }
    ++stream_rgb_calls;
    if(stream_rgb_case==2 && frame<stream_target) live_delay(1);
    if(frame==stream_fault_frame) {
        if(stream_rgb_case==3) return 0;
        if(stream_rgb_case==4) hw.lo=0x03b50000u;
        if(stream_rgb_case==5) hw.status|=C790_ERRORS;
        if(stream_rgb_case==6) pipe_mapping_fail=1;
        if(stream_rgb_case==7) --hw.debug;
    }
    return !(frame==stream_target && stream_rgb_case==8);
}
static unsigned draw_case,draw_calls;
static int live_draw(void *context,unsigned frame,unsigned slot)
{
    assert(context==&drain_calls && frame==draw_calls+2 &&
           lframes==frame && lq==frame-1 && drain_calls==draw_calls+1 &&
           slot==((frame-1)&1u));
    assert(hw.ctrl==C790_CH_ACTIVE && !ls && (hw.status&C790_FE_ACK));
    assert(hw.lo==(slot?0x03b28000u:0x03b10000u)+(hw.size>>16)*hw.stride-1u);
    ++draw_calls;
    hw.discard[1]++;
    if(frame==4) {
        if(draw_case==1) return 0;
        if(draw_case==2) ++hw.lo;
        if(draw_case==3) hw.status&=~C790_FE_ACK;
        if(draw_case==4) ++hw.debug;
    }
    if((frame==8 && draw_case==6) || (frame==96 && draw_case==8) ||
       (frame==120 && draw_case==9)) return 0;
    return 1;
}
/* CPU-only draw while the next slot is queued. Simulate completion
 * during rendering, during the subsequent wait, and before drawing. */
static int pipe_draw(void *context,unsigned frame,unsigned slot)
{
    assert(context==&drain_calls && frame==draw_calls+2 &&
           drain_calls==draw_calls+1 && slot==((frame-1)&1u));
    assert(hw.ctrl==C790_CH_ACTIVE && !ls);
    ++draw_calls;
    if(frame==120) {
        assert(lq==119 && lframes==120 && (hw.status&C790_FE_ACK));
        return pipe_case!=8;
    }
    assert(lq==frame);
    if(pipe_case==3) assert(lframes==frame+1 && (hw.status&C790_FE_ACK));
    else assert(lframes==frame && !(hw.status&C790_FE_ACK));
    if(pipe_case==2) live_delay(1);
    if(frame==96) {
        if(pipe_case==4) return 0;
        if(pipe_case==5) hw.status|=C790_ERRORS;
        if(pipe_case==6) hw.lo=0xdeadbeefu;
        if(pipe_case==7) pipe_mapping_fail=1;
        if(pipe_case==9) ++hw.stride;
    }
    return 1;
}
static unsigned micro_case,micro_starts,micro_sleeps,micro_finishes;
static int micro_step(void *context,unsigned poll)
{
    assert(context==&micro_case);
    if(poll==1) {++micro_starts;return 1;}
    ++micro_sleeps;
    if(micro_case==1 && lframes==95) return 0; /* timer failure */
    live_delay(1);
    return 1;
}
static int micro_finish(void *context)
{
    assert(context==&micro_case && (hw.status&C790_FE_ACK));
    ++micro_finishes;
    if(stream_case==15 && lframes==37) stream_next_line();
    return micro_case!=3 || lframes!=96;
}
static unsigned quick_queues,quick_fail,edge_seen;
static int edge_observed(void *context)
{
    assert(context==&micro_case && (hw.status&C790_FE_ACK));
    assert(++edge_seen==lframes && micro_finishes+1==edge_seen);
    return 1;
}
static int quick_queued(void *context)
{
    assert(context==&micro_case && !(hw.status&C790_FE_ACK));
    assert(++quick_queues==lq && micro_finishes==lq);
    return !quick_fail || lq!=95;
}
static unsigned phase_calls,phase_fail;
static int phase_sample(void *context,const struct c790_rt_latch *last,
    uint64_t addr,unsigned height,unsigned stride,uint32_t debug,uint64_t pointer)
{
    assert(context==&micro_case && lq && lq==lframes && !(hw.status&C790_FE_ACK));
    assert(last->debug==hw.debug && debug==hw.debug && height==577 && stride==2160);
    assert(pointer==((uint64_t)hw.hi<<32|hw.lo));
    assert(addr==(0x100000000ULL+(lq&1?0x03b28000u:0x03b10000u)));
    ++phase_calls;
    return !phase_fail || lq!=95;
}
static unsigned hand_case,hand_starts,hand_sleeps,hand_finishes;
static unsigned hand_addr(void) {return lq&1?0x03b28000u:0x03b10000u;}
static int hand_step(void *context,unsigned poll)
{
    assert(context==&hand_case);
    if(poll==1) {++hand_starts;return 1;}
    ++hand_sleeps;
    if(lframes==96) {
        if(hand_case==3) return 1; /* retained forever */
        if(hand_case==4) {hw.lo=0xdeadbeefu;return 1;}
        if(hand_case==5) {pipe_mapping_fail=1;return 1;}
        if(hand_case==10) return 0;
    }
    if(hand_case==1 || (hand_case==8 && lframes==96)) {
        live_delay(1);
        if(hand_case==8) ++hw.debug;
    } else hw.lo=hand_addr();
    return 1;
}
static int hand_finish(void *context)
{
    assert(context==&hand_case);
    ++hand_finishes;return 1;
}
static int hand_copy(void *context,unsigned frame,unsigned slot)
{
    if(frame==120) {
        if(hand_case==11) {++drain_calls;return 0;}
        return live_drain(context,frame,slot);
    }
    assert(context==&drain_calls && frame==drain_calls+2 &&
           lq==frame && slot==((frame-1u)&1u));
    assert(hw.ctrl==C790_CH_ACTIVE && !ls);
    assert(hw.lo>=hand_addr() &&
           hw.lo<=hand_addr()+(hw.size>>16)*hw.stride-1u);
    assert(lframes==frame || (lframes==frame+1 && (hw.status&C790_FE_ACK)));
    ++drain_calls;
    if(hand_case==2) live_delay(1);
    if(frame==96) {
        if(hand_case==6) return 0;
        if(hand_case==7) hw.lo=slot?0x03b28000u:0x03b10000u;
    }
    return 1;
}
static int hand_draw(void *context,unsigned frame,unsigned slot)
{
    assert(context==&drain_calls && frame==draw_calls+2 &&
           drain_calls==draw_calls+1 && slot==((frame-1u)&1u));
    assert(hw.ctrl==C790_CH_ACTIVE && !ls);
    ++draw_calls;
    if(frame==120) assert(lq==119 && lframes==120 && (hw.status&C790_FE_ACK));
    else assert(lq==frame && (lframes==frame ||
                (lframes==frame+1 && (hw.status&C790_FE_ACK))));
    return 1;
}
/* Compose the actual restart-pair state machine with the read-only
 * HVS observer (not a simulated success callback). All existing CSI
 * mock assertions still constrain descriptor writes and shutdown. */
static struct c790_present_watch live_watch;
static struct c790_present_state watch_state;
static unsigned watch_case;
static uint32_t live_hvs(uint32_t addr)
{
    if(addr==C790_HVS_BASE) return C790_PRESENT_VERSION;
    if(addr==C790_PRESENT_CTRL) return (1919u<<16)|1079u;
    if(addr==C790_PRESENT_HEAD)
        return watch_case==3 && lframes?C790_HVS_RTG_HEAD:C790_HVS_BLANK_HEAD;
    if(addr==C790_PRESENT_STATUS) return watch_case==4?0:(lframes&63u)<<16;
    assert(addr>=C790_PRESENT_BLANK && addr<C790_PRESENT_BLANK+36u && !(addr&3u));
    return watch_state.plane[(addr-C790_PRESENT_BLANK)/4u];
}
static int live_front(void *context)
{
    assert(context==&live_watch);
    return watch_case!=1 && !(watch_case==2 && lframes);
}
static int live_overlap_mapping(void)
{
    return live_mapping() && c790_present_watch_sample(&live_watch,
        hw.ctrl==C790_CH_ACTIVE,hw.debug);
}
static void test_live_overlap(const struct c790_frame_report *f,
    const struct c790_restart_evidence *e,const struct c790_rt_latch *l)
{
    const struct c790_phy_ops p={live_rd,live_wr,live_bread,live_bwrite,live_delay};
    const struct c790_rt_ops o={&p,live_overlap_mapping,live_prepare};
    const struct c790_present_io io={live_hvs,0,0,0};
    const struct c790_rt_report g={.width=720,.height=577};
    const struct c790_present_state plane={
        .plane={C790_PRESENT_CTL,0,0xfff0,((577u-1)<<16)|719u,0,0,
                C790_PRESENT_ADDR,C790_OVERLAP_PITCH,C790_PRESENT_END},.published=1};
    for(watch_case=0;watch_case<5;++watch_case) {
        hw=*l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;lmut=0xd0;lconf=0xe24;
        mode=0;lp=1;lm=10;watch_state=plane;
        live_watch=(struct c790_present_watch){.io=&io,.state=&watch_state,
            .front=live_front,.context=&live_watch};
        const struct c790_live_report r=c790_live_run_mode(&o,f,e,l,&g,1);
        assert(!hw.ctrl && !lt && lmut==0xd0 && lconf==0xe24);
        if(watch_case==0 || watch_case==4) {
            assert(!r.result && r.frames==2 && r.stopped && r.muted && ls==1 &&
                   r.second_lines==577 && lq==1 && lframes==2);
            assert(c790_present_watch_proven(&live_watch)==(watch_case==0));
        } else if(watch_case==1) {
            assert(r.result && !writes && !la && !memcalls && live_watch.failed);
        } else {
            assert(r.result && la && ls && r.stopped && r.muted && live_watch.failed &&
                   lframes==1 && !lq);
        }
    }
    lp=lm=lq=lframes=0;watch_case=0;
    puts("CM5-U17E: actual restart pair with HVS observer, pre-arm refusal, in-flight front/head loss stop and mute, stalled HVS evidence rejection passed");
}

static void test_live(const struct c790_frame_report *f,
                      const struct c790_restart_evidence *e,
                      struct c790_rt_latch l)
{
    const struct c790_phy_ops p={live_rd,live_wr,live_bread,live_bwrite,live_delay};
    const struct c790_rt_ops o={&p,live_mapping,live_prepare};
    l.discard[1]=0x240d11d2;l.discard[2]=0x36000186;
    test_live_overlap(f,e,&l);
    assert(c790_live_range(f,((uint64_t)e->hi<<32)|e->lo,f->length));
    assert(!c790_live_range(f,0,f->length));
    assert(!c790_live_range(f,UINT64_MAX,f->length));
    assert(!c790_live_range(f,(0x1000000000ULL+f->base+C790_DMA_SIZE-16)>>4,f->length));
    mode=0;
    for(lm=0;lm<=9;++lm) {
        struct c790_rt_report g={.width=lm==2?800:720,.height=lm==2?601:577};
        hw=l;writes=memcalls=la=ls=lf=lt=0;lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run(&o,f,e,&l,&g);
        if(lm<=2) {
            assert(!r.result && r.prepared && r.arm_attempt && r.stopped && r.muted);
            assert(r.kind==(lm?2:1) && r.armed_kind==r.kind);
            assert(r.lines==(lm==2?601:273) && lf==1);
        } else {
            assert(r.result);
            if(lm==3 || lm==4 || lm==7 || lm==9) assert(!la && !lf);
            if(lm==5 || lm==6) assert(la && lf && r.stopped && r.muted);
            if(lm==8) assert(la && !lf && r.stopped && r.muted);
        }
        assert(!lt && lmut==0xd0 && lconf==0xe24 && !hw.ctrl);
        if(la) assert(ls==1);
    }
    lp=1;
    for(lm=10;lm<=16;++lm) {
        const struct c790_rt_report g={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode(&o,f,e,&l,&g,1);
        assert(r.stopped && r.muted && la==1 && ls==1 && lf==1 && lq==1);
        if(lm<=11) {
            assert(!r.result && r.lines==273 && r.second_lines==577 && lframes==2);
            assert(r.second_kind==(lm==10?1:2));
        } else assert(r.result);
        assert(!hw.ctrl && !lt && lmut==0xd0 && lconf==0xe24 && lframes<=2);
    }
    for(lm=17;lm<=27;++lm) {
        const struct c790_rt_report g={.width=lm==25?800:720,.height=lm==25?601:577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode(&o,f,e,&l,&g,2);
        assert(r.stopped && r.muted && la==1 && ls==1 && lf==1);
        assert(!hw.ctrl && !lt && lmut==0xd0 && lconf==0xe24 && lframes<=8);
        if(lm==17 || lm==18 || lm==25) {
            assert(!r.result && r.frames==8 && r.queued==7 && lframes==8 && lq==7);
            assert(r.lines==273 && r.second_lines==g.height);
            for(unsigned i=0;i<7;++i) {
                const struct c790_live_step *v=&r.run[i];
                assert(v->slot==((i+1)&1u) && v->lines==g.height);
                assert(v->kind==(lm==17?1:2));
                assert(v->complete.lo==(v->slot?0x03b28000u:0x03b10000u)+
                    g.height*hw.stride-1u);
            }
        } else {
            assert(r.result && r.frames<8 && r.queued<7);
            assert(r.frames==(lm==26?3:4));
        }
    }
    for(lm=28;lm<=38;++lm) {
        const struct c790_rt_report g={.width=lm==30?800:720,.height=lm==30?601:577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode(&o,f,e,&l,&g,3);
        assert(r.stopped && r.muted && la==1 && ls==1 && lf==1);
        assert(!hw.ctrl && !lt && lmut==0xd0 && lconf==0xe24 && lframes<=120);
        if(lm<=30) {
            assert(!r.result && r.frames==120 && r.queued==119 && lframes==120 && lq==119);
            assert(r.slot_frames[0]==60 && r.slot_frames[1]==60 && r.line_wraps==1);
            assert(r.poll_max==2 && r.poll_sum==240);
            assert(r.exact==(lm==28?119:0) && r.retained==(lm==28?0:119));
            for(unsigned i=112;i<119;++i) {
                const struct c790_live_step *v=&r.run[i%C790_LIVE_TRACE];
                assert(v->index==i+2 && v->slot==((i+1)&1u) && v->lines==g.height);
            }
            assert(((r.final.debug>>16)-(e->debug>>16))==120);
            assert(((r.final.debug-e->debug)&0xffffu)==((273+119*g.height)&0xffffu));
        } else {
            assert(r.result && r.frames==95 && lframes<=96);
            assert(r.queued==(lm==36?94:95));
            /* Failed pre-queue gate must not overwrite the oldest evidence. */
            for(unsigned i=r.queued-C790_LIVE_TRACE;i<r.queued;++i)
                assert(r.run[i%C790_LIVE_TRACE].index==i+2);
        }
    }
    for(copy_case=0;copy_case<=5;++copy_case) {
        const struct c790_rt_report g={.width=720,.height=577};
        lm=copy_case==5?18:17; /* retained pointer never authorizes a copy */
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=copy_calls=0;
        lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode_copy(&o,f,e,&l,&g,2,
            live_copy,&copy_calls);
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        assert(copy_calls==(copy_case!=5));
        assert(r.copy_attempted==copy_calls && r.copy_samples);
        if(copy_case==0 || copy_case==3 || copy_case==5) {
            assert(!r.result && r.frames==8);
            assert(r.copy_ok==(copy_case!=5));
            if(copy_case==3) assert(r.copy_after.status&C790_FE_ACK);
        } else assert(r.result==C790_LIVE_COPY && !r.copy_ok && r.frames==7);
    }
    puts("CM5-U13B: final-queue ownership gate, retained-pointer refusal, in-flight copy, ACK during copy, callback failure and pointer/error containment passed");
    for(drain_case=0;drain_case<=7;++drain_case) {
        const struct c790_rt_report g={.width=720,.height=577};
        lm=drain_case==7?17:18;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=0;
        lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode_consume(&o,f,e,&l,&g,2,
            0,live_drain,&drain_calls);
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(drain_case==0 || drain_case==7) {
            assert(!r.result && r.frames==8 && r.queued==7);
            assert(r.drained==7 && r.drain_attempts==7 && drain_calls==7);
            assert(r.drain_slots[0]==3 && r.drain_slots[1]==4);
        } else {
            assert(r.result==C790_LIVE_DRAIN && r.frames==4 && r.queued==3);
            assert(r.drained==2 && r.drain_attempts==3 && drain_calls==3);
        }
    }
    puts("CM5-U13C: seven completed-slot consumers, exact/retained queues, discard drift and callback/pointer/debug/ACK/error/stride fault containment passed");
    for(draw_case=0;draw_case<=7;++draw_case) {
        const struct c790_rt_report g={.width=720,.height=577};
        lm=draw_case==7?17:18;
        drain_case=draw_case==5?2:0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode_draw(&o,f,e,&l,&g,2,
            0,live_drain,live_draw,&drain_calls);
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(draw_case==0 || draw_case==7) {
            assert(!r.result && r.frames==8 && r.queued==7);
            assert(r.drained==7 && r.drawn==7 && r.draw_attempts==7 && draw_calls==7);
        } else if(draw_case==5) {
            assert(r.result==C790_LIVE_DRAIN && r.frames==4 && r.queued==3);
            assert(r.drained==2 && r.drawn==2 && draw_calls==2);
        } else if(draw_case==6) {
            assert(r.result==C790_LIVE_DRAW && r.frames==8 && r.queued==7);
            assert(r.drained==7 && r.drawn==6 && draw_calls==7);
        } else {
            assert(r.result==C790_LIVE_DRAW && r.frames==4 && r.queued==3);
            assert(r.drained==3 && r.drawn==2 && draw_calls==3);
        }
    }
    puts("CM5-U13D: seven ordered copy/draw updates, retained/exact queues, copy and draw failure, final-frame failure and no premature requeue passed");
    for(unsigned scenario=0;scenario<6;++scenario) {
        lm=scenario==0?28:scenario==2?30:29;
        const struct c790_rt_report g={.width=lm==30?800:720,.height=lm==30?601:577};
        drain_case=scenario==3?8:0;
        draw_case=scenario==4?8:scenario==5?9:0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode_draw(&o,f,e,&l,&g,3,
            0,live_drain,live_draw,&drain_calls);
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(scenario<3) {
            assert(!r.result && r.frames==120 && r.queued==119);
            assert(r.slot_frames[0]==60 && r.slot_frames[1]==60 && r.line_wraps==1);
            assert(r.exact==(lm==28?119:0) && r.retained==(lm==28?0:119));
            assert(r.drained==119 && r.drawn==119 && r.draw_attempts==119);
            assert(r.drain_slots[0]==59 && r.drain_slots[1]==60);
            assert(drain_calls==119 && draw_calls==119);
        } else if(scenario==3) {
            assert(r.result==C790_LIVE_DRAIN && r.frames==96 && r.queued==95);
            assert(r.drained==94 && r.drawn==94 && drain_calls==95 && draw_calls==94);
        } else if(scenario==4) {
            assert(r.result==C790_LIVE_DRAW && r.frames==96 && r.queued==95);
            assert(r.drained==95 && r.drawn==94 && draw_calls==95);
        } else {
            assert(r.result==C790_LIVE_DRAW && r.frames==120 && r.queued==119);
            assert(r.drained==119 && r.drawn==118 && draw_calls==119);
        }
        assert(lq==r.queued);
    }
    puts("CM5-U13E: 120 captures, 119 ordered draws, both geometries, retained/exact, late copy/draw failure and final-frame containment passed");
    for(pipe_case=1;pipe_case<=9;++pipe_case) {
        lm=pipe_case==1?28:29;
        const struct c790_rt_report g={.width=720,.height=577};
        drain_case=0;pipe_mapping_fail=0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        struct c790_live_report r=c790_live_run_mode_draw(&o,f,e,&l,&g,4,
            0,live_drain,pipe_draw,&drain_calls);
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(pipe_case<=3) {
            assert(!r.result && r.frames==120 && r.queued==119);
            assert(r.drawn==119 && r.drained==119 && r.overlap_done==118);
            assert(r.overlap_pending==(pipe_case==3?0:118));
            assert(r.overlap_ack_during==(pipe_case==2?118:0));
            assert(r.drain_slots[0]==59 && r.drain_slots[1]==60);
        } else if(pipe_case==8) {
            assert(r.result==C790_LIVE_DRAW && r.frames==120 && r.queued==119);
            assert(r.overlap_done==118 && r.drawn==118 && r.drained==119);
        } else {
            assert(r.result==(pipe_case==7?C790_LIVE_STOP:C790_LIVE_DRAW));
            assert(r.frames==96 && r.queued==96 && r.drained==95 &&
                   r.drawn==94 && r.overlap_attempts==95 && r.overlap_done==94);
        }
        assert(lq==r.queued);
    }
    pipe_case=pipe_mapping_fail=0;
    puts("CM5-U13F: pending/early/during ACK drawing, 118 overlapped callbacks, late failure, pointer/error/mapping/stride containment and final draw passed");
    for(micro_case=0;micro_case<=3;++micro_case) {
        lm=micro_case==2?31:29;
        pipe_case=1;drain_case=0;pipe_mapping_fail=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=0;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,0,0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,4,
            0,live_drain,pipe_draw,&drain_calls,&policy);
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(!micro_case) {
            assert(!r.result && r.frames==120 && r.drawn==119 && r.drained==119);
            assert(micro_starts==120 && micro_finishes==120 && micro_sleeps==120);
        } else {
            assert(r.result==C790_LIVE_SECOND_ACK && r.frames==95 && r.queued==95);
            assert(micro_starts==96 && micro_finishes==(micro_case==3?96:95));
            assert(micro_sleeps==(micro_case==2?95+C790_LIVE_POLL_LIMIT-1u:96));
        }
    }
    pipe_case=pipe_mapping_fail=0;
    puts("CM5-U13I: short completion polling, 120 ACKs, timer failure, independent iteration cap, and rejected late ACK cleanup passed");
    for(hand_case=0;hand_case<=12;++hand_case) {
        lm=hand_case==9?28:hand_case==12?30:29;
        pipe_case=drain_case=pipe_mapping_fail=micro_case=0;
        const struct c790_rt_report geometry={.width=hand_case==12?800:720,
                                              .height=hand_case==12?601:577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=hand_starts=hand_sleeps=hand_finishes=0;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,0,0,0,0,0};
        const struct c790_live_poller hand={hand_step,hand_finish,&hand_case,0,0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_handoff(&o,f,e,&l,&geometry,4,
            0,hand_copy,hand_draw,&drain_calls,&policy,&hand);
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(hand_case<=2 || hand_case==9 || hand_case==12) {
            assert(!r.result && r.frames==120 && r.drawn==119 && r.drained==119);
            assert(r.handoff_done==118 && hand_starts==118 && hand_finishes==118 &&
                   micro_starts==120 && micro_finishes==120);
            assert(r.handoff_completed==(hand_case==1?118:0));
            assert(r.handoff_pending==(hand_case==1?0:118));
            assert(r.handoff_ack_during==(hand_case==2?118:0));
            assert(hand_sleeps==(hand_case==9?0:118));
        } else if(hand_case==11) {
            assert(r.result==C790_LIVE_DRAIN && r.frames==120 &&
                   r.handoff_done==118 && r.drawn==118 && r.drained==118);
        } else {
            assert(r.result==(hand_case==5?C790_LIVE_STOP:C790_LIVE_HANDOFF));
            assert(r.frames==96 && r.queued==96 && r.handoff_attempts==95 &&
                   r.handoff_done==94 && r.drawn==94 && r.drained==94);
            assert(drain_calls==((hand_case==6 || hand_case==7)?95:94));
            if(hand_case==3) assert(hand_sleeps==94+C790_LIVE_POLL_LIMIT-1u);
        }
    }
    puts("CM5-U13J: early queue, retained/exact pointer, ACK before/during copy, no-proof timeout, timer/mapping/address/counter/copy failure and final drain passed");
    for(unsigned scenario=0;scenario<4;++scenario) {
        lm=scenario==1?31:29;
        pipe_case=1;drain_case=pipe_mapping_fail=micro_case=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=0;
        quick_fail=scenario==2;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            scenario==3?801u:C790_LIVE_QUICK_LIMIT,quick_queued,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,4,
            0,live_drain,pipe_draw,&drain_calls,&policy);
        if(scenario==3) {
            assert(r.result==C790_LIVE_GATE && !writes && !quick_queues);
            continue;
        }
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(!scenario) {
            assert(!r.result && quick_queues==119 && micro_finishes==120);
        } else if(scenario==1) {
            assert(r.result==C790_LIVE_SECOND_ACK && quick_queues==95 &&
                   micro_sleeps==95+C790_LIVE_QUICK_LIMIT-1u);
        } else assert(r.result==C790_LIVE_QUEUE && quick_queues==95 &&
                      r.frames==95 && r.queued==95);
    }
    puts("CM5-U13K: rearm observation order, 119 requeues, 800-burst cap, invalid policy and callback failure cleanup passed");
    for(unsigned scenario=0;scenario<3;++scenario) {
        lm=scenario==1?31:29;
        pipe_case=1;drain_case=pipe_mapping_fail=micro_case=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=quick_fail=0;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            scenario==2?C790_LIVE_SPIN_LIMIT+1u:C790_LIVE_SPIN_LIMIT,quick_queued,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,4,
            0,live_drain,pipe_draw,&drain_calls,&policy);
        if(scenario==2) {
            assert(r.result==C790_LIVE_GATE && !writes && !quick_queues);
            continue;
        }
        assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
        if(!scenario) {
            assert(!r.result && quick_queues==119 && micro_finishes==120);
        } else {
            assert(r.result==C790_LIVE_SECOND_ACK && quick_queues==95 &&
                   micro_sleeps==95+C790_LIVE_SPIN_LIMIT-1u);
        }
    }
    puts("CM5-U13L: rapid polling cap, 119 requeues, missing ACK and invalid cap cleanup passed");
    for(unsigned scenario=0;scenario<7;++scenario) {
        lm=scenario==1?31:scenario==2?35:29;
        pipe_case=drain_case=pipe_mapping_fail=micro_case=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=quick_fail=0;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            C790_LIVE_SPIN_LIMIT,quick_queued,0,0,0};
        struct c790_live_report r=c790_live_run_mode_handoff(&o,f,e,&l,&geometry,5,
            0,scenario==4?live_drain:0,scenario==5?pipe_draw:0,&drain_calls,
            scenario==3?0:&policy,scenario==6?&policy:0);
        assert(!drain_calls && !draw_calls && !r.drained && !r.drawn && !r.handoff_attempts);
        if(scenario>=3) {
            assert(r.result==C790_LIVE_GATE && !writes && !memcalls);
        } else {
            assert(r.stopped && r.muted && ls==1 && !hw.ctrl);
            if(!scenario) assert(!r.result && r.frames==120 && quick_queues==119 &&
                r.slot_frames[0]==60 && r.slot_frames[1]==60 && micro_finishes==120);
            else if(scenario==1) assert(r.result==C790_LIVE_SECOND_ACK && r.frames==95);
            else assert(r.result==C790_LIVE_STOP && r.frames==95);
        }
    }
    puts("CM5-U13M: capture-only cadence, 120 ACKs, no consumers, invalid callback and missing ACK/mapping cleanup passed");
    unsigned old_writes=0;
    for(unsigned scenario=0;scenario<3;++scenario) {
        lm=29;pipe_case=drain_case=pipe_mapping_fail=micro_case=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=quick_fail=edge_seen=0;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            C790_LIVE_SPIN_LIMIT,quick_queued,scenario==2?0:edge_observed,scenario!=0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,5,
            0,0,0,&drain_calls,&policy);
        if(scenario==2) assert(r.result==C790_LIVE_GATE && !writes);
        else {
            assert(!r.result && r.stopped && r.muted && r.frames==120 && edge_seen==120);
            assert(quick_queues==119 && micro_finishes==120);
            if(!scenario) old_writes=writes;
            else assert(old_writes-writes==3u*119u);
        }
    }
    puts("CM5-U13N: pre-validation ACK observation, low-only requeue and exact write count passed");
    for(unsigned scenario=0;scenario<3;++scenario) {
        lm=29;pipe_case=drain_case=pipe_mapping_fail=micro_case=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=quick_fail=edge_seen=phase_calls=0;
        phase_fail=scenario==1;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            C790_LIVE_SPIN_LIMIT,quick_queued,edge_observed,scenario!=2,phase_sample};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,5,
            0,0,0,&drain_calls,&policy);
        if(scenario==2) assert(r.result==C790_LIVE_GATE && !writes && !phase_calls);
        else {
            assert(r.stopped && r.muted && !hw.ctrl);
            if(!scenario) assert(!r.result && r.frames==120 && phase_calls==119 &&
                old_writes-writes==3u*119u);
            else assert(r.result==C790_LIVE_SECOND_ACK && r.frames==95 && phase_calls==95);
        }
    }
    puts("CM5-U13O: passive queued-frame sampling, unchanged write count, callback failure and invalid policy passed");
    unsigned reference_maps=0,reference_reads=0,reference_writes=0;
    for(unsigned scenario=0;scenario<7;++scenario) {
        lm=29;pipe_case=drain_case=pipe_mapping_fail=micro_case=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=drain_calls=draw_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=quick_fail=edge_seen=0;
        compact_maps=compact_reads=0;
        compact_fault=scenario>=2 && scenario<=4?scenario-1:0;
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            C790_LIVE_SPIN_LIMIT,quick_queued,edge_observed,
            scenario==0?1u:scenario==6?3u:2u,scenario==5?phase_sample:0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,5,
            0,0,0,&drain_calls,&policy);
        if(scenario>=5) assert(r.result==C790_LIVE_GATE && !writes && !memcalls);
        else {
            assert(r.stopped && r.muted && !hw.ctrl);
            if(scenario<=1) {
                assert(!r.result && r.frames==120 && quick_queues==119);
                if(!scenario) {
                    reference_maps=compact_maps;reference_reads=compact_reads;
                    reference_writes=writes;
                } else {
                    assert(reference_maps-compact_maps==119 &&
                        reference_reads>compact_reads && reference_writes==writes);
                }
            } else {
                assert(r.result==(scenario==3?C790_LIVE_STOP:C790_LIVE_QUEUE));
                assert(r.frames==95 && lq==94 && quick_queues==94);
            }
        }
        assert(!drain_calls && !draw_calls);
    }
    compact_fault=0;
    puts("CM5-U13Q: 119 redundant mapping audits removed, same DMA writes, post-clear descriptor/mapping/ACK rejection and policy isolation passed");

    for(early_case=1;early_case<=12;++early_case) {
        lm=29;pipe_case=pipe_mapping_fail=micro_case=0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=early_progress=early_static=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            10,early_case==9?quick_queued:0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,6,
            0,0,0,&drain_calls,&policy);
        if(early_case==9) assert(r.result==C790_LIVE_GATE && !writes && !memcalls);
        else {
            assert(r.stopped && r.muted && !hw.ctrl && lq<=1 && lframes<=2);
            if(early_case==1) assert(!r.result && r.frames==2 && r.queued==1 &&
                r.early_attempt && r.early_before.status==1 && micro_finishes==2 &&
                r.lines==273 && r.second_lines==577);
            else {
                assert(r.result);
                if(early_case<=4 || early_case==8 || early_case==10 || early_case==11) assert(!r.queued && !lq);
            }
        }
        assert(!drain_calls && !draw_calls && !quick_queues);
    }
    early_case=0;
    puts("CM5-U14A: early FS queue, two exact completions, no third write, missing FS, late FE, pointer faults, timeout and callback rejection passed");

    for(stream_case=1;stream_case<=14;++stream_case) {
        lm=stream_case==2?30:29;
        pipe_case=pipe_mapping_fail=micro_case=0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;
        stream_phase=stream_static=stream_clears=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=0;
        const struct c790_rt_report geometry={.width=lm==30?800:720,.height=lm==30?601:577};
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,
            10,stream_case==11?quick_queued:0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,7,
            0,0,0,&drain_calls,&policy);
        if(stream_case==11) assert(r.result==C790_LIVE_GATE && !writes && !memcalls);
        else {
            assert(r.stopped && r.muted && !hw.ctrl && lq<=119 && lframes<=120);
            if(stream_case<=2 || stream_case==14) {
                assert(!r.result && r.frames==120 && r.queued==119 && r.early_attempt==119 &&
                    r.early_clears==119 && stream_clears==119 && micro_finishes==120 &&
                    r.lines==273 && r.second_lines==geometry.height &&
                    r.slot_frames[0]==60 && r.slot_frames[1]==60 && r.line_wraps>=1 &&
                    r.run[118%C790_LIVE_TRACE].index==120);
            } else {
                assert(r.result && r.frames<=95 && lq<=96);
                if(stream_case==4 || stream_case==5 || stream_case==6 || stream_case==10)
                    assert(lq<=95);
            }
        }
        assert(!drain_calls && !draw_calls && !quick_queues);
    }
    stream_case=0;
    puts("CM5-U14B: 120 early-queued frames, both geometries, counter wrap, fresh FS, exact ACK, no final requeue and late fault cleanup passed");

    for(stream_copy_case=1;stream_copy_case<=13;++stream_copy_case) {
        stream_case=stream_copy_case==2?14:1;
        lm=stream_copy_case==2?30:29;
        pipe_case=pipe_mapping_fail=micro_case=0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;
        stream_phase=stream_static=stream_clears=stream_copy_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=0;
        const struct c790_rt_report geometry={.width=lm==30?800:720,.height=lm==30?601:577};
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,10,0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,8,
            0,stream_copy_case==12?0:live_stream_copy,stream_copy_case==13?live_draw:0,
            &stream_copy_calls,&policy);
        if(stream_copy_case>=12) assert(r.result==C790_LIVE_GATE && !writes && !memcalls);
        else {
            assert(r.stopped && r.muted && !hw.ctrl && lq<=119 && lframes<=120);
            if(stream_copy_case<=2) {
                assert(!r.result && r.frames==120 && r.queued==119 &&
                    r.early_clears==119 && r.handoff_done==118 && r.handoff_attempts==118 &&
                    r.drained==119 && r.drain_attempts==119 && stream_copy_calls==119 &&
                    r.drain_slots[0]==59 && r.drain_slots[1]==60 && !r.handoff_ack_during);
            } else if(stream_copy_case==11) {
                assert(r.result==C790_LIVE_DRAIN && r.frames==120 && lq==119 && r.drained==118);
            } else {
                assert(r.result && r.frames==95 && lq==95 && r.drained==93 &&
                    stream_copy_calls==94);
            }
        }
        assert(!draw_calls && !quick_queues);
    }
    stream_case=0;pipe_mapping_fail=0;
    puts("CM5-U14C: 118 in-flight exclusive copies plus final copy, both geometries, no reuse after late EOF, callback/mapping/pointer/stride/error and final faults passed");

    for(unsigned stream_mode=9;stream_mode<=10;++stream_mode)
    for(stream_rgb_case=1;stream_rgb_case<=10;++stream_rgb_case) {
        stream_case=1;stream_copy_case=1;lm=stream_rgb_case==2?30:29;
        pipe_case=pipe_mapping_fail=micro_case=0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;
        stream_phase=stream_static=stream_clears=stream_copy_calls=stream_rgb_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=0;
        const struct c790_rt_report geometry={.width=lm==30?800:720,.height=lm==30?601:577};
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,10,0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,stream_mode,
            0,stream_rgb_case==9?0:live_stream_copy,stream_rgb_case==10?0:live_stream_rgb,
            &stream_copy_calls,&policy);
        if(stream_rgb_case>=9) assert(r.result==C790_LIVE_GATE && !writes && !memcalls);
        else {
            assert(r.stopped && r.muted && !hw.ctrl);
            if(stream_rgb_case<=2) {
                assert(!r.result && r.frames==120 && r.queued==119 &&
                    r.early_clears==119 && r.handoff_done==118 && r.drained==119 &&
                    r.drawn==119 && r.draw_attempts==119 && stream_rgb_calls==119 &&
                    r.overlap_done==118 && r.overlap_attempts==118 &&
                    r.overlap_ack_during==(stream_rgb_case==2?118:0));
            } else if(stream_rgb_case==8) {
                assert(r.result==C790_LIVE_DRAW && r.frames==120 && r.drawn==118);
            } else {
                assert(r.result==(stream_rgb_case==6?C790_LIVE_STOP:C790_LIVE_DRAW) && r.frames==95 && lq==96 &&
                    r.drawn==93 && stream_rgb_calls==94);
            }
        }
        assert(!draw_calls && !quick_queues);
    }
    stream_case=0;pipe_mapping_fail=0;
    puts("CM5-U14E: early queued presentation mode also exercises all conversion/ACK, cancellation and stop gates");
    puts("CM5-U14D: private conversion after requeue, both geometries, ACK during conversion, final conversion and fault cleanup passed");

    stream_target=C790_LIVE_SUSTAINED_FRAMES;stream_fault_frame=1095;
    for(stream_rgb_case=1;stream_rgb_case<=10;++stream_rgb_case) {
        stream_case=1;stream_copy_case=1;lm=stream_rgb_case==2?30:29;
        pipe_case=pipe_mapping_fail=micro_case=0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;
        stream_phase=stream_static=stream_clears=stream_copy_calls=stream_rgb_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=0;
        const struct c790_rt_report geometry={.width=lm==30?800:720,.height=lm==30?601:577};
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,10,0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,11,
            0,stream_rgb_case==9?0:live_stream_copy,stream_rgb_case==10?0:live_stream_rgb,
            &stream_copy_calls,&policy);
        if(stream_rgb_case>=9) assert(r.result==C790_LIVE_GATE && !writes && !memcalls);
        else {
            assert(r.stopped && r.muted && !hw.ctrl);
            if(stream_rgb_case<=2) {
                assert(!r.result && r.frames==1200 && r.queued==1199 &&
                    r.early_clears==1199 && r.handoff_done==1198 && r.drained==1199 &&
                    r.drawn==1199 && r.draw_attempts==1199 && stream_rgb_calls==1199 &&
                    r.overlap_done==1198 && r.overlap_attempts==1198 &&
                    r.overlap_ack_during==(stream_rgb_case==2?1198:0));
                assert(r.slot_frames[0]==600 && r.slot_frames[1]==600 &&
                    r.drain_slots[0]==599 && r.drain_slots[1]==600);
                assert(r.line_wraps==((e->debug&0xffffu)+273u+1199u*geometry.height)/65536u);
                for(unsigned i=r.queued-C790_LIVE_TRACE;i<r.queued;++i)
                    assert(r.run[i%C790_LIVE_TRACE].index==i+2u &&
                        r.run[i%C790_LIVE_TRACE].lines==geometry.height);
            } else if(stream_rgb_case==8) {
                assert(r.result==C790_LIVE_DRAW && r.frames==1200 && r.drawn==1198);
            } else {
                assert(r.result==(stream_rgb_case==6?C790_LIVE_STOP:C790_LIVE_DRAW) &&
                    r.frames==1095 && lq==1096 && r.drawn==1093 && stream_rgb_calls==1094);
            }
        }
        assert(!draw_calls && !quick_queues);
    }
    /* U14F hardware: ACK still asserted, next slot already one line
     * advanced. Accept only if the exact terminal was saved BEFORE
     * that advance; never reconstruct the missed terminal. */
    for(stream_case=15;stream_case<=17;++stream_case) {
        stream_copy_case=stream_rgb_case=1;lm=29;
        pipe_case=pipe_mapping_fail=micro_case=edge_debug_reads=0;
        hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;
        stream_phase=stream_static=stream_clears=stream_copy_calls=stream_rgb_calls=0;
        lmut=0xd0;lconf=0xe24;
        micro_starts=micro_sleeps=micro_finishes=quick_queues=0;
        const struct c790_rt_report geometry={.width=720,.height=577};
        const struct c790_live_poller policy={micro_step,micro_finish,&micro_case,10,0,0,0,0};
        struct c790_live_report r=c790_live_run_mode_poll(&o,f,e,&l,&geometry,11,
            0,live_stream_copy,live_stream_rgb,&stream_copy_calls,&policy);
        assert(r.stopped && r.muted && !hw.ctrl);
        if(stream_case==15) {
            assert(!r.result && r.frames==1200 && r.drawn==1199 &&
                r.ack_samples==1200 && !r.ack_unstable);
        } else {
            assert(r.result==C790_LIVE_SECOND_EVIDENCE && r.frames==36 &&
                r.queued==37 && r.drawn==35 && r.drained==35 &&
                r.ack_samples==37 && r.ack_unstable==(stream_case==17));
        }
    }
    puts("CM5-U14F.1: exact ACK edge before callbacks, observed frame 37 late pointer and torn DEBUG rejection passed");
    stream_target=120;stream_fault_frame=95;stream_case=0;pipe_mapping_fail=0;
    puts("CM5-U14F: 1200-frame constant-buffer stream, repeated line wraps, trace ring, both geometries and late fault cleanup passed");

    pipe_case=pipe_mapping_fail=0;
    hw=l;writes=memcalls=la=ls=lf=lt=lq=lframes=0;
    const struct c790_rt_report g={.width=720,.height=577};
    assert(c790_live_run_mode_consume(&o,f,e,&l,&g,3,0,live_drain,&drain_calls).result==
        C790_LIVE_GATE && !writes && !memcalls);
    assert(c790_live_run_mode_copy(&o,f,e,&l,&g,3,live_copy,&copy_calls).result==
        C790_LIVE_GATE && !writes && !memcalls);
    assert(c790_live_run_mode(&o,f,e,&l,&g,4).result==C790_LIVE_GATE && !writes && !memcalls);
    assert(c790_live_run_mode_draw(&o,f,e,&l,&g,2,0,0,live_draw,&drain_calls).result==
        C790_LIVE_GATE && !writes && !memcalls);
    lp=0;
    puts("CM5-U12C: 120 frames, both geometries, counter wrap, bounded trace, slot totals and late failures passed");
    puts("CM5-U12B: eight alternating slots, both geometries, retained/exact latch and late partial/ACK/error/count/address/mapping/clear faults passed");
    puts("CM5-U12A: two-slot exact/retained latch, partial second, timeout, bad pointer and mapping drift passed");
    puts("CM5-U11C: qualified exact/retained runtime capture, changed geometry, range gate, stale clear failure, bad pointer, timeout, memory/mapping refusal and stop passed");
}
int main(void) {
    uint32_t f[]={0x00000007u,0x00000000u,0x3b000000u,0x00000320u,0x00000259u,0x00000960u,0x00170000u,0x0000008fu,0x00000000u,0x0000008fu,0x00000000u,0x00000320u,0x00000259u,0x00000000u,0x00000000u,0x00000000u,0x00000001u,0x00000142u,0x00000001u,0x00000001u,0x01800111u,0x00f43b9eu,0xa8ff0000u,0x00000001u,0x00000001u,0x00058098u,0x00000000u,0xe158c3e5u,0x03b1aa81u,0x00000001u,0x2000b201u,0x00010000u,0x00010001u,0x01800111u,0x00010123u,0xb2330000u,0x00000001u,0x0002aa08u,0x5479a5a5u,0x00000001u,0x00000001u,0x00000123u,0x00000259u,0x00000000u,0x00000000u,0x03b1aa81u,0x00000001u,0x00017000u,0x00000096u,0x00000003u,0x00000004u,0x00000004u,0x00000004u,0x00000000u,0x01800111u,0x00010123u,0xb2330000u,0x00000123u,0x0002aa08u,0x5479a5a5u,0x00000000u,0x01800111u,0x0002037cu,0x62440000u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x01800111u,0x000305d5u,0xf9960000u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x01800111u,0x0004082eu,0x84460000u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x00000001u,0x000000f0u,0x000000f0u,0x00000000u,0x0004082eu,0x00f43b9eu,0x03b3e025u,0x00000001u,0x005bebf6u,0x00004ec6u,0x0000755au,0x00000259u,0x00058098u,0xe158c3e5u,0x00007156u,0x00000015u,0x00000078u,0x00000077u,0x00000000u,0x005b7a28u};
    uint32_t q[]={0x00000001u,0x00000000u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x00000343u,0x01800111u,0x00f43b9eu,0x00f53cabu,0x03b19d9du,0x00000001u,0x0000010du,0x0000010du,0x00027678u,0x3f615365u,0x00000000u,0xe158c3e5u,0x00000000u,0x00000001u,0x00000142u,0x00f63f04u,0x00000002u};
    uint32_t pair[]={0x00000001u,0x00000000u,0x00000001u,0x00000001u,0x00000001u,0x00000001u,0x0000095cu,0x01800111u,0x00f53cabu,0x00f63f04u,0x03b3e025u,0x00000001u,0x00000259u,0x00000259u,0x00058098u,0xe158c3e5u,0x00000000u,0x00000002u,0x00000001u};
    uint32_t r[]={0x00000001u,0x00000000u,0x00000001u,0x00000001u,0x00000001u,0x00000142u,0x03b10000u,0x00000001u,0x00000002u,0x00000002u,0xe158c3e5u,0xe158c3e5u,0x00000000u,0x00000000u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800111u,0x00f43b9eu,0x00000000u,0x240cf9f4u,0x36000182u,0x00000000u,0x00000000u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800000u,0x00f43b9eu,0x00000000u,0x240cf9f4u,0x36000182u,0x00000000u,0x2000b201u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800000u,0x00f43b9eu,0x00000000u,0x240cf9f4u,0x36000182u,0x00000000u,0x00000000u,0x03b3e025u,0x00000001u,0x00017000u,0x00000096u,0x02590320u,0x01800111u,0x00f63f04u,0x00000000u,0x240cfa62u,0x36000185u,0x00000000u};
    struct c790_frame_report frame;
    unsigned char *dst=(unsigned char *)&frame,*src=(unsigned char *)f;
    for(unsigned i=0;i<sizeof frame;++i) dst[i]=src[i];
    struct c790_restart_evidence e;
    assert(c790_audit_proof(&frame,q,pair,r,&e));
    assert(e.first_lines==269 && e.second_lines==601 && e.debug==0x00f63f04);
    struct c790_rt_latch l={.lo=e.lo,.hi=e.hi,.debug=e.debug,
        .length=frame.length>>4,.stride=frame.stride>>4,
        .size=(frame.height<<16)|frame.width,.status=0x01800111};
    assert(c790_audit_latch(&frame,&e,&l));
    test_stage(&frame,&e,&l);
    test_live(&frame,&e,l);
    ++l.debug;assert(!c790_audit_latch(&frame,&e,&l));--l.debug;
    ++l.lo;assert(!c790_audit_latch(&frame,&e,&l));--l.lo;
    l.ctrl=1;assert(!c790_audit_latch(&frame,&e,&l));l.ctrl=0;
    l.status|=C790_ERRORS;assert(!c790_audit_latch(&frame,&e,&l));l.status=0x01800111;
    l.discard[0]=1;assert(!c790_audit_latch(&frame,&e,&l));
    unsigned qi[]={1,4,5,10,11,12,14,15,18,20,21,22,23};
    for(unsigned i=0;i<sizeof qi/sizeof *qi;++i) {
        unsigned j=qi[i];q[j]^=1;assert(!c790_audit_proof(&frame,q,pair,r,&e));q[j]^=1;
    }
    unsigned pi[]={1,4,5,8,9,10,12,13,15,16,18};
    for(unsigned i=0;i<sizeof pi/sizeof *pi;++i) {
        unsigned j=pi[i];pair[j]^=1;assert(!c790_audit_proof(&frame,q,pair,r,&e));pair[j]^=1;
    }
    unsigned ri[]={1,4,5,10,11,12,50,51,52,53,54,56};
    for(unsigned i=0;i<sizeof ri/sizeof *ri;++i) {
        unsigned j=ri[i];r[j]^=1;assert(!c790_audit_proof(&frame,q,pair,r,&e));r[j]^=1;
    }
    puts("CM5-U11A: actual 800x601 U10D evidence, tampered proof, live latch, pointer, control and error rejection passed");
    return 0;
}
