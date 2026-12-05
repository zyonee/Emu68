// AI-generated Stage 7D regression test; provenance in documentation/paula.md.
#include "paula.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace amiga;
static std::vector<uint32_t> reads;
static std::vector<uint16_t> irqs;
static std::vector<int> reloads;
static uint8_t sample(uint32_t a) { reads.push_back(a); return uint8_t((a*59u)^0x93u); }
static void irq(uint16_t m) { irqs.push_back(m); }
static void reload(int ch,uint32_t&,uint32_t&) { reloads.push_back(ch); }
static void near(float a,float b) { assert(std::abs(a-b)<.000002f); }
static float gain(unsigned v) { v &= 127; return float(v<64?v:64)/64; }
static float tick(Paula& p,int ch) {
    float l,r; p.render(&l,&r,1,48000);
    assert(std::isfinite(l)&&std::isfinite(r));
    if(ch==0||ch==3){assert(r==0);return l;}
    assert(l==0);return r;
}
int main() {
    // Held nonzero DAC value: test both sample polarities, all 128 latch
    // values, ignored upper bits, and exact next-frame amplitude changes.
    for(int mode=0;mode<5;++mode)for(int ch=0;ch<4;++ch)for(int sign:{-1,1}){
        Paula p(48000); p.setStereoSeparation(1,true);
        p.setInterpolation(static_cast<Paula::Interp>(mode));
        p.writeRegister16(kReg_AUDxPER(ch),10);
        p.writeRegister16(kReg_AUDxVOL(ch),64);
        const uint16_t b=uint8_t(sign*64);
        p.writeRegister16(kReg_AUDxDAT(ch),uint16_t(b<<8|b));
        for(int i=0;i<1000;++i) tick(p,ch);
        const float steady=tick(p,ch);
        assert(std::abs(steady-sign*.5f)<.00001f);
        for(unsigned v=0;v<128;++v){
            // Full scale followed by immediate new level, then mute and
            // restore. Alternate high unused bits to test register masking.
            p.writeRegister16(kReg_AUDxVOL(ch),64); near(tick(p,ch),steady);
            p.writeRegister16(kReg_AUDxVOL(ch),uint16_t(v|0xab80));
            assert(p.channelState(ch).volume==v);
            near(tick(p,ch),steady*gain(v));
            p.writeRegister16(kReg_AUDxVOL(ch),0);assert(tick(p,ch)==0);
        }
        p.reset();assert(tick(p,ch)==0);
    }
    // CPU writes and attachment use the same gain. Attached channel 0
    // must not leak into left; a CPU override must take effect next frame.
    for(int mode=0;mode<5;++mode){
        Paula p(48000);p.setStereoSeparation(1,true);
        p.setInterpolation(static_cast<Paula::Interp>(mode));
        for(int ch=0;ch<2;++ch) p.writeRegister16(kReg_AUDxPER(ch),10);
        p.writeRegister16(kReg_AUDxVOL(1),64);
        p.writeRegister16(kReg_AUDxDAT(1),0x4040);
        for(int i=0;i<1000;++i)tick(p,1);
        float steady=tick(p,1);
        p.writeRegister16(kReg_ADKCON,0x8001);
        p.writeRegister16(kReg_AUDxDAT(0),16);
        near(tick(p,1),steady*.25f);
        p.writeRegister16(kReg_AUDxVOL(1),32);near(tick(p,1),steady*.5f);
        for(int i=0;i<24;++i)tick(p,1);
        p.writeRegister16(kReg_AUDxDAT(0),0);assert(tick(p,1)==0);
    }
    // Constant 64:1 gain ratio on paired held samples (AHI-style weights).
    for(int mode=0;mode<5;++mode){
        Paula p(48000);p.setStereoSeparation(1,true);
        p.setInterpolation(static_cast<Paula::Interp>(mode));
        for(int ch:{0,3}){p.writeRegister16(kReg_AUDxPER(ch),10);p.writeRegister16(kReg_AUDxDAT(ch),0x4040);}
        p.writeRegister16(kReg_AUDxVOL(0),64);
        for(int i=0;i<1000;++i) tick(p,0);
        float full=tick(p,0);
        p.writeRegister16(kReg_AUDxVOL(0),0);p.writeRegister16(kReg_AUDxVOL(3),1);
        near(tick(p,0),full/64);
        p.writeRegister16(kReg_AUDxVOL(0),64);near(tick(p,0),full+full/64);
    }
    // Rapid CPU gain changes must not alter DMA read/IRQ/reload streams.
    for(int mode=0;mode<5;++mode){
        std::vector<uint32_t> refReads;std::vector<uint16_t> refIrqs;std::vector<int> refReloads;
        for(int varying=0;varying<2;++varying){
            Paula p;p.setStereoSeparation(1,true);p.setInterpolation(static_cast<Paula::Interp>(mode));
            p.setReadByteCallback(sample);p.setInterruptCallback(irq);p.setReloadCallback(reload);
            for(int ch=0;ch<4;++ch){p.writeRegister16(kReg_AUDxLCL(ch),0x1000+0x100*ch);p.writeRegister16(kReg_AUDxLEN(ch),8);p.writeRegister16(kReg_AUDxPER(ch),160+ch*11);p.writeRegister16(kReg_AUDxVOL(ch),64);}
            p.writeRegister16(kReg_DMACON,0x820f);reads.clear();irqs.clear();reloads.clear();
            for(int i=0;i<4800;++i){
                if(varying) for(int ch=0;ch<4;++ch)p.writeRegister16(kReg_AUDxVOL(ch),uint16_t((i+ch*11)&127));
                float l,r;p.render(&l,&r,1,48000);assert(std::isfinite(l)&&std::isfinite(r));
            }
            if(!varying){refReads=reads;refIrqs=irqs;refReloads=reloads;assert(!reads.empty()&&!irqs.empty()&&!reloads.empty());}
            else assert(reads==refReads&&irqs==refIrqs&&reloads==refReloads);
        }
    }
    puts("Hardware volume: 5120 latch values across all channels, modes and polarities; immediate steps/mute, attachment override, 64:1 gain and unchanged DMA/IRQ/reload passed");
}
