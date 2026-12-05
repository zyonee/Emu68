// Host-only regression test; run from source root:
// c++ -std=c++17 -O2 -DPAULA_DMA_BLOCK_QUEUE -Iinclude -Isrc/raspi/paula scripts/paula/test_interpolation.cpp src/raspi/paula/paula.cpp -o /tmp/test-paula
// /tmp/test-paula
#include "paula.h"
#include "paula_probe.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstring>
#include <new>
using namespace amiga;
static std::vector<uint32_t> reads;
static std::vector<uint16_t> irqs;
static std::vector<unsigned> reloads;
static uint8_t sample(uint32_t a) { reads.push_back(a); return uint8_t((a*59u)^0x93u); }
static void irq(uint16_t m) { irqs.push_back(m); }
#ifdef PAULA_DMA_BLOCK_QUEUE
static unsigned blocks[4];
static void reload(int ch,uint32_t& loc,uint32_t& words) {
    unsigned n=++blocks[ch];
    reloads.push_back(ch);
    loc=0x800+ch*0x800+(n%2)*0x400;
    words=240+(n%2)*2;
}
#endif
struct Result { std::vector<float> l,r; std::vector<uint32_t> reads; std::vector<uint16_t> irqs; std::vector<unsigned> reloads; };
static Result run(int mode, bool ahi14) {
    Paula p; p.setReadByteCallback(sample); p.setInterruptCallback(irq); p.setStereoSeparation(1);
#ifdef PAULA_DMA_BLOCK_QUEUE
    for(auto& n:blocks) n=0;
    if(ahi14) p.setReloadCallback(reload);
#endif
    p.setInterpolation(static_cast<Paula::Interp>(mode%5));
    reads.clear();irqs.clear();reloads.clear();
    for(int ch=0;ch<4;++ch) {
        p.writeRegister16(kReg_AUDxLCH(ch),0);
        p.writeRegister16(kReg_AUDxLCL(ch),0x800+ch*0x800);
        p.writeRegister16(kReg_AUDxLEN(ch),240);
        p.writeRegister16(kReg_AUDxPER(ch),ahi14?160:220+ch*40);
        p.writeRegister16(kReg_AUDxVOL(ch),ahi14?(ch<2?64:1):32+ch);
    }
    p.writeRegister16(kReg_DMACON,0x820f);
    Result r; r.l.resize(24000); r.r.resize(24000);
    for(int i=0;i<24000;++i) {
        if(mode==5 && (i==4800 || i==9600 || i==14400 || i==19200)) p.setInterpolation(static_cast<Paula::Interp>(i/4800));
        if(i==10000) p.writeRegister16(kReg_DMACON,0x000f);
        if(i==10100) p.writeRegister16(kReg_DMACON,0x820f);
        if(i==15000) p.setLoop(0,0x1800,242);
        if(!ahi14 && i==19000) p.writeRegister16(kReg_AUDxPER(0),50);
        p.render(&r.l[i],&r.r[i],1,48000);
    }
    r.reads=reads; r.irqs=irqs; r.reloads=reloads; return r;
}
int main() {
    // The constructor must not depend on zeroed storage or a caller-provided
    // IRQ callback. The live integration installs both callbacks explicitly.
    alignas(Paula) unsigned char storage[sizeof(Paula)];
    std::memset(storage,0xa5,sizeof storage);
    Paula *p=new (storage) Paula;
    p->writeRegister16(kReg_AUDxLEN(0),1);
    p->writeRegister16(kReg_AUDxPER(0),160);
    p->writeRegister16(kReg_AUDxVOL(0),64);
    p->writeRegister16(kReg_DMACON,0x8201);
    float l[128],r[128];
    p->render(l,r,128,48000);
    for(int i=0;i<128;++i) assert(l[i]==0 && r[i]==0);
    p->setReadByteCallback(sample);
    p->render(l,r,128,48000);
    p->~Paula();
    puts("Optional callbacks initialized even in non-zero storage");
    for(bool ahi14:{false,true}) {
        auto a=run(0,ahi14),b=run(1,ahi14),c=run(2,ahi14),s=run(3,ahi14),e=run(4,ahi14),d=run(5,ahi14);
        assert(a.reads==b.reads && a.reads==c.reads && a.reads==s.reads && a.reads==e.reads && a.reads==d.reads);
        assert(a.irqs==b.irqs && a.irqs==c.irqs && a.irqs==s.irqs && a.irqs==e.irqs && a.irqs==d.irqs);
        assert(a.reloads==b.reloads && a.reloads==c.reloads && a.reloads==s.reloads && a.reloads==e.reloads && a.reloads==d.reloads);
        unsigned changes=0, sincChanges=0, blepChanges=0;
        for(unsigned i=0;i<a.l.size();++i) {
            assert(std::isfinite(c.l[i]) && std::isfinite(c.r[i]));
            if(b.l[i]!=c.l[i] || b.r[i]!=c.r[i]) ++changes;
            assert(std::isfinite(s.l[i]) && std::isfinite(s.r[i]));
            if(c.l[i]!=s.l[i] || c.r[i]!=s.r[i]) ++sincChanges;
            assert(std::isfinite(e.l[i]) && std::isfinite(e.r[i]));
            if(a.l[i]!=e.l[i] || a.r[i]!=e.r[i]) ++blepChanges;
            const auto& expected=i<4800?a:i<9600?b:i<14400?c:i<19200?s:e;
            // BLEP state warms up for 32 output frames when selected.
            if(i<19200 || i>=19232) assert(d.l[i]==expected.l[i] && d.r[i]==expected.r[i]);
        }
        assert(changes>10000 && sincChanges>10000 && blepChanges>10000);
        printf("%s: %zu byte reads, %zu IRQs, %zu reload callbacks identical; %u changed cubic PCM frames; live switching exact after BLEP warm-up\n",ahi14?"AHI-like 14-bit":"native-like",a.reads.size(),a.irqs.size(),a.reloads.size(),changes);
    }
    for(unsigned mode=0;mode<5;++mode) {
        auto w=paula_mixer_pack(73,81,mode,5);
        assert(paula_mixer_valid(w));
        assert((w&PM_INTERP_MASK)==(mode==0?0u:mode==1?PM_LINEAR:mode==2?PM_CUBIC:mode==3?PM_SINC:PM_BLEP));
        assert((w&127u)==73u && ((w>>7)&127u)==81u && ((w>>15)&15u)==5u);
    }
    assert(!paula_mixer_valid(PM_DEFAULT | PM_INTERP_MASK));
    for(auto invalid:{PM_LINEAR|PM_CUBIC, PM_LINEAR|PM_SINC, PM_CUBIC|PM_SINC, PM_LINEAR|PM_BLEP, PM_CUBIC|PM_BLEP, PM_SINC|PM_BLEP})
        assert(!paula_mixer_valid(PM_VALID | invalid));
    assert(paula_mixer_valid(PM_DEFAULT));
    puts("Mixer ABI checks passed");
    return 0;
}
