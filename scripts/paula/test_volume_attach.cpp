// AI-generated regression test; provenance in documentation/paula.md.
#include "paula.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <vector>
using namespace amiga;
static std::vector<uint32_t> reads;
static std::vector<uint16_t> irqs;
static unsigned reloads;
static uint8_t sample(uint32_t a) {
    reads.push_back(a);
    // Words 0x8140, 0x8000, 0x7f20, 0x007f; high bits ignored.
    static const uint8_t words[]={0x81,0x40,0x80,0,0x7f,0x20,0,0x7f};
    return words[a&7];
}
static void irq(uint16_t m){irqs.push_back(m);}
static void reload(int,uint32_t&,uint32_t&){++reloads;}
static void setup(Paula& p,int mode) {
    p.setStereoSeparation(1,true);
    p.setInterpolation(static_cast<Paula::Interp>(mode));
    p.setReadByteCallback(sample); p.setInterruptCallback(irq); p.setReloadCallback(reload);
    for(int ch=0;ch<4;++ch){p.writeRegister16(kReg_AUDxPER(ch),10);p.writeRegister16(kReg_AUDxVOL(ch),64);}
}
static void frames(Paula& p,int n,float& l,float& r){while(n--)p.render(&l,&r,1,48000);}
int main(){
    float l=0,r=0;
    // Manual routing and no source mix, including channels sharing one side.
    for(int mode=0;mode<5;++mode)for(int ch=0;ch<3;++ch){
        Paula p(48000); setup(p,mode); frames(p,4096,l,r);
        p.writeRegister16(kReg_AUDxDAT(ch+1),0x4040);
        frames(p,400,l,r);
        p.writeRegister16(kReg_ADKCON,0x8000|(1u<<ch));
        p.writeRegister16(kReg_AUDxDAT(ch),0xab20);
        assert(p.channelState(ch+1).volume==32);
        frames(p,400,l,r);
        float out=(ch+1==3)?l:r, other=(ch+1==3)?r:l;
        assert(std::abs(out-.25f)<.001f && other==0);
        p.writeRegister16(kReg_AUDxDAT(ch),0x0080); // low seven bits zero
        frames(p,400,l,r); assert(l==0 && r==0);
        p.writeRegister16(kReg_AUDxDAT(ch),0xff7f); // saturates at 64
        frames(p,400,l,r); out=(ch+1==3)?l:r; assert(std::abs(out-.5f)<.001f);
        p.writeRegister16(kReg_ADKCON,1u<<ch);
        p.writeRegister16(kReg_AUDxVOL(ch+1),0);
        p.writeRegister16(kReg_AUDxDAT(ch),0x4040);
        frames(p,4096,l,r);
        out=(ch==0)?l:r; assert(std::abs(out-.5f)<.001f);
        assert(p.channelState(ch+1).volume==0);
        p.reset(); assert(p.readRegister16(kReg_ADKCONR)==0);
    }
    // A queued manual word must not alter volume until playback starts.
    { Paula p(48000);setup(p,0);p.writeRegister16(kReg_ADKCON,0x8001);
      p.writeRegister16(kReg_AUDxDAT(0),16);p.writeRegister16(kReg_AUDxDAT(0),32);
      p.writeRegister16(kReg_AUDxDAT(0),48); assert(p.channelState(1).volume==16);
      frames(p,10,l,r);assert(p.channelState(1).volume==16);
      frames(p,12,l,r);assert(p.channelState(1).volume==48); }
    // Channel 3 silences itself without wraparound. Period-only and combined
    // flags silence source, but must not incorrectly treat words as volume.
    for(unsigned flags:{8u,128u,136u,16u,17u}){
      Paula p(48000);setup(p,0);int ch=flags&24u?((flags&8u)?3:0):3;
      p.writeRegister16(kReg_ADKCON,0x8000|flags);p.writeRegister16(kReg_AUDxDAT(ch),0x4020);
      frames(p,4096,l,r);assert(l==0&&r==0);assert(p.channelState(0).volume==64 && p.channelState(1).volume==64); }
    // Volume attach does not change DMA address, interrupt or reload stream.
    for(int mode=0;mode<5;++mode){
      std::vector<uint32_t> baseReads;std::vector<uint16_t> baseIrqs;unsigned baseReloads=0;
      for(int attached=0;attached<2;++attached){
        Paula p(48000); setup(p,mode);reads.clear();irqs.clear();reloads=0;
        p.writeRegister16(kReg_AUDxLCL(0),0x1000);p.writeRegister16(kReg_AUDxLEN(0),4);
        if(attached)p.writeRegister16(kReg_ADKCON,0x8001);
        p.writeRegister16(kReg_DMACON,0x8201);
        // First complete word is played on second source interval.
        frames(p,15,l,r);assert(p.channelState(1).volume==64);
        frames(p,30,l,r);assert(p.channelState(1).volume==(attached?0:64));
        frames(p,20,l,r);assert(p.channelState(1).volume==(attached?32:64));
        frames(p,20,l,r);assert(p.channelState(1).volume==(attached?127:64));
        frames(p,2000,l,r);if(attached){assert(l==0&&r==0);assert(reads==baseReads&&irqs==baseIrqs&&reloads==baseReloads);}
        else{baseReads=reads;baseIrqs=irqs;baseReloads=reloads;}
      }
    }
    // A real carrier runs concurrently with its DMA modulator. Changing
    // volume must change PCM, not either channel's sample/IRQ schedule.
    for(int mode=0;mode<5;++mode){
      std::vector<uint32_t> refReads; std::vector<uint16_t> refIrqs; unsigned refReloads=0;
      double energy[2]={};
      for(int attach=0;attach<2;++attach){
        Paula p(48000);setup(p,mode);reads.clear();irqs.clear();reloads=0;
        for(int ch=0;ch<2;++ch){p.writeRegister16(kReg_AUDxLCL(ch),0x1000+ch*0x100);p.writeRegister16(kReg_AUDxLEN(ch),4);}
        p.writeRegister16(kReg_AUDxVOL(1),0);
        p.setChannelMuted(0,true); // user mute must not prevent attachment
        if(attach)p.writeRegister16(kReg_ADKCON,0x8001);
        p.writeRegister16(kReg_DMACON,0x8203);
        for(int i=0;i<4096;++i){p.render(&l,&r,1,48000);assert(l==0);energy[attach]+=r*r;}
        if(!attach){refReads=reads;refIrqs=irqs;refReloads=reloads;}
        else assert(reads==refReads&&irqs==refIrqs&&reloads==refReloads);
      }
      assert(energy[0]==0&&energy[1]>1);
    }
    puts("Volume attachment: all channel pairs, five modes, manual latch, DMA words, mute, no wrap, set/clear and unchanged DMA/IRQ/reload streams passed");
}
