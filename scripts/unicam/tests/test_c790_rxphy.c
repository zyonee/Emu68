#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../amiga/c790_rxphy.h"
static uint32_t clk,phy[32],bridge[65536],csi[64];
static unsigned writes, bwrites, fail, streaming, started, stopwrites;
static uint32_t rd(uint32_t a)
{
    switch(a) {
    case 0xf3018014:return 2;
    case 0xf3018018:return 1;
    case 0xf3018020:return 4;
    case 0xf30180c4:return clk?0x10000800:0;
    case 0xf30180c8: case 0xf30180d0:return 1;
    case 0xf3120004:assert(clk);return 1;
    case 0xf312002c:case 0xf3120034:assert(clk);return 0;
    }
    assert(clk);
    if(a>=0xf3114000 && a<0xf3114080) return phy[(a-0xf3114000)/4];
    if(a>=0xf3110000 && a<0xf3110100) {
        if(a==0xf311000cu && streaming && started) return 0x24000010;
        return csi[(a-0xf3110000)/4];
    }
    assert(0);return 0;
}
static void wr(uint32_t a,uint32_t v)
{
    ++writes;
    if(a==0xf30180c4) {
        assert(v==0||v==0x800);
        if(!v) {assert(!started);++stopwrites;}
        clk=v;
        return;
    }
    assert(!streaming && clk);
    switch(a) {
    case 0xf3114004:case 0xf3114008:case 0xf3114040:case 0xf3114044:
    case 0xf3114050:case 0xf3114054:break;
    default:assert(0);
    }
    if(a==0xf3114008 && v) {
        started=1;
        if(fail==3) return;
    }
    phy[(a-0xf3114000)/4]=v;
}
static int br(uint16_t a,unsigned n,uint32_t *v)
{
    (void)n;
    *v=a==0x0410?(streaming?0x200:0):bridge[a];
    return 1;
}
static int bw(uint16_t a,unsigned n,uint32_t v)
{
    (void)n;
    ++bwrites;
    assert(a==0x857f||a==0x0004||a==0x0238);
    if(fail==2 && a==0x857f) return 0;
    if(fail==4 && a==0x0004 && v==0x0e27) return 0;
    bridge[a]=v;
    streaming=bridge[4]==0x0e27 && bridge[0x857f]!=0xd0;
    if(streaming) assert(started && phy[1]==0 && phy[2]);
    return 1;
}
static void delay(unsigned n) { assert(n); }
static void reset(void)
{
    memset(phy,0,sizeof phy);memset(bridge,0,sizeof bridge);memset(csi,0,sizeof csi);
    clk=writes=bwrites=fail=started=stopwrites=0;streaming=1;
    phy[0]=0x3132302a;phy[1]=3;
    bridge[4]=0x0e27;bridge[0x20]=0x8111;bridge[0x22]=0x0213;
    bridge[0x148]=bridge[0x14c]=bridge[0x150]=1;
    for(unsigned i=0;i<4;i++) csi[(0x28+0x40*i)/4]=0x08020000;
}
static unsigned hook_steps,hook_fail;
static int prepare(const struct c790_phy_ops *o,void *ctx)
{
    (void)o;(void)ctx;
    assert(!streaming && started && hook_steps==0);
    hook_steps=1;
    return hook_fail!=1;
}
static int observe(const struct c790_phy_ops *o,void *ctx)
{
    (void)o;(void)ctx;
    assert(streaming && hook_steps==1);
    hook_steps=2;
    return hook_fail!=2;
}
static int finish(const struct c790_phy_ops *o,void *ctx)
{
    (void)o;(void)ctx;
    assert(!streaming && (hook_steps==1||hook_steps==2));
    hook_steps=3;
    return hook_fail!=3;
}
int main(void)
{
    struct c790_phy_ops o={rd,wr,br,bw,delay};
    struct c790_phy_report r;
    reset();r=c790_phy_run(&o);
    assert(r.result==0 && r.samples==6 && r.muted && r.phy_touched &&
           r.clock_on && !stopwrites && !streaming && clk &&
           r.sample[0].discard[1]==0 && r.sample[1].discard[1]==0x24000010);
    assert((phy[0x54/4]&255)==0x52);
    reset();bridge[0x20]=0;r=c790_phy_run(&o);
    assert(r.result==1&&!writes&&!bwrites);
    reset();csi[0x28/4]|=1;r=c790_phy_run(&o);
    assert(r.result==3&&!r.clock_on&&!bwrites&&!started);
    reset();fail=2;r=c790_phy_run(&o);
    assert(r.result==7&&!r.phy_touched&&!r.clock_on&&!started);
    reset();fail=3;r=c790_phy_run(&o);
    assert(r.result==5&&r.phy_touched&&r.muted&&r.clock_on&&!streaming);
    reset();fail=4;r=c790_phy_run(&o);
    assert(r.result==6&&r.phy_touched&&r.muted&&r.clock_on&&!streaming);
    {
        const struct c790_phy_hooks h={0,prepare,observe,finish};
        for(unsigned j=0;j<4;++j) {
            reset();hook_steps=0;hook_fail=j;
            r=c790_phy_run_ex(&o,&h);
            assert(hook_steps==3&&r.muted&&!streaming);
            assert(r.result==(j?j+8:0));
        }
    }
    puts("CM5-U4C: one-shot DPHY sequence, mute ordering, DMA exclusion, packet snapshots and failure paths passed");
    return 0;
}
