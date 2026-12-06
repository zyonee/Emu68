// Host-only integration test for startup configuration and the live renderer.
// The only mocked parts are Chip RAM reads, cache lookahead and cache misses.
// See test_startup_overlay.sh for all five explicit startup modes.
#include "paula.h"
#include "paula_live.h"
#include "paula_probe.h"
#include "paula_mirror.h"
#include "paula_led_filter.h"
#include "paula_analog_filter.h"
#include <cmath>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace amiga;

static std::vector<uint32_t> reads;
static uint8_t sample(uint32_t address) {
    reads.push_back(address);
    return uint8_t((address*59u)^0x93u);
}
extern "C" uint8_t paula_mirror_read_byte(uint32_t address) { return sample(address); }
extern "C" void paula_mirror_prefetch(uint32_t, uint32_t) {}
extern "C" void paula_mirror_render_begin(void) {}
extern "C" int paula_mirror_render_missed(void) { return 0; }

static const char* const names[] = {"nearest","linear","cubic","sinc","blep"};
static void check_default(const char* name, uint32_t length, int valid, uint32_t expected) {
    assert(paula_probe_init(name,length)==valid);
    assert(paula_probe_get(PM_DEFAULTS)==expected);
    assert(paula_probe_get(PM_REQUEST)==expected);
    assert(paula_probe_get(PM_APPLIED)==0);
    assert(paula_probe_get(PM_VERSION)==5);
    assert(paula_mixer_valid(expected));
}

static void configure(void (*write)(uint32_t,uint16_t)) {
    for (int ch=0;ch<4;++ch) {
        write(kReg_AUDxLCH(ch),0);
        write(kReg_AUDxLCL(ch),0x800+ch*0x800);
        write(kReg_AUDxLEN(ch),240);
        write(kReg_AUDxPER(ch),220+ch*40);
        write(kReg_AUDxVOL(ch),32+ch);
    }
    write(kReg_DMACON,0x820f);
}
static Paula* reference;
static void ref_write(uint32_t addr,uint16_t v) { reference->writeRegister16(addr,v); }
static unsigned irq_count;
static void ref_irq(uint16_t) { ++irq_count; }

