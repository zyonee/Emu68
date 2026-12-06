/* SPDX-License-Identifier: MIT
 * AI-generated Stage 8F live-renderer microbenchmark with mocked bus/cache.
 * Host timings are comparative only; not a CM4 measurement.
 */
#include "paula.h"
#include "paula_timed_frame.h"
#include "paula_boot.h"
#include "paula_probe.h"
#include <cassert>
#include <ctime>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using namespace amiga;
static paula_mirror_event event;
static bool pending;
static unsigned fetched, applied;
extern "C" int paula_mirror_peek(paula_mirror_event *e) {
    if (!pending) return 0;
    *e=event; return 1;
}
extern "C" void paula_mirror_pop() { pending=false; }
extern "C" int paula_history_advance(uint64_t) { return 1; }
extern "C" uint8_t paula_mirror_read_byte(uint32_t addr) {
    ++fetched; return uint8_t((addr*59u)^0x93u);
}
extern "C" void paula_mirror_prefetch(uint32_t,uint32_t) {}
extern "C" void paula_mirror_render_begin() {}
extern "C" int paula_mirror_render_missed() { return 0; }
static void apply(void *,const paula_mirror_event *e) {
    ++applied; paula_live_write(e->address,e->value);
}
static void init(const char *mode,unsigned analog) {
    pending=false; fetched=applied=0;
    assert(paula_probe_init(mode,std::strlen(mode)+1));
    paula_live_init();
    paula_live_analog_configure(analog);
    paula_live_filter_configure(PAULA_LED_OFF);
    for (unsigned ch=0;ch<4;++ch) {
        paula_live_write(kReg_AUDxLCL(ch),0x800+ch*0x400);
        paula_live_write(kReg_AUDxLEN(ch),128);
        paula_live_write(kReg_AUDxPER(ch),160+ch*32);
        paula_live_write(kReg_AUDxVOL(ch),24);
    }
    paula_live_write(kReg_DMACON,0x820f);
}
struct Result { double ns, sum; unsigned reads, irqs; };
static Result run(const char *mode,unsigned analog,bool timed,unsigned interval) {
    constexpr unsigned frames=240000;
    init(mode,analog);
    float l,r;
    double sum=0;
    const std::clock_t t0=std::clock();
    for (uint64_t i=0;i<frames;++i) {
        if (interval && i%interval==0) {
            event={i*100+25,kReg_INTENA,0,2,0}; pending=true;
        }
        // Match the worker's polling of mixer settings; no HDMI MMIO/pacing.
        paula_live_mixer_apply();
        if (timed) { bool ok=paula_timed_frame(i*100,(i+1)*100,nullptr,apply,&l,&r); assert(ok); }
        else paula_live_render(&l,&r,1);
        sum+=l+r;
    }
    const std::clock_t t1=std::clock();
    assert(!pending && applied==(interval?(frames+interval-1)/interval:0));
    assert(paula_probe_get(PP_RENDER_FRAMES)==frames && std::isfinite(sum));
    return {1e9*double(t1-t0)/CLOCKS_PER_SEC/frames,
            sum,fetched,paula_probe_get(PP_VIRTUAL_IRQS)};
}
static Result median(const char *mode,unsigned analog,bool timed,unsigned interval) {
    Result results[3];
    for (auto &r:results) r=run(mode,analog,timed,interval);
    std::sort(results,results+3,[](const Result &a,const Result &b){return a.ns<b.ns;});
    return results[1];
}
int main() {
    const char *modes[]={"nearest","linear","cubic","sinc","blep"};
    puts("Host only: process CPU ns/output frame (median of 3), four DMA voices, LED off, mocked cache and no HDMI waits.");
    puts("Mode       raw frame  A1200 frame  A1200 subframe  split every 16  split every 1");
    for (const char *mode:modes) {
        Result r=median(mode,PAULA_ANALOG_RAW,false,0);
        Result a=median(mode,PAULA_ANALOG_A1200,false,0);
        Result b=median(mode,PAULA_ANALOG_A1200,true,0);
        Result c=median(mode,PAULA_ANALOG_A1200,true,16);
        Result d=median(mode,PAULA_ANALOG_A1200,true,1);
        assert(a.sum==b.sum);
        for (auto v:{a,b,c,d}) assert(v.reads==r.reads && v.irqs==r.irqs);
        std::printf("%-8s %10.1f %12.1f %15.1f %15.1f %14.1f\n",mode,r.ns,a.ns,b.ns,c.ns,d.ns);
    }
}
