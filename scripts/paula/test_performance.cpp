// Host bit-equivalence and timing harness. Baseline and optimized builds
// run in separate processes to avoid class layout and symbol collisions.
#define main previous_main
#include "test_interpolation.cpp"
#undef main
#include <chrono>
#include <cstring>
#include <cstdlib>

template<typename T> static void emit(const std::vector<T>& v) {
    uint32_t n=uint32_t(v.size());
    fwrite(&n,sizeof(n),1,stdout);
    fwrite(v.data(),sizeof(T),v.size(),stdout);
}
static void dump(const Result& r, bool timingOnly) {
    if (!timingOnly) { emit(r.l); emit(r.r); }
    emit(r.reads); emit(r.irqs); emit(r.reloads);
}
static Result changes(int m) {
    Paula p;
    p.setReadByteCallback(sample); p.setInterruptCallback(irq);
    p.setInterpolation(static_cast<Paula::Interp>(m));
    reads.clear();irqs.clear();reloads.clear();
    Result r; r.l.resize(16000); r.r.resize(16000);
    for(int i=0;i<16000;++i) {
        if(i==1000) {
            for(int ch=0;ch<4;++ch) {
                p.writeRegister16(kReg_AUDxLCL(ch),0x800+ch*0x800);
                p.writeRegister16(kReg_AUDxLEN(ch),240);
                p.writeRegister16(kReg_AUDxPER(ch),50+ch*100);
                p.writeRegister16(kReg_AUDxVOL(ch),32);
            }
            p.writeRegister16(kReg_DMACON,0x820f);
        }
        if(i==2000) p.writeRegister16(kReg_DMACON,0x000e);
        if(i==4000) p.writeRegister16(kReg_DMACON,0x800e);
        if(i==5000) p.setClockHz(3579545.0);
        if(i==6000) p.setClockHz(3546895.0);
        if(i==7000) p.writeRegister16(kReg_AUDxPER(0),0);
        if(i==7010) p.writeRegister16(kReg_AUDxPER(0),160);
        if(i==9000) p.setChannelMuted(1,true);
        if(i==9500) p.setChannelMuted(1,false);
        if(i==10000) p.setInterpolation(static_cast<Paula::Interp>((m+1)%5));
        if(i==11000) p.reset();
        p.render(&r.l[i],&r.r[i],1,i>=3000&&i<3500?44100.0:48000.0);
    }
    r.reads=reads; r.irqs=irqs; r.reloads=reloads; return r;
}
static uint8_t bench_sample(uint32_t a) { return uint8_t((a*59u)^0x93u); }
static void bench_irq(uint16_t) {}
static void bench(int mode, bool active) {
    constexpr unsigned frames=480000;
    double times[3];
    volatile float sink=0;
    for(auto& elapsed:times) {
        Paula p; p.setReadByteCallback(bench_sample);
        // Also initialize this callback when benchmarking older baselines.
        p.setInterruptCallback(bench_irq);
        p.setInterpolation(static_cast<Paula::Interp>(mode));
        if(active) {
            for(int ch=0;ch<4;++ch) {
                p.writeRegister16(kReg_AUDxLCL(ch),0x800+ch*0x800);
                p.writeRegister16(kReg_AUDxLEN(ch),240);
                p.writeRegister16(kReg_AUDxPER(ch),160+ch*20);
                p.writeRegister16(kReg_AUDxVOL(ch),32);
            }
            p.writeRegister16(kReg_DMACON,0x820f);
        }
        float l=0,r=0;
        auto start=std::chrono::steady_clock::now();
        for(unsigned i=0;i<frames;++i) {
            p.render(&l,&r,1,48000);
            sink=l+r;
        }
        elapsed=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/frames;
    }
    if(times[0]>times[1]) std::swap(times[0],times[1]);
    if(times[1]>times[2]) std::swap(times[1],times[2]);
    if(times[0]>times[1]) std::swap(times[0],times[1]);
    printf("%s mode %d: %.1f ns/frame (median of 3)\n",active?"active":"idle",mode,times[1]);
    (void)sink;
}
int main(int argc,char** argv) {
    if(argc==2 && !strcmp(argv[1],"bench")) {
        bench(0,false);
        for(int m=0;m<5;++m) bench(m,true);
        return 0;
    }
    const bool timingOnly=argc==2 && !strcmp(argv[1],"--timing-only");
    for(bool ahi:{false,true}) for(int m=0;m<6;++m) dump(run(m,ahi),timingOnly);
    for(int m=0;m<5;++m) dump(changes(m),timingOnly);
}
