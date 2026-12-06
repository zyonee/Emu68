/* AI-generated Stage 8B host tests; documentation/paula.md. Exercise the
 * actual scheduler and live renderer with mocked event/cache transport. */
#include "paula.h"
#include "paula_timed_frame.h"
#include "paula_boot.h"
#include "paula_probe.h"
#include "paula_blep_table.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace amiga;
static unsigned irq_count;
static void irq(uint16_t) { ++irq_count; }
static void step(Paula& p,double a,double b) { p.advanceFrameSegment(a,b,48000); }
static float finish(Paula& p) { float l,r; p.finishFrame(&l,&r); assert(r==0); return l; }

static std::vector<paula_mirror_event> queue;
static size_t index_event;
static std::vector<uint64_t> history;
static std::vector<uint64_t> read_at;
static std::vector<uint32_t> reads;
static std::vector<uint16_t> writes;
static unsigned begins;
static bool miss, force_miss;
static uint64_t fail_at=UINT64_MAX;
extern "C" int paula_mirror_peek(paula_mirror_event* e) {
    if(index_event==queue.size()) return 0;
    *e=queue[index_event]; return 1;
}
extern "C" void paula_mirror_pop() { ++index_event; }
extern "C" int paula_history_advance(uint64_t t) {
    if(!history.empty()) assert(t>=history.back());
    history.push_back(t); return t!=fail_at;
}
extern "C" uint8_t paula_mirror_read_byte(uint32_t a) {
    assert(!history.empty()); reads.push_back(a); read_at.push_back(history.back());
    if (force_miss) miss=true;
    return uint8_t((a*59u)^0x93u);
}
extern "C" void paula_mirror_prefetch(uint32_t,uint32_t) {}
extern "C" void paula_mirror_render_begin() { ++begins; miss=false; }
extern "C" int paula_mirror_render_missed() { return miss; }
static void apply(void*,const paula_mirror_event* e) {
    writes.push_back(e->value);
    if (!paula_live_filter_event(e->address,e->value,e->width))
        paula_live_write(e->address,e->value);
}
static void add(uint64_t t,uint32_t reg,uint16_t v) { queue.push_back({t,reg,v,2,0}); }
static void init(const char* mode="nearest") {
    queue.clear(); index_event=0; history.clear(); read_at.clear(); reads.clear(); writes.clear();
    begins=0; miss=force_miss=false; fail_at=UINT64_MAX;
    assert(paula_probe_init(mode,std::strlen(mode)+1)); paula_live_init();
    paula_live_analog_configure(PAULA_ANALOG_RAW); paula_live_filter_configure(PAULA_LED_OFF);
}
static bool frame(uint64_t a,uint64_t b,float& l,float& r) {
    return paula_timed_frame(a,b,nullptr,apply,&l,&r);
}
static void dma() {
    paula_live_write(kReg_AUDxLCL(0),0x800);
    paula_live_write(kReg_AUDxLEN(0),32);
    paula_live_write(kReg_AUDxPER(0),64);
    paula_live_write(kReg_AUDxVOL(0),32);
    paula_live_write(kReg_DMACON,0x8201);
}
int main() {
    // Exact synthetic time: one source sample per output frame. A manual
    // write at 1/4 frame must not advance to the low byte until next frame.
    Paula p(48000); p.setStereoSeparation(1,true); p.setInterruptCallback(irq);
    p.writeRegister16(kReg_AUDxPER(0),1); p.writeRegister16(kReg_AUDxVOL(0),64);
    step(p,0,.25); p.writeRegister16(kReg_AUDxDAT(0),0x4080);
    step(p,.25,1); assert(finish(p)==.5f && irq_count==0);
    step(p,0,1); assert(finish(p)==-1 && irq_count==0);
    step(p,0,1); assert(finish(p)==-1 && irq_count==1);
    // Period change halfway through an interval affects only the remainder.
    p.reset(); irq_count=0; p.writeRegister16(kReg_AUDxVOL(0),64);
    p.writeRegister16(kReg_AUDxPER(0),2); p.writeRegister16(kReg_AUDxDAT(0),0x4080);
    step(p,0,.5); p.writeRegister16(kReg_AUDxPER(0),1); step(p,.5,1);
    assert(finish(p)==.5f); step(p,0,1); assert(finish(p)==-1 && !irq_count);
    step(p,0,1); assert(finish(p)==-1 && irq_count==1);
    // BLEP age of a register-originated DAC edge: actual table row 3/4.
    Paula b(48000); b.setStereoSeparation(1,true); b.setInterpolation(Paula::Interp::Blep);
    b.writeRegister16(kReg_AUDxPER(0),100); b.writeRegister16(kReg_AUDxVOL(0),64);
    step(b,0,.25); b.writeRegister16(kReg_AUDxDAT(0),0x4040);
    step(b,.25,.5); step(b,.5,1); const unsigned row=unsigned(.75*blep::kPhases+.5);
    for (unsigned i=0;i<32;++i) {
        if(i) step(b,0,1);
        const float expected=.5f*blep::kCorrection[row][i]+(i>=blep::kDelay?.5f:0.f);
        assert(std::abs(finish(b)-expected)<1e-7f);
    }
    // Actual scheduler: overdue/start/equal-time/end events, history at
    // each boundary, single output update and end-exclusive FIFO semantics.
    float l,r; init();
    add(90,kReg_AUDxPER(0),160); add(100,kReg_AUDxVOL(0),64);
    add(125,kReg_AUDxDAT(0),0x4040); add(125,kReg_AUDxVOL(0),32);
    add(200,kReg_AUDxVOL(0),0);
    assert(frame(100,200,l,r) && l==.25f && r==0 && begins==1);
    assert((history==std::vector<uint64_t>{100,125}));
    assert((writes==std::vector<uint16_t>{160,64,0x4040,32}));
    assert(index_event==4 && paula_probe_get(PP_RENDER_FRAMES)==1);
    assert(frame(200,300,l,r) && l==0 && r==0 && begins==2 && index_event==5);
    // DMA enable near end must not fetch early, and earlier reads in a
    // split frame must use the previous history boundary.
    init(); paula_live_write(kReg_AUDxLCL(0),0x800); paula_live_write(kReg_AUDxLEN(0),32);
    paula_live_write(kReg_AUDxPER(0),64); paula_live_write(kReg_AUDxVOL(0),32);
    add(175,kReg_DMACON,0x8201); assert(frame(100,200,l,r) && reads.empty());
    add(290,kReg_AUDxVOL(0),64); assert(frame(200,300,l,r));
    assert(!reads.empty() && read_at.front()==200);
    // Cache miss remains latched across all segments; only one frame is counted.
    init(); dma(); add(195,kReg_AUDxVOL(0),64); force_miss=true;
    assert(frame(100,200,l,r)); assert(begins==1 && paula_probe_get(PP_CACHE_WAIT_FRAMES)==1);
    // Bound the event burst and do not finish partial frames on failure.
    init(); for(unsigned i=0;i<129;++i) add(150,kReg_AUDxVOL(0),i&63);
    assert(!frame(100,200,l,r) && begins==1 && index_event==128 && paula_probe_get(PP_RENDER_FRAMES)==0);
    paula_live_reset(); queue.clear(); index_event=0; assert(frame(200,300,l,r));
    init(); add(150,kReg_AUDxVOL(0),32); fail_at=150;
    assert(!frame(100,200,l,r) && begins==1 && paula_probe_get(PP_RENDER_FRAMES)==0);
    // No-event fast path: actual scheduler and legacy live path are identical,
    // including fixed analog and LED state and callback sequence, all modes.
    for(const char* name:{"nearest","linear","cubic","sinc","blep"}) {
        constexpr unsigned n=512; float a[n],b0[n],c[n],d[n];
        init(name); dma(); paula_live_analog_configure(PAULA_ANALOG_A1200);
        paula_live_filter_configure(PAULA_LED_ON);
        history.push_back(0); paula_live_render(a,b0,n); const auto ref=reads;
        const auto irqs=paula_probe_get(PP_VIRTUAL_IRQS);
        init(name); dma(); paula_live_analog_configure(PAULA_ANALOG_A1200);
        paula_live_filter_configure(PAULA_LED_ON);
        for(unsigned i=0;i<n;++i) assert(frame(i*100,(i+1)*100,c[i],d[i]));
        assert(!std::memcmp(a,c,sizeof a) && !std::memcmp(b0,d,sizeof b0));
        assert(ref==reads && irqs==paula_probe_get(PP_VIRTUAL_IRQS) && begins==n);
        // Split frames with no-op INTENA writes, actual live rendering: the
        // filter/reconstruction chains must remain finite and run once/frame.
        init(name); dma(); paula_live_analog_configure(PAULA_ANALOG_A1200);
        for(unsigned i=0;i<n;++i) add(i*100+25,kReg_INTENA,0);
        for(unsigned i=0;i<n;++i) { assert(frame(i*100,(i+1)*100,l,r)); assert(std::isfinite(l)&&std::isfinite(r)); }
        assert(begins==n && paula_probe_get(PP_RENDER_FRAMES)==n && reads==ref && irqs==paula_probe_get(PP_VIRTUAL_IRQS));
    }
    puts("Subframe scheduler: manual/period boundaries, BLEP age, FIFO/end exclusivity, history ordering, cache misses, bounded recovery and all five live modes passed");
}
