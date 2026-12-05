// Host-only integration test for startup configuration and the live renderer.
// The only mocked parts are Chip RAM reads, cache lookahead and cache misses.
// See test_startup_overlay.sh for a five-default build matrix.
#include "paula.h"
#include "paula_live.h"
#include "paula_probe.h"
#include "paula_mirror.h"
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
        paula_live_init();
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
    printf("Build default %s: all startup modes, malformed properties, PCM/read/IRQ equivalence and runtime overrides passed\n",
           paula_mixer_reconstruction_name(PM_DEFAULT));
}
