/* SPDX-License-Identifier: MIT */
#ifndef EMU68_PAULA_LED_FILTER_H
#define EMU68_PAULA_LED_FILTER_H
#include "paula_led.h"
/* A1200 Rev.2, sheet 5: R322/R323=10k, C322=6800pF,
 * C323=3900pF (right channel equivalent). Unity gain Sallen-Key.
 * f0=1/(2*pi*R*sqrt(Cf*Cg))=3090.53 Hz, Q=sqrt(Cf/Cg)/2=0.660225.
 * Bilinear transform prewarped at f0, at the fixed 48 kHz renderer rate.
 * https://amigawiki.de/dnl/schematics/A1200_R2.pdf (PDF page 6).
 * Switchable section only; fixed output/coupling components are not modeled.
 */
struct PaulaLedFilter {
    struct PolePair {
        float z1=0, z2=0;
        float process(float x) noexcept {
            constexpr float b0=0.031092103618293735f, b1=0.06218420723658747f;
            constexpr float a1=-1.4163641430116733f, a2=0.5407325574848483f;
            const float y=b0*x+z1;
            z1=b1*x-a1*y+z2;
            z2=b0*x-a2*y;
            // Avoid denormal tails during silence on the audio worker.
            if (z1<1e-20f && z1>-1e-20f) z1=0;
            if (z2<1e-20f && z2>-1e-20f) z2=0;
            return y;
        }
    } l,r;
    unsigned mode=PAULA_LED_AUTO, hardware=0;
    float mix=0;
    unsigned target() const noexcept {
        return mode==PAULA_LED_ON || (mode==PAULA_LED_AUTO && hardware);
    }
    void reset() noexcept { l=PolePair{}; r=PolePair{}; mix=float(target()); }
    void configure(unsigned m) noexcept {
        mode=m<=PAULA_LED_ON?m:PAULA_LED_AUTO;
        hardware=0; reset();
    }
    void setHardware(unsigned on) noexcept { hardware=!!on; }
    void process(float &left,float &right) noexcept {
        // Keep both filters warm during bypass. Crossfade for 16 frames
        // (~0.33ms) to approximate switching and avoid artificial clicks.
        const float fl=l.process(left), fr=r.process(right);
        const float t=float(target());
        if (mix<t) mix+=1.0f/16.0f;
        else if (mix>t) mix-=1.0f/16.0f;
        if (mix==1.0f) { left=fl; right=fr; }
        else if (mix!=0.0f) { left+=(fl-left)*mix; right+=(fr-right)*mix; }
        // Fully bypassed: leave original PCM bits exactly unchanged.
    }
};
#endif
