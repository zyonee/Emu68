// paula.cpp -- amiga paula 8364 audio chip emulator. clean-room, MIT.
// see paula.h for the design notes.

#include "paula.h"
#include "paula_sinc_table.h"
#include "paula_blep_table.h"
#ifdef PAULA_SAMPLE_AUDIT
#include "paula_probe.h"
#endif


namespace amiga {

namespace {

// AUDxVOL bits 0..5 select 0..63; bit 6 forces maximum (64).
// Model the averaged PWM gain, not the physical volume counter waveform.
inline float volumeToGain(uint16_t vol) noexcept {
    const uint16_t v = (vol < 64u ? vol : 64u);
    return float(v) / 64.0f;
}

// signed 8-bit sample -> float [-1, +1].
inline float sampleToFloat(int8_t s) noexcept {
    return float(s) / 128.0f;
}

// stereo routing: ch0+3 -> left, ch1+2 -> right. -1 = left, +1 = right.
inline int channelStereoSide(int ch) noexcept {
    switch (ch) {
        case 0: case 3: return -1;
        case 1: case 2: return +1;
        default:         return 0;
    }
}

} // namespace

Paula::Paula(double clockHz) noexcept : clockHz_(clockHz) {
    reset();
}

void Paula::reset() noexcept {
    for (auto& c : channels_) {
        c = Channel{};
    }
    dmaCon_ = 0;
    intReq_ = 0;
    intEna_ = 0;
    adkCon_ = 0;
    vhposrCounter_ = 0;
    /* Mixer gains are output state: preserve them across replay resyncs. */
}

void Paula::writeRegister16(uint32_t addr, uint16_t value) noexcept {
    const uint32_t reg = addr & 0xFFFu;

    // dma control. setclr=1 -> OR the bits in, setclr=0 -> AND-NOT (clear).
    // the standard $dff09x semantics.
    if (reg == kReg_DMACON) {
        const bool setClr = (value & kDmaConSetClr) != 0;
        const uint16_t bits = value & 0x7FFFu;
        if (setClr) dmaCon_ |= bits;
        else        dmaCon_ &= ~bits;
        // a channel that just came on re-primes: it reloads from
        // audxlch/audxlen on the next fetch. a channel already running is
        // left alone.
        for (int ch = 0; ch < kPaulaChannels; ++ch) {
            const uint16_t mask = uint16_t(1u << ch);
            if ((dmaCon_ & mask) && (dmaCon_ & kDmaConMaster)) {
                if (!channels_[ch].dmaWantsRestart) {
                    // running -- don't disturb.
                } else {
                    auto& c = channels_[ch];
                    c.manualMode = c.manualPending = false;
                    c.manualRemaining = 0;
                    c.curPtr = c.locPtrLatched;
                    c.curWordsLeft = c.lenWordsLatched;
                    c.onLowByte = true;
                    c.dmaWordPending = c.dmaWordPlaying = false;
                    c.curSampleL = c.curSampleH = 0;
                    c.curOut = c.nextOut = c.prevOut = c.prev2Out = 0;
                    for (auto& sample : c.sincHistory) sample = 0;
                    c.sincHead = 0;
                    c.phase = 0.0;
                    c.dmaWantsRestart = false;
                }
            } else {
                channels_[ch].dmaWantsRestart = true;
            }
        }
        return;
    }
    if (reg == kReg_INTREQ) {
        const bool setClr = (value & kDmaConSetClr) != 0;
        const uint16_t bits = value & 0x7FFFu;
        if (setClr) intReq_ |= bits;
        else        intReq_ &= ~bits;
        return;
    }
    if (reg == kReg_INTENA) {
        const bool setClr = (value & kDmaConSetClr) != 0;
        const uint16_t bits = value & 0x7FFFu;
        if (setClr) intEna_ |= bits;
        else        intEna_ &= ~bits;
        return;
    }
    if (reg == kReg_ADKCON) {
        const bool setClr = (value & kDmaConSetClr) != 0;
        const uint16_t bits = value & 0x7FFFu;
        if (setClr) adkCon_ |= bits;
        else        adkCon_ &= ~bits;
        return;
    }

    // per-channel block.
    for (int ch = 0; ch < kPaulaChannels; ++ch) {
        if (reg == kReg_AUDxLCH(ch)) {
            channels_[ch].locPtrLatched =
                (channels_[ch].locPtrLatched & 0x0000FFFFu) |
                (uint32_t(value) << 16);
            return;
        }
        if (reg == kReg_AUDxLCL(ch)) {
            channels_[ch].locPtrLatched =
                (channels_[ch].locPtrLatched & 0xFFFF0000u) |
                uint32_t(value);
            return;
        }
        if (reg == kReg_AUDxLEN(ch)) {
            // real paula reads len=0 as 65536 words. mirror that.
            channels_[ch].lenWordsLatched = value ? value : 65536u;
            return;
        }
        if (reg == kReg_AUDxPER(ch)) {
            // period 0 = divide by zero; real hw also chokes below ~124 and
            // eats dma bandwidth. clamp to 1, music never writes that low.
            channels_[ch].period = (value ? value : 1u);
            return;
        }
        if (reg == kReg_AUDxVOL(ch)) {
            channels_[ch].volume = value & 0x7Fu;
            return;
        }
        if (reg == kReg_AUDxDAT(ch)) {
            auto& c = channels_[ch];
            // Do not perturb the established DMA path with CPU data writes.
            if ((dmaCon_ & kDmaConMaster) && (dmaCon_ & (1u << ch))) return;
            if (c.manualMode && c.manualRemaining) {
                // The hardware has a holding latch, not an unbounded queue.
                c.manualWord = value;
                c.manualPending = true;
                if (c.manualRemaining == 1) c.nextOut = int8_t(value >> 8);
            } else {
                // An idle write starts the upper byte immediately, on the
                // replay frame. Keep history continuous from the held DAC.
                c.manualMode = true;
                c.manualPending = false;
                c.phase = 0.0;
                c.prev2Out = c.prevOut;
                c.prevOut = c.curOut;
                startManualWord_(c, ch, value);
                c.sincHead = (c.sincHead - 1u) & 31u;
                c.sincHistory[c.sincHead] = c.curOut;
            }
            return;
        }
    }
}

void Paula::setLoop(int ch, uint32_t loc, uint16_t lenWords) noexcept {
    if (ch < 0 || ch >= kPaulaChannels) return;
    // overwrite ONLY the latched (reload-at-block-end) pair. the live playhead
    // (curPtr / curWordsLeft) is left alone, so the one-shot just programmed
    // finishes and the channel then loops this region -- the amiga audxlc+audxlen
    // reload mechanism (advanceOneSourceSample_'s curWordsLeft==0 branch copies
    // locPtrLatched/lenWordsLatched into the live registers).
    channels_[ch].locPtrLatched   = loc;
    channels_[ch].lenWordsLatched = lenWords ? lenWords : 65536u;
}


uint16_t Paula::readRegister16(uint32_t addr) const noexcept {
    const uint32_t reg = addr & 0xFFFu;
    if (reg == kReg_DMACONR) return dmaCon_;
    if (reg == kReg_INTREQR) return intReq_;
    if (reg == kReg_INTENAR) return intEna_;
    if (reg == kReg_ADKCONR) return adkCon_;
    // vhposr ($dff006) + vpos ($dff004). some replayers busy-wait on the beam
    // position to sync to the raster (move.w vhposr,d5; add #4<<8,d5; .wait:
    // cmp.w vhposr,d5; bgt.s .wait). there's no real raster here, so we just
    // advance the counter on every read -- +0x100 = +1 raster line -- and the
    // loop terminates after a handful of polls whatever the target was.
    if (reg == 0x006u) { // vhposr
        vhposrCounter_ = uint16_t((vhposrCounter_ + 0x0100u) & 0xFFFFu);
        return vhposrCounter_;
    }
    if (reg == 0x004u) { // vpos -- high byte (vertical position)
        vhposrCounter_ = uint16_t((vhposrCounter_ + 0x0100u) & 0xFFFFu);
        return uint16_t((vhposrCounter_ >> 8) & 0x00FFu);
    }
    return 0;
}

// Direct audio: Hardware Reference Manual, chapter 5 (non-DMA audio and
// audio state machine). Approximate the holding latch and byte periods on
// our existing sample timeline; physical Paula supplies real interrupts.
// Hardware Reference Manual ch. 5: attachment routes a complete word to
// the next channel's volume latch. Never route channel 3 back to channel 0.
// In combined mode the high interval attaches volume, the low interval period.
void Paula::attachVolumeWord_(int chIdx, uint16_t word) noexcept {
    if (chIdx >= kPaulaChannels - 1) return;
    if (!(adkCon_ & (1u << chIdx))) return;
    auto& target = channels_[chIdx + 1];
    target.volume = word & 0x7fu;
}

void Paula::attachPeriodWord_(int chIdx, uint16_t word) noexcept {
    if (chIdx >= kPaulaChannels - 1 || !(adkCon_ & (0x10u << chIdx))) return;
    // Same nonzero period convention as CPU writes. The target's cached
    // source step is recomputed when it is serviced later in this frame.
    channels_[chIdx + 1].period = word ? word : 1u;
}

void Paula::manualIrq_(int chIdx) noexcept {
    const uint16_t bit = uint16_t(0x80u << chIdx);
    intReq_ |= bit;
    if (onInterrupt_) onInterrupt_(bit);
}

void Paula::startManualWord_(Channel& c, int chIdx, uint16_t word) noexcept {
    attachVolumeWord_(chIdx, word);
    c.manualPlayingWord = word;
    c.curOut = int8_t(word >> 8);
    c.nextOut = int8_t(word);
    c.manualRemaining = 2;
}

void Paula::advanceManualSample_(Channel& c, int chIdx) noexcept {
    if (c.manualRemaining == 2) {
        const unsigned flags = (adkCon_ >> chIdx) & 0x11u;
        if (flags == 0x11u) {
            // Combined attachment consumes a new word at each period. A
            // missing CPU word ends this modeled stream rather than replaying
            // a stale volume word as a period. Physical latch/IRQ arbitration
            // is not cycle-exact. A subsequent idle write starts with volume.
            if (c.manualPending) {
                c.manualPending = false;
                c.manualPlayingWord = c.manualWord;
                attachPeriodWord_(chIdx, c.manualWord);
                c.curOut = int8_t(c.manualWord >> 8);
                c.nextOut = int8_t(c.manualWord);
                c.manualRemaining = 1;
            } else {
                c.manualRemaining = 0;
                c.nextOut = c.curOut;
            }
            manualIrq_(chIdx);
            return;
        }
        if (flags == 0x10u) attachPeriodWord_(chIdx, c.manualPlayingWord);
        c.curOut = c.nextOut;
        c.manualRemaining = 1;
        c.nextOut = c.manualPending ? int8_t(c.manualWord >> 8) : c.curOut;
    } else if (c.manualRemaining == 1) {
        // Two sample intervals elapsed. Hold the final byte if no fresh
        // word has arrived. Do not synthesize repeated IRQs while idle.
        c.manualRemaining = 0;
        if (c.manualPending) {
            c.manualPending = false;
            startManualWord_(c, chIdx, c.manualWord);
        } else c.nextOut = c.curOut;
        manualIrq_(chIdx);
    }
}

void Paula::advanceOneSourceSample_(Channel& c, int chIdx) noexcept {
    if (c.manualMode) {
        advanceManualSample_(c, chIdx);
        return;
    }
    // one paula tick = one signed 8-bit sample. paula fetches a word (2 bytes)
    // per dma transfer and plays the bytes in linear memory order. we model
    // that order straight: read a byte, advance, repeat.

    if (!read_) {
        c.curOut = c.nextOut = 0;
        return;
    }

    // dma enable = master + this channel's bit.
    const uint16_t mask = uint16_t(1u << chIdx);
    if ((dmaCon_ & mask) == 0 || (dmaCon_ & kDmaConMaster) == 0) {
        c.curOut = c.nextOut = 0;
        return;
    }

    const unsigned flags = (adkCon_ >> chIdx) & 0x11u;
    if (c.onLowByte) {
        if (c.dmaWordPlaying && (flags & 0x10u)) {
            if (flags == 0x11u) {
                // Combined attachment: the low transition consumes its own
                // period word, not the low byte of the preceding volume word.
                fetchDmaWord_(c, chIdx);
                attachPeriodWord_(chIdx, uint16_t((uint16_t(c.curSampleL) << 8) | c.curSampleH));
                c.dmaWordPending = c.dmaWordPlaying = false;
                c.curOut = int8_t(c.curSampleL);
                c.nextOut = int8_t(c.curSampleH);
                c.onLowByte = false;
                return;
            }
            // Period-only attachment uses the current word at the high-to-low
            // transition. The existing prefetch and reload cadence is kept.
            attachPeriodWord_(chIdx, uint16_t((uint16_t(c.curSampleL) << 8) | c.curSampleH));
        }
        c.dmaWordPlaying = false;
        fetchDmaWord_(c, chIdx);
        c.dmaWordPending = true;
        c.curOut = c.nextOut;
        c.nextOut = int8_t(c.curSampleL);
        c.onLowByte = false;
    } else {
        // After a combined period word, the next high transition needs a
        // fresh volume word. Ordinary DMA uses the existing prefetched word.
        if (!c.dmaWordPending) {
            fetchDmaWord_(c, chIdx);
            c.nextOut = int8_t(c.curSampleL);
        }
        c.dmaWordPending = false;
        c.dmaWordPlaying = true;
        attachVolumeWord_(chIdx, uint16_t((uint16_t(c.curSampleL) << 8) | c.curSampleH));
        c.curOut = c.nextOut;
        c.nextOut = int8_t(c.curSampleH);
        c.onLowByte = true;
    }
}

void Paula::fetchDmaWord_(Channel& c, int chIdx) noexcept {
    // at a word boundary: check exhaustion first -- paula raises the irq
    // on the start-of-word that would have been the new pointer load.
    if (c.curWordsLeft == 0) {
        // reload from latched values = the loop point.
        c.curPtr = c.locPtrLatched;
        c.curWordsLeft = c.lenWordsLatched;
#ifdef PAULA_DMA_BLOCK_QUEUE
        if (onReload_) onReload_(chIdx,c.curPtr,c.curWordsLeft);
#endif
        // set the intreq bit regardless of intena (the request flag is
        // independent of enable). the host's callback decides what to do
        // with it.
        const uint16_t intBit = uint16_t(uint16_t(0x80u) << chIdx);
        intReq_ |= intBit;
        if (onInterrupt_) {
            onInterrupt_(intBit);
        }
    }
    // fetch the next word: 2 bytes from chip ram.
    c.curSampleL = read_(c.curPtr);
    c.curSampleH = read_(c.curPtr + 1);
#ifdef PAULA_SAMPLE_AUDIT
    if (paula_diag_active() && paula_probe_get(PP_AUDIT_CORE_WORDS)<512u) {
        paula_probe_add(PP_AUDIT_CORE_WORDS,1);
        paula_diag_event(1,PD_AUDIT_WORD+(unsigned)chIdx,c.curPtr,
            (uint32_t(c.curSampleL)<<8)|uint32_t(c.curSampleH));
    }
#endif
    c.curPtr += 2;
    if (c.curWordsLeft > 0) {
        --c.curWordsLeft;
    }
}

// Initialize from the presently held DAC level when switching in. No need to
// run the correction filter in other modes. A short warm-up is unavoidable.
void Paula::blepReset_(Channel& c) noexcept {
    c.blepHead = 0;
    c.blepLast = c.curOut;
    for (auto& v : c.blepCorrection) v = 0.0f;
    for (auto& v : c.blepDelay) v = c.curOut;
}

void Paula::setInterpolation(Interp mode) noexcept {
    if (mode == interp_) return;
    if (mode == Interp::Blep)
        for (auto& c : channels_) blepReset_(c);
    interp_ = mode;
}

// Superpose finite-duration step corrections at their fractional output-frame
// times. The underlying 16-frame delayed ZOH avoids accumulating DC error.
void Paula::blepTransition_(Channel& c, double age) noexcept {
    const int delta = int(c.curOut) - int(c.blepLast);
    if (!delta) return;
    c.blepLast = c.curOut;
    if (age < 0.0) age = 0.0;
    if (age > 1.0) age = 1.0;
    const unsigned row = unsigned(age * blep::kPhases + 0.5);
    const float* correction = blep::kCorrection[row];
    const float scale = float(delta) * (1.0f / 128.0f);
    // Two contiguous spans instead of a masked ring index for every tap.
    const unsigned first = blep::kTaps - c.blepHead;
    for (unsigned k = 0; k < first; ++k)
        c.blepCorrection[c.blepHead + k] += scale * correction[k];
    for (unsigned k = first; k < blep::kTaps; ++k)
        c.blepCorrection[k - first] += scale * correction[k];
}

float Paula::blepOutput_(Channel& c) noexcept {
    const unsigned head = c.blepHead;
    c.blepDelay[head] = c.curOut;
    const float out = sampleToFloat(c.blepDelay[(head - blep::kDelay) & 31u])
                    + c.blepCorrection[head];
    c.blepCorrection[head] = 0.0f;
    c.blepHead = (head + 1u) & 31u;
    return out;
}

inline double Paula::advanceChannel_(Channel& c, int chIdx,
                              double samplesPerOutFrame,
                              double begin, double end) noexcept {
    // Preserve the original operation order (division followed by multiply).
    // Period, input clock and output rate are constant for most frames.
    if (c.cachedPeriod != c.period) {
        const double srcSrHz = clockHz_ / double(c.period ? c.period : 1u);
        c.cachedStep = srcSrHz * samplesPerOutFrame;
        c.cachedPeriod = c.period;
    }
    const double step = c.cachedStep;

    const bool useBlep = interp_ == Interp::Blep;
    // A CPU write may have changed the DAC at the segment's beginning.
    // BLEP age is relative to the final output sample, not the segment end.
    if (useBlep) blepTransition_(c, 1.0 - begin);
    c.phase += step * (end - begin);
    // A stopped, fully drained voice has no sample or history changes left.
    // Within this bounded range, subtracting integer ones is exact in
    // binary64: the exponent can only decrease. Removing the integer part
    // in one subtraction gives exactly the same residual phase. Retain the
    // old loop for rates outside the representable uint32_t range.
    if (c.dmaWantsRestart && !c.manualMode && !c.curOut && !c.nextOut && !c.prevOut && !c.prev2Out) {
        if (c.phase >= 1.0 && c.phase < 4294967296.0)
            c.phase -= double(uint32_t(c.phase));
        else while (c.phase >= 1.0) c.phase -= 1.0;
    } else while (c.phase >= 1.0) {
        c.phase -= 1.0;
        c.prev2Out = c.prevOut;
        c.prevOut = c.curOut;
        advanceOneSourceSample_(c, chIdx);
        // Remaining fractional source phase / step is the age in output frames.
        // This also handles multiple transitions in one output frame.
        if (useBlep && c.curOut != c.blepLast)
            blepTransition_(c, (1.0 - end) + c.phase / step);
        if (c.manualMode || (!c.dmaWantsRestart && read_)) {
            c.sincHead = (c.sincHead - 1u) & 31u;
            c.sincHistory[c.sincHead] = c.curOut;
        }
    }

    return step;
}

inline void Paula::mixChannel_(Channel& c, int chIdx, double step, float& mixOut) noexcept {
    const bool useBlep = interp_ == Interp::Blep;
    // resample. nearest = zero-order hold (bright, the amiga default); linear =
    // one-tap interp between the current and next source sample (softer).
    float interp;
    if (useBlep) {
        interp = blepOutput_(c);
    } else if (interp_ == Interp::Linear) {
        const float a = sampleToFloat(c.curOut);
        const float b = sampleToFloat(c.nextOut);
        interp = a + float(c.phase) * (b - a);
    } else if (interp_ == Interp::Cubic && (c.manualMode || (read_ && !c.dmaWantsRestart))) {
        // Four actual samples, with one source-sample output delay. Using
        // only already-fetched samples avoids speculative DMA reads, including
        // at block boundaries. Keep history in all modes for live switching.
        const float p0 = sampleToFloat(c.prev2Out);
        const float p1 = sampleToFloat(c.prevOut);
        const float p2 = sampleToFloat(c.curOut);
        const float p3 = sampleToFloat(c.nextOut);
        const float t = float(c.phase);
        interp = p1 + 0.5f*t*((p2-p0) + t*((2.0f*p0-5.0f*p1+4.0f*p2-p3)
                         + t*(3.0f*(p1-p2)+p3-p0)));
        // Do not clamp individual voices: cubic is a linear reconstruction
        // operator, important for paired 14-bit AHI channels. The existing
        // final PCM conversion still clips out-of-range stereo output.
    } else if (interp_ == Interp::Sinc && (c.manualMode || (read_ && !c.dmaWantsRestart))) {
        // Coefficients reconstruct at current source index - 16 + phase.
        // Select a conservative cutoff bank for downsampling. No new reads.
        unsigned bank = 0;
        while (bank + 1 < sinc::kBanks && step * sinc::kCutoffs[bank] > 1.0)
            ++bank;
        const unsigned row = unsigned(c.phase * sinc::kPhases + 0.5);
        const float* weights = sinc::kCoefficients[bank][row];
        float sum = 0.0f;
        for (unsigned j = 0; j < sinc::kTaps; ++j)
            sum += weights[j] * float(c.sincHistory[(c.sincHead + j) & 31u]);
        interp = sum * (1.0f / 128.0f);
    } else {
        interp = sampleToFloat(c.curOut);
    }

    // AUDxVOL and volume attachment share the same latch semantics. Apply
    // its averaged gain at the current replay frame, without an artificial
    // envelope glide. User stereo/master controls remain separate.
    // Attached voices still advance their DMA, IRQ and reconstruction state.
    if (!channelMuted_[chIdx] && !(adkCon_ & (0x11u << chIdx))) {
        mixOut += interp * volumeToGain(c.volume);
    }
}

inline void Paula::serviceChannel_(Channel& c, int chIdx, double secondsPerOutFrame,
                            float& mixOut) noexcept {
    const double step = advanceChannel_(c, chIdx, secondsPerOutFrame, 0.0, 1.0);
    mixChannel_(c, chIdx, step, mixOut);
}

void Paula::prepareRate_(double outSr) noexcept {
    if (cachedOutSr_ != outSr || cachedClockHz_ != clockHz_) {
        cachedOutSr_ = outSr;
        cachedClockHz_ = clockHz_;
        secondsPerOutFrame_ = 1.0 / outSr;
        for (auto& c : channels_) c.cachedPeriod = 0;
    }
}

void Paula::advanceFrameSegment(double begin, double end, double outSr) noexcept {
    if (!(begin >= 0.0 && end <= 1.0 && end > begin && outSr > 0.0)) return;
    prepareRate_(outSr);
    for (int ch = 0; ch < kPaulaChannels; ++ch)
        advanceChannel_(channels_[ch], ch, secondsPerOutFrame_, begin, end);
}

void Paula::finishFrame(float* outL, float* outR) noexcept {
    mixFrame_<true>(outL, outR);
}

template<bool alreadyAdvanced>
void Paula::mixFrame_(float* outL, float* outR) noexcept {
    // stereo-separation cross-blend: a hard-panned LRRL voice bleeds (1-sep)/2
    // into the opposite side. sep=1.0 -> exact hard-pan; sep<1 -> natural image.
    /* 2 ms linear output-only transitions. DMA, sample pointers and
     * the physical Paula are never affected by the mixer mute state. */
    const float step = 1.0f / 96.0f;
    float delta = stereoSep_ - stereoCurrent_;
    if (delta > step) delta=step;
    if (delta < -step) delta=-step;
    stereoCurrent_ += delta;
    const float toOpp = (1.0f - stereoCurrent_) * 0.5f;
    const float toSame = 1.0f - toOpp;
    float l = 0.0f, r = 0.0f;
    for (int ch = 0; ch < kPaulaChannels; ++ch) {
        float mono = 0.0f;
        if constexpr (alreadyAdvanced)
            mixChannel_(channels_[ch], ch, channels_[ch].cachedStep, mono);
        else
            serviceChannel_(channels_[ch], ch, secondsPerOutFrame_, mono);
        const float target = channelMuted_[ch] ? 0.0f : 1.0f;
        float d = target - channelMixGain_[ch];
        if (d > step) d=step;
        if (d < -step) d=-step;
        channelMixGain_[ch] += d;
        mono *= channelMixGain_[ch];
        if (channelStereoSide(ch) < 0) { l += mono * toSame; r += mono * toOpp; }
        else                           { r += mono * toSame; l += mono * toOpp; }
    }
    *outL = l;
    *outR = r;
}

void Paula::render(float* outL, float* outR, int frames, double outSr) noexcept {
    if (frames <= 0 || outSr <= 0.0) return;
    prepareRate_(outSr);
    for (int f = 0; f < frames; ++f)
        mixFrame_<false>(&outL[f], &outR[f]);
}

Paula::FetchState Paula::fetchState(int ch) const noexcept {
    FetchState s{};
    if (ch < 0 || ch >= kPaulaChannels) return s;
    const auto& c=channels_[ch];
    const uint16_t mask=uint16_t(1u<<ch);
    s.cursor=c.curPtr;
    s.wordsLeft=c.curWordsLeft;
    s.loop=c.locPtrLatched;
    s.loopWords=c.lenWordsLatched;
    s.enabled=(dmaCon_&mask) && (dmaCon_&kDmaConMaster);
    if (c.dmaWantsRestart || (c.onLowByte && !s.wordsLeft)) {
        s.cursor=s.loop;
        s.wordsLeft=s.loopWords;
    }
    return s;
}

Paula::ChannelState Paula::channelState(int ch) const noexcept {
    ChannelState s{};
    if (ch < 0 || ch >= kPaulaChannels) return s;
    const auto& c = channels_[ch];
    const uint16_t mask = uint16_t(1u << ch);
    s.locPtr      = c.locPtrLatched;
    s.lenWords    = uint16_t(c.lenWordsLatched);
    s.periodTicks = c.period;
    s.volume      = c.volume;
    s.dmaEnabled  = (dmaCon_ & mask) && (dmaCon_ & kDmaConMaster);
    return s;
}

} // namespace amiga
