/* SPDX-License-Identifier: MIT */
#ifndef EMU68_PAULA_ANALOG_FILTER_H
#define EMU68_PAULA_ANALOG_FILTER_H
#include "paula_boot.h"

/* A1200 Rev.2, sheet 5 (PDF page 6):
 * https://www.amigawiki.de/dnl/schematics/A1200_R2.pdf
 * R321/R331 = 680 ohm, C321/C331 = 6.8 nF: feedback pole 34.419 kHz.
 * C324/C334 = 22 uF, R324/R334 = 1 k, R325/R335 = 360 ohm,
 * E321/E331 = 0 ohm + 6.8 nF shunt. Assume high impedance external load.
 * Output network, normalized by midband divider gain:
 * H(s) = s*C*(Rs+Rl) / (1 + s*(C*(Rs+Rl)+Rl*Cf) + s*s*Rs*Rl*C*Cf).
 * Real poles at 5.319234 Hz and 88.421328 kHz. The normalized cascade
 * differs in constant gain by ~0.0002 dB; keep existing digital gain scale.
 * At 48 kHz, the HP uses a bilinear transform prewarped at its pole.
 * The two ultrasonic LP poles use stable unity-DC-gain one-poles matched
 * in magnitude at 18 kHz (rather than a bilinear zero at Nyquist).
 * This approximates the in-band response, NOT ultrasonic or exact phase
 * response, absolute voltage, noise, op-amp or component nonlinearity.
 * Apply before/after the independent switchable LED filter respectively.
 */
struct PaulaAnalogFilter {
    static constexpr float feedback_pole=0.06937446460281951f;
    static constexpr float output_pole=0.011851803064173083f;
    static constexpr float dc_pole=0.9993039561278687f;
    static constexpr float dc_b=0.9996519780639342f;
    struct Channel {
        float feedback=0, coupling=0, previous=0, output=0;
        static float quiet(float x) noexcept {
            return x<1e-20f && x>-1e-20f ? 0.0f : x;
        }
        float pre(float x) noexcept {
            feedback=quiet((1.0f-feedback_pole)*x+feedback_pole*feedback);
            return feedback;
        }
        float post(float x) noexcept {
            coupling=quiet(dc_b*(x-previous)+dc_pole*coupling);
            previous=x;
            output=quiet((1.0f-output_pole)*coupling+output_pole*output);
            return output;
        }
    } l,r;
    unsigned mode=PAULA_ANALOG_A1200;
    void reset() noexcept { l=Channel{}; r=Channel{}; }
    void configure(unsigned m) noexcept {
        mode=m==PAULA_ANALOG_RAW?PAULA_ANALOG_RAW:PAULA_ANALOG_A1200;
        reset();
    }
    void pre(float &left,float &right) noexcept {
        if (mode==PAULA_ANALOG_RAW) return;
        left=l.pre(left); right=r.pre(right);
    }
    void post(float &left,float &right) noexcept {
        if (mode==PAULA_ANALOG_RAW) return;
        left=l.post(left); right=r.post(right);
    }
};
#endif
