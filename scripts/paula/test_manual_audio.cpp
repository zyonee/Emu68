// AI-generated integration regression test; see documentation/paula.md.
#include "paula.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace amiga;
static unsigned reads, reloads;
static std::vector<uint16_t> irqs;
static uint8_t read(uint32_t) { ++reads; return 64; }
static void irq(uint16_t m) { irqs.push_back(m); }
#ifdef PAULA_DMA_BLOCK_QUEUE
static void reload(int,uint32_t&,uint32_t&) { ++reloads; }
#endif
static void setup(Paula& p, int ch, int mode, bool callback = true) {
    reads=reloads=0; irqs.clear();
    p.setStereoSeparation(1,true);
    if(callback) p.setReadByteCallback(read);
    p.setInterruptCallback(irq);
#ifdef PAULA_DMA_BLOCK_QUEUE
    p.setReloadCallback(reload);
#endif
    p.setInterpolation(static_cast<Paula::Interp>(mode));
    p.writeRegister16(kReg_AUDxPER(ch),10);
    p.writeRegister16(kReg_AUDxVOL(ch),64);
    // Settle volume smoothing with no audio. Exact 0.1 sample/frame.
    float l[4096],r[4096]; p.render(l,r,4096,48000);
}
static float tick(Paula& p,int ch) {
    float l,r; p.render(&l,&r,1,48000);
    assert(std::isfinite(l)&&std::isfinite(r));
    if(ch==0||ch==3) { assert(r==0); return l; }
    assert(l==0); return r;
}
static float frames(Paula& p,int ch,int count) {
    float s=0; for(int i=0;i<count;++i) s=tick(p,ch); return s;
}
int main() {
    // Use an artificial clock so a period of 10 represents exactly ten
    // output frames (allow one frame of binary64 boundary rounding).
    for(int ch=0;ch<4;++ch) {
        Paula p(48000); setup(p,ch,0,false);
        p.writeRegister16(kReg_AUDxDAT(ch),0x4080);
        assert(frames(p,ch,5)>.49f); assert(irqs.empty());
        assert(frames(p,ch,7)<-.99f); assert(irqs.empty());
        assert(frames(p,ch,10)<-.99f);
        assert(irqs.size()==1 && irqs[0]==(0x80u<<ch));
        assert((p.readRegister16(kReg_INTREQR)&(0x80u<<ch))!=0);
        p.writeRegister16(kReg_INTREQ,0x80u<<ch);
        assert(frames(p,ch,500)<-.99f); assert(irqs.size()==1);
        assert(!(p.readRegister16(kReg_INTREQR)&(0x80u<<ch)));
        assert(!p.fetchState(ch).enabled && reads==0 && reloads==0);
        p.writeRegister16(kReg_AUDxDAT(ch),0x2000);
        assert(frames(p,ch,5)>.24f); frames(p,ch,30);
        assert(irqs.size()==2); assert(tick(p,ch)==0);
    }
    for(int mode=0;mode<5;++mode) {
        Paula p(48000); setup(p,0,mode);
        p.writeRegister16(kReg_AUDxDAT(0),0x4020);
        frames(p,0,3);
        p.writeRegister16(kReg_AUDxDAT(0),0x7f7f);
        p.writeRegister16(kReg_AUDxDAT(0),0x80c0); // replace pending latch
        frames(p,0,18); assert(irqs.size()==1);
        frames(p,0,25); assert(irqs.size()==2);
        // All reconstructions converge to final DAC hold, including sinc.
        const float held=frames(p,0,600);
        assert(std::abs(held+.5f)<.001f);
        assert(reads==0 && reloads==0);
        p.writeRegister16(kReg_AUDxVOL(0),0);
        assert(std::abs(frames(p,0,4096))<.0001f);
        p.reset(); assert(tick(p,0)==0);
    }
    // DMA takeover clears manual data and retains ordinary reads/reloads.
    Paula p(48000); setup(p,0,0);
    p.writeRegister16(kReg_AUDxDAT(0),0x7f80);
    p.writeRegister16(kReg_AUDxLCL(0),0x1000);
    p.writeRegister16(kReg_AUDxLEN(0),1);
    p.writeRegister16(kReg_DMACON,0x8201);
    p.writeRegister16(kReg_AUDxDAT(0),0x8080); // deliberately ignored in DMA
    assert(frames(p,0,100)>.49f && reads>0);
    assert(p.fetchState(0).enabled);
    p.writeRegister16(kReg_DMACON,1);
    auto oldreads=reads;
    p.writeRegister16(kReg_AUDxDAT(0),0x2000);
    assert(frames(p,0,5)>.24f && reads==oldreads);
    frames(p,0,100); assert(tick(p,0)==0);
    puts("Direct audio: all four channels, five modes, signed byte order, IRQ, latch overwrite, DAC hold, reset, DMA takeover, zero manual reads passed");
}