int main() {
    check_default(nullptr,0,1,PM_DEFAULT);
    check_default("default",8,1,PM_DEFAULT);
    check_default("",1,0,PM_DEFAULT);
    check_default("",0,0,PM_DEFAULT);
    check_default(nullptr,4,0,PM_DEFAULT);
    check_default("BLEP",5,0,PM_DEFAULT);
    check_default("unknown",8,0,PM_DEFAULT);
    check_default("blep",4,0,PM_DEFAULT);
    const char truncated[]={'b','l','e','p'};
    check_default(truncated,sizeof truncated,0,PM_DEFAULT);
    const char list[]="blep\0nearest";
    check_default(list,sizeof list,0,PM_DEFAULT);

    for (unsigned mode=0;mode<5;++mode) {
        const uint32_t expected=paula_mixer_pack(100,100,mode,0);
        check_default(names[mode],uint32_t(std::strlen(names[mode])+1),1,expected);
        assert(!std::strcmp(paula_mixer_reconstruction_name(expected),names[mode]));
        paula_live_init(); paula_live_analog_configure(PAULA_ANALOG_RAW);
        configure(paula_live_write);
        reads.clear();
        constexpr unsigned frames=4096;
        float left[frames],right[frames],ref_l[frames],ref_r[frames];
        paula_live_render(left,right,frames);
        assert(paula_probe_get(PM_APPLIED)==expected);
        const auto live_reads=reads;
        const unsigned live_irqs=paula_probe_get(PP_VIRTUAL_IRQS);
        Paula ref; reference=&ref;
        ref.setReadByteCallback(sample);
        ref.setInterruptCallback(ref_irq);
        ref.setStereoSeparation(1.0f);
        ref.setInterpolation(static_cast<Paula::Interp>(mode));
        configure(ref_write);
        reads.clear(); irq_count=0;
        ref.render(ref_l,ref_r,frames,48000);
        assert(!std::memcmp(left,ref_l,sizeof left));
        assert(!std::memcmp(right,ref_r,sizeof right));
        assert(reads==live_reads && irq_count==live_irqs);

        // Runtime changes must not alter the overlay-selected defaults.
        uint32_t runtime=paula_mixer_pack(73,81,(mode+1)%5,5);
        assert(paula_probe_bus_write(runtime,4,PAULA_PROBE_BASE+4*PM_REQUEST));
        paula_live_mixer_apply();
        assert(paula_probe_get(PM_REQUEST)==runtime);
        assert(paula_probe_get(PM_APPLIED)==runtime);
        assert(paula_probe_get(PM_DEFAULTS)==expected);
        assert(paula_probe_bus_write(runtime,4,PAULA_PROBE_BASE+4*PM_DEFAULTS));
        assert(paula_probe_get(PM_DEFAULTS)==expected);
        assert(paula_probe_bus_write(runtime|PM_INTERP_MASK,4,PAULA_PROBE_BASE+4*PM_REQUEST));
        assert(paula_probe_get(PM_REQUEST)==runtime);
        paula_live_reset();
        assert(paula_probe_get(PM_REQUEST)==runtime);
        assert(paula_probe_get(PM_DEFAULTS)==expected);
    }
    // The following legacy comparisons explicitly bypass the new fixed analog
    // sections. New default-path tests below verify their independent effects.
    // Actual PCM at boot and after runtime changes, not just bit fields.
    for (unsigned mode=0;mode<5;mode++) {
        const unsigned settings[][2]={{0,100},{100,0},{37,60},{100,100}};
        for (auto &pair:settings) {
            unsigned vol=pair[0], stereo=pair[1];
            uint32_t expected=paula_mixer_pack(vol,stereo,mode,0);
            assert(paula_probe_init_mixer(names[mode],std::strlen(names[mode])+1,vol,stereo));
            assert(paula_probe_get(PM_DEFAULTS)==expected);
            paula_live_init(); paula_live_analog_configure(PAULA_ANALOG_RAW); configure(paula_live_write);
            constexpr unsigned frames=4096;
            float l[frames],r[frames],rl[frames],rr[frames];
            reads.clear(); paula_live_render(l,r,frames);
            auto live_reads=reads;
            unsigned live_irqs=paula_probe_get(PP_VIRTUAL_IRQS);
            Paula ref; reference=&ref;
            ref.setReadByteCallback(sample); ref.setInterruptCallback(ref_irq);
            ref.setInterpolation(static_cast<Paula::Interp>(mode));
            ref.setStereoSeparation(float(stereo)*0.01f,true);
            configure(ref_write); reads.clear(); irq_count=0;
            ref.render(rl,rr,frames,48000);
            for (unsigned i=0;i<frames;i++) {
                assert(l[i]==rl[i]*(float(vol)*0.01f));
                assert(r[i]==rr[i]*(float(vol)*0.01f));
                if (!stereo) assert(l[i]==r[i]);
                if (!vol) assert(l[i]==0 && r[i]==0);
            }
            assert(reads==live_reads && irq_count==live_irqs);
            // Runtime mono at full volume, then mute: verify actual PCM and DMA.
            uint32_t mono=(expected & ~0x3fffu)|100u;
            assert(paula_probe_bus_write(mono,4,PAULA_PROBE_BASE+4*PM_REQUEST));
            reads.clear(); paula_live_render(l,r,frames);
            live_reads=reads;
            unsigned next_irqs=paula_probe_get(PP_VIRTUAL_IRQS);
            reads.clear(); irq_count=0; ref.render(rl,rr,frames,48000);
            assert(reads==live_reads && irq_count==next_irqs-live_irqs);
            bool audible=false;
            for(unsigned i=97;i<frames;i++) { assert(l[i]==r[i]); audible|=l[i]!=0; }
            assert(audible);
            assert(paula_probe_get(PM_APPLIED)==mono);
            assert(paula_probe_get(PM_DEFAULTS)==expected);
            live_irqs=next_irqs;
            uint32_t runtime=expected & ~0x3fffu;
            assert(paula_probe_bus_write(runtime,4,PAULA_PROBE_BASE+4*PM_REQUEST));
            reads.clear(); paula_live_render(l,r,frames);
            live_reads=reads; live_irqs=paula_probe_get(PP_VIRTUAL_IRQS)-live_irqs;
            reads.clear(); irq_count=0; ref.render(rl,rr,frames,48000);
            assert(reads==live_reads && irq_count==live_irqs);
            for(unsigned i=97;i<frames;i++) assert(l[i]==0 && r[i]==0);
            assert(paula_probe_get(PM_APPLIED)==runtime);
            assert(paula_probe_get(PM_DEFAULTS)==expected);
            assert(paula_probe_bus_write(runtime|127u,4,PAULA_PROBE_BASE+4*PM_REQUEST));
            assert(paula_probe_get(PM_REQUEST)==runtime);
        }
    }
    // Filter-only changes do not alter DMA read order or virtual IRQ count.
    for (unsigned mode=0;mode<5;mode++) {
        constexpr unsigned n=4096;
        float base_l[n],base_r[n],l[n],r[n];
        std::vector<uint32_t> baseline_reads;
        unsigned baseline_irqs=0;
        for (unsigned policy=PAULA_LED_AUTO;policy<=PAULA_LED_ON;policy++) {
            assert(paula_probe_init(names[mode],std::strlen(names[mode])+1));
            paula_live_init(); paula_live_analog_configure(PAULA_ANALOG_RAW); paula_live_filter_configure(policy); configure(paula_live_write);
            reads.clear();
            paula_live_render(l,r,1024);
            assert(paula_live_filter_event(PAULA_LED_EVENT,1,1));
            assert(paula_probe_get(PP_FILTER_HARDWARE)==1);
            assert(paula_probe_get(PP_FILTER_ACTIVE)==(policy!=PAULA_LED_OFF));
            paula_live_render(l+1024,r+1024,1024);
            assert(paula_live_filter_event(PAULA_LED_EVENT,0,1));
            assert(paula_probe_get(PP_FILTER_ACTIVE)==(policy==PAULA_LED_ON));
            paula_live_render(l+2048,r+2048,2048);
            // policy AUTO uses exact same sequence of DMA reads as overrides.
            if (policy==PAULA_LED_AUTO) {
                baseline_reads=reads; baseline_irqs=paula_probe_get(PP_VIRTUAL_IRQS);
                std::memcpy(base_l,l,sizeof l); std::memcpy(base_r,r,sizeof r);
            } else {
                assert(reads==baseline_reads && paula_probe_get(PP_VIRTUAL_IRQS)==baseline_irqs);
                if (policy==PAULA_LED_OFF) {
                    assert(!std::memcmp(base_l,l,1024*sizeof(float)));
                    assert(!std::memcmp(base_r,r,1024*sizeof(float)));
                    assert(std::memcmp(base_l+1040,l+1040,1008*sizeof(float))!=0);
                    assert(!std::memcmp(base_l+2064,l+2064,(n-2064)*sizeof(float)));
                    assert(!std::memcmp(base_r+2064,r+2064,(n-2064)*sizeof(float)));
                } else {
                    assert(std::memcmp(base_l,l,1024*sizeof(float))!=0);
                    assert(!std::memcmp(base_l+1040,l+1040,1008*sizeof(float)));
                    assert(!std::memcmp(base_r+1040,r+1040,1008*sizeof(float)));
                }
            }
        }
    }
    // CPU-fed data goes through the actual live register and mixer paths.
    // Mixed DMA/manual playback must not change the DMA channel's read stream.
    for (unsigned mode=0;mode<5;mode++) {
        std::vector<uint32_t> baseline_reads;
        float baseline_right[4096];
        unsigned baseline_irqs=0;
        for (bool manual:{false,true}) {
            assert(paula_probe_init(names[mode],std::strlen(names[mode])+1));
            paula_live_init(); paula_live_analog_configure(PAULA_ANALOG_RAW); paula_live_filter_configure(PAULA_LED_OFF);
            paula_live_write(kReg_AUDxPER(0),1000);
            paula_live_write(kReg_AUDxVOL(0),32);
            paula_live_write(kReg_AUDxPER(1),160);
            paula_live_write(kReg_AUDxVOL(1),32);
            paula_live_write(kReg_AUDxLCL(1),0x800);
            paula_live_write(kReg_AUDxLEN(1),240);
            paula_live_write(kReg_DMACON,0x8202);
            reads.clear();
            float l[4096],r[4096];
            if (manual) paula_live_write(kReg_AUDxDAT(0),0x4080);
            paula_live_render(l,r,4096);
            if (!manual) {
                baseline_reads=reads;
                std::memcpy(baseline_right,r,sizeof r);
                baseline_irqs=paula_probe_get(PP_VIRTUAL_IRQS);
                for(float x:l) assert(x==0);
            } else {
                assert(reads==baseline_reads);
                assert(!std::memcmp(baseline_right,r,sizeof r));
                assert(paula_probe_get(PP_VIRTUAL_IRQS)==baseline_irqs+1);
                assert(paula_probe_get(PP_AUDDAT_WRITES)==1);
                assert(std::abs(l[4095]+.5f)<.001f);
                paula_live_write(kReg_AUDxVOL(0),0);
                paula_live_render(l,r,4096);
                assert(std::abs(l[4095])<.0001f);
            }
        }
    }
    puts("Live mixed manual/DMA playback: unchanged right PCM and DMA reads in all five modes");
    // Actual live output, comparing the original raw path against the new
    // default fixed response, with the LED filter switching on and off.
    for (unsigned mode=0;mode<5;mode++) {
        constexpr unsigned n=4096;
        float raw_l[n],raw_r[n],l[n],r[n];
        assert(paula_probe_init(names[mode],std::strlen(names[mode])+1));
        paula_live_init(); paula_live_analog_configure(PAULA_ANALOG_RAW);
        paula_live_filter_configure(PAULA_LED_OFF);
        configure(paula_live_write); reads.clear();
        paula_live_render(raw_l,raw_r,n);
        const auto raw_reads=reads;
        const auto raw_irqs=paula_probe_get(PP_VIRTUAL_IRQS);
        assert(paula_probe_init(names[mode],std::strlen(names[mode])+1));
        paula_live_init(); // production default: A1200, LED auto
        configure(paula_live_write); reads.clear();
        paula_live_render(l,r,1024);
        assert(paula_live_filter_event(PAULA_LED_EVENT,1,1));
        paula_live_render(l+1024,r+1024,1024);
        assert(paula_live_filter_event(PAULA_LED_EVENT,0,1));
        paula_live_render(l+2048,r+2048,2048);
        assert(reads==raw_reads && paula_probe_get(PP_VIRTUAL_IRQS)==raw_irqs);
        PaulaAnalogFilter fixed; PaulaLedFilter switched;
        for (unsigned i=0;i<n;++i) {
            float x=raw_l[i],y=raw_r[i];
            if (i==1024) switched.setHardware(1);
            if (i==2048) switched.setHardware(0);
            fixed.pre(x,y); switched.process(x,y); fixed.post(x,y);
            assert(l[i]==x && r[i]==y);
        }
        assert(std::memcmp(l,raw_l,sizeof l)!=0);
        paula_live_reset(); paula_live_render(l,r,n);
        for (unsigned i=0;i<n;++i) assert(l[i]==0 && r[i]==0);
    }
    puts("Default A1200 live path: correct filter order and unchanged DMA reads/IRQs in all five modes");
    // In the manual DAC-hold case the raw path preserves a DC value, while
    // the AC-coupled path settles to zero. Do not change the core's DAC latch.
    for (unsigned mode=0;mode<5;mode++) for (unsigned policy=0;policy<=1;policy++) {
        assert(paula_probe_init(names[mode],std::strlen(names[mode])+1));
        paula_live_init(); paula_live_analog_configure(policy);
        paula_live_filter_configure(PAULA_LED_OFF);
        paula_live_write(kReg_AUDxPER(1),1000);
        paula_live_write(kReg_AUDxVOL(1),64);
        paula_live_write(kReg_AUDxDAT(1),0x2020);
        float l[512],r[512];
        for (unsigned i=0;i<94;++i) paula_live_render(l,r,512);
        for (unsigned i=0;i<512;++i) {
            assert(l[i]==0);
            if (policy==PAULA_ANALOG_RAW) assert(std::abs(r[i]-.25f)<.001f);
            else assert(std::abs(r[i])<1e-6f);
        }
    }
    puts("Manual held DAC: raw DC preserved, A1200 DC rejected in all five modes");
    // Steady-state spectral response of the actual 48kHz filter, independent
    // right channel. 48k frames allow integer-frequency test tones.
    for (unsigned freq: {100u,1000u,3090u,6000u,10000u,16000u}) {
        PaulaLedFilter f; f.configure(PAULA_LED_ON);
        double in=0,out=0;
        for (unsigned i=0;i<96000;i++) {
            float l=std::sin(2.0*3.141592653589793*freq*i/48000.0),r=0;
            const float x=l; f.process(l,r); assert(r==0);
            if (i>=48000) { in+=x*x; out+=l*l; }
        }
        const double db=10*std::log10(out/in);
        const double w=std::tan(3.141592653589793*freq/48000.0)/std::tan(3.141592653589793*3090.532904/48000.0);
        const double expected=-10*std::log10((1-w*w)*(1-w*w)+w*w/(0.6602252918*0.6602252918));
        assert(std::abs(db-expected)<0.01);
        if (PM_DEFAULT==paula_mixer_pack(100,100,0,0)) printf("LED filter %u Hz: %.3f dB\n",freq,db);
    }
    assert(!paula_probe_init_mixer("invalid",8,42,101));
    assert(paula_probe_get(PM_DEFAULTS)==((PM_DEFAULT & ~0x3fffu)|42u|(100u<<7)));
    printf("Build default %s: all startup modes, malformed properties, PCM/read/IRQ equivalence and runtime overrides passed\n",
           paula_mixer_reconstruction_name(PM_DEFAULT));
}
