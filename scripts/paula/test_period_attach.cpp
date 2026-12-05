// AI-generated Stage 7C regression; provenance in documentation/paula.md.
#include "paula.h"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace amiga;
static std::vector<uint32_t> reads;
static std::vector<uint16_t> irqs;
static std::vector<int> reloads;
static const uint16_t words[]={16,444,48,222};
static uint8_t sample(uint32_t a) {
    reads.push_back(a);
    uint16_t w=words[(a/2)&3];
    return uint8_t((a&1)?w:w>>8);
}
static void irq(uint16_t m){irqs.push_back(m);}
static void reload(int ch,uint32_t&,uint32_t&){reloads.push_back(ch);}
static void setup(Paula& p,int mode) {
    p.setStereoSeparation(1,true);
    p.setInterpolation(static_cast<Paula::Interp>(mode));
    p.setReadByteCallback(sample);p.setInterruptCallback(irq);p.setReloadCallback(reload);
    for(int ch=0;ch<4;++ch){p.writeRegister16(kReg_AUDxPER(ch),8);p.writeRegister16(kReg_AUDxVOL(ch),64);}
    reads.clear();irqs.clear();reloads.clear();
}
static void frames(Paula& p,int n){float l,r;while(n--){p.render(&l,&r,1,48000);assert(l==0 && r==0);}}
static void start(Paula& p,int ch,unsigned len=4){
    p.writeRegister16(kReg_AUDxLCL(ch),0x1000);
    p.writeRegister16(kReg_AUDxLEN(ch),len);
    p.writeRegister16(kReg_DMACON,0x8200|(1u<<ch));
}
int main(){
  // Use binary-exact step=1/8 for unambiguous transition tests.
  for(int mode=0;mode<5;++mode)for(int ch=0;ch<3;++ch){
    const int t=ch+1; const unsigned per=0x10u<<ch, vol=1u<<ch;
    { Paula p(48000);setup(p,mode);p.writeRegister16(kReg_ADKCON,0x8000|per);
      p.writeRegister16(kReg_AUDxDAT(ch),444);
      assert(p.channelState(t).periodTicks==8);
      frames(p,7);assert(p.channelState(t).periodTicks==8);
      frames(p,1);assert(p.channelState(t).periodTicks==444);
      assert(p.channelState(t).volume==64);
      p.writeRegister16(kReg_AUDxDAT(ch),222);
      frames(p,16);assert(p.channelState(t).periodTicks==222);
      p.writeRegister16(kReg_ADKCON,per);
      p.setChannelMuted(ch,true);
      p.writeRegister16(kReg_AUDxDAT(ch),333);frames(p,24);
      assert(p.channelState(t).periodTicks==222);
      p.reset();assert(p.readRegister16(kReg_ADKCONR)==0);
    }
    { Paula p(48000);setup(p,mode);p.writeRegister16(kReg_ADKCON,0x8000|per|vol);
      p.writeRegister16(kReg_AUDxDAT(ch),16);assert(p.channelState(t).volume==16);
      p.writeRegister16(kReg_AUDxDAT(ch),444);frames(p,8);
      assert(p.channelState(t).periodTicks==444 && p.channelState(t).volume==16);
      p.writeRegister16(kReg_AUDxDAT(ch),48);frames(p,8);
      assert(p.channelState(t).volume==48 && p.channelState(t).periodTicks==444);
      p.writeRegister16(kReg_AUDxDAT(ch),222);frames(p,8);
      assert(p.channelState(t).periodTicks==222);
      frames(p,24);assert(irqs.size()==4);assert(reads.empty());
      // Idle restart begins with volume, not a stale period.
      p.writeRegister16(kReg_AUDxDAT(ch),32);frames(p,24);
      assert(p.channelState(t).volume==32 && p.channelState(t).periodTicks==222);
    }
    { Paula p(48000);setup(p,mode);p.writeRegister16(kReg_ADKCON,0x8000|per);start(p,ch);
      frames(p,16);assert(reads.size()==2 && p.channelState(t).periodTicks==8);
      frames(p,8);assert(reads.size()==4 && p.channelState(t).periodTicks==16);
      frames(p,16);assert(reads.size()==6 && p.channelState(t).periodTicks==444);
      frames(p,16);assert(reads.size()==8 && p.channelState(t).periodTicks==48);
      frames(p,16);assert(reads.size()==10 && p.channelState(t).periodTicks==222);
      assert(irqs.size()==1 && reloads.size()==1);
      assert(p.channelState(t).volume==64);
    }
    { Paula p(48000);setup(p,mode);p.writeRegister16(kReg_ADKCON,0x8000|per|vol);start(p,ch);
      frames(p,8);assert(reads.size()==2 && p.channelState(t).volume==64);
      frames(p,8);assert(reads.size()==2 && p.channelState(t).volume==16);
      frames(p,8);assert(reads.size()==4 && p.channelState(t).periodTicks==444);
      frames(p,8);assert(reads.size()==6 && p.channelState(t).volume==48);
      frames(p,8);assert(reads.size()==8 && p.channelState(t).periodTicks==222);
      frames(p,8);assert(reads.size()==10 && p.channelState(t).volume==16);
      assert(irqs.size()==1 && reloads.size()==1);
      for(unsigned j=0;j<reads.size();++j)assert(reads[j]==0x1000+(j&7));
      // Clear period between low/high transitions: no stale word reuse.
      p.writeRegister16(kReg_ADKCON,per);frames(p,8);
      assert(p.channelState(t).periodTicks==222);
      frames(p,8);assert(p.channelState(t).volume== (444&127));
      p.writeRegister16(kReg_DMACON,1u<<ch);
      p.writeRegister16(kReg_DMACON,0x8000|(1u<<ch));
      frames(p,16);assert(p.channelState(t).volume==16);
    }
  }
  // Source channel 3 has no target; full-word period, zero convention, CPU override.
  { Paula p(48000);setup(p,0);p.writeRegister16(kReg_ADKCON,0x8088);start(p,3);frames(p,80);
    assert(p.channelState(0).periodTicks==8 && p.channelState(0).volume==64); }
  { Paula p(48000);setup(p,0);p.writeRegister16(kReg_ADKCON,0x8010);
    p.writeRegister16(kReg_AUDxDAT(0),65535);frames(p,16);assert(p.channelState(1).periodTicks==65535);
    p.writeRegister16(kReg_AUDxDAT(0),0);frames(p,16);assert(p.channelState(1).periodTicks==1);
    p.writeRegister16(kReg_AUDxPER(1),333);assert(p.channelState(1).periodTicks==333); }
  // Odd-length blocks alternate by transition, not by descriptor index.
  { Paula p(48000);setup(p,0);p.writeRegister16(kReg_ADKCON,0x8011);start(p,0,1);
    frames(p,16);assert(p.channelState(1).volume==16);
    frames(p,8);assert(p.channelState(1).periodTicks==16);
    frames(p,8);assert(p.channelState(1).volume==16 && reloads.size()==2); }
  // Carrier runs faster when the modulator halves the period; check actual
  // target DMA addresses and IRQs, not just the period shadow value.
  for(int mode=0;mode<5;++mode){
    unsigned targetReads[2]={}, targetIrqs[2]={};
    for(int attach=0;attach<2;++attach){
      Paula p(48000);setup(p,mode);
      p.writeRegister16(kReg_AUDxPER(1),64);
      p.writeRegister16(kReg_AUDxLCL(1),0x2000);p.writeRegister16(kReg_AUDxLEN(1),4);
      p.writeRegister16(kReg_ADKCON,0x8010);
      p.writeRegister16(kReg_AUDxDAT(0),attach?32:64);frames(p,16);
      p.writeRegister16(kReg_DMACON,0x8202);
      double energy=0;
      for(int i=0;i<8192;++i){float l,r;p.render(&l,&r,1,48000);assert(l==0);energy+=r*r;}
      assert(energy>0);
      for(auto a:reads)if(a>=0x2000&&a<0x2008)++targetReads[attach];
      for(auto irq:irqs)if(irq==0x100)++targetIrqs[attach];
    }
    assert(targetReads[1]==2*targetReads[0]);
    assert(targetIrqs[1]>targetIrqs[0]);
  }
  puts("Period/combined attachment: all pairs and modes, CPU latch, alternating DMA cadence, reload, dynamic flags, no wrap, and carrier rate passed");
}
