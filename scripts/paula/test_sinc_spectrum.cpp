// Host-only synthetic tone test; use same compiler options as test_interpolation.cpp.
#include "paula.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace amiga;
static constexpr double pi=3.14159265358979323846;
static std::vector<uint8_t> source;
static uint8_t sample(uint32_t a) { return source[a%source.size()]; }
static void irq(uint16_t) {}
static std::vector<float> render(int mode,int period,int hz) {
    constexpr double clock=3528000.0;
    const double sr=clock/period;
    const unsigned n=period==160?882:1176;
    source.resize(n);
    for(unsigned i=0;i<n;++i) source[i]=uint8_t(int8_t(std::lround(96*std::sin(2*pi*hz*i/sr))));
    Paula p(clock); p.setReadByteCallback(sample); p.setInterruptCallback(irq);
    p.setStereoSeparation(1); p.setInterpolation(static_cast<Paula::Interp>(mode));
    p.writeRegister16(kReg_AUDxLEN(0),n/2); p.writeRegister16(kReg_AUDxPER(0),period);
    p.writeRegister16(kReg_AUDxVOL(0),64); p.writeRegister16(kReg_DMACON,0x8201);
    std::vector<float> l(52800),r(l.size());
    p.render(l.data(),r.data(),l.size(),48000); return l;
}
static double amplitude(const std::vector<float>& y,int f) {
    double re=0,im=0;
    for(unsigned i=4800;i<y.size();++i) {
        double a=2*pi*f*i/48000;
        re+=y[i]*std::cos(a); im+=y[i]*std::sin(a);
    }
    return 2*std::hypot(re,im)/(y.size()-4800);
}
int main(){
    double image[5],pass[5],alias[5];
    const char* names[]={"Nearest","Linear","Cubic","Sinc","BLEP"};
    for(int m=0;m<5;++m){
        auto y=render(m,160,6000);
        pass[m]=amplitude(y,6000); image[m]=20*std::log10(amplitude(y,16050)/pass[m]);
        y=render(m,50,30000); alias[m]=20*std::log10(amplitude(y,18000)/0.75);
        printf("%s: 6 kHz tone amplitude %.6f; 16.05 kHz image %.2f dBc; 30 kHz -> 18 kHz alias %.2f dBFS-relative-to-input\n",names[m],pass[m],image[m],alias[m]);
    }
    assert(pass[3]>.70 && pass[3]<.80);
    assert(image[3]<image[2]-15 && image[3]<-35);
    assert(alias[3]<alias[2]-15 && alias[3]<-35);
    // BLEP preserves the DAC hold response, not ideal source-band interpolation.
    assert(pass[4]>.60 && pass[4]<.70);
    assert(alias[4]<alias[0]-25 && alias[4]<-35);
}
