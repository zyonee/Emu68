/* Host test of the actual Stage 8A fixed filter against its schematic model. */
#include "paula_analog_filter.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

int main() {
    constexpr double pi=3.14159265358979323846, fs=48000;
    // Compute the analog reference independently from the component values.
    constexpr double rf=680, cf=6.8e-9, rs=1000, rl=360, cc=22e-6, co=6.8e-9;
    const double a=cc*(rs+rl)+rl*co, b=rs*rl*cc*co;
    const double tau_hp=(a+std::sqrt(a*a-4*b))/2, tau_lp=b/tau_hp;
    double max_error=0;
    for (unsigned freq : {1u,5u,10u,20u,50u,100u,1000u,5000u,10000u,12000u,15000u,18000u,20000u,23000u}) {
        PaulaAnalogFilter filter;
        double in=0,out=0;
        for (unsigned i=0;i<96000;++i) {
            const float x=std::sin(2*pi*freq*i/fs);
            float l=x,r=0;
            filter.pre(l,r); filter.post(l,r);
            assert(r==0 && std::isfinite(l));
            if (i>=48000) { in+=double(x)*x; out+=double(l)*l; }
        }
        const double w=2*pi*freq;
        // Normalized unity midband model; constant scale from pole splitting
        // is deliberately omitted (0.00019 dB).
        const double expected=20*std::log10(w*tau_hp/std::sqrt((1+w*w*tau_hp*tau_hp)*
            (1+w*w*tau_lp*tau_lp)*(1+w*w*rf*rf*cf*cf)));
        const double measured=10*std::log10(out/in);
        const double error=std::abs(measured-expected);
        if (freq<=20000) { assert(error<0.21); if (error>max_error) max_error=error; }
        else assert(error<0.65);
        std::printf("%5u Hz: model %8.4f dB, analog %8.4f dB, error %+7.4f dB\n",freq,measured,expected,measured-expected);
    }
    // DC step and reversal, independent stereo, eventual silence and reset.
    PaulaAnalogFilter filter;
    for (float dc:{.25f,-.5f,0.f}) {
        float l=0,r=0;
        for (unsigned i=0;i<96000;++i) {
            l=dc; r=0; filter.pre(l,r); filter.post(l,r);
            assert(r==0 && std::isfinite(l));
            if (i==0 && dc!=0) assert(std::abs(l)>.1f);
        }
        assert(std::abs(l)<1e-12f);
    }
    filter.reset();
    float l=0,r=0; filter.pre(l,r); filter.post(l,r); assert(l==0 && r==0);
    filter.configure(PAULA_ANALOG_RAW);
    for (unsigned i=0;i<48000;++i) {
        const float x=float(i%163-81.0f)*.01f, y=-x;
        l=x;r=y;filter.pre(l,r);filter.post(l,r);
        assert(!std::memcmp(&x,&l,sizeof l) && !std::memcmp(&y,&r,sizeof r));
    }
    filter.reset(); assert(filter.mode==PAULA_ANALOG_RAW);
    filter.configure(99); assert(filter.mode==PAULA_ANALOG_A1200);
    std::printf("Largest sampled error through 20 kHz: %.4f dB; DC/reset/stereo/raw tests passed\n",max_error);
}
