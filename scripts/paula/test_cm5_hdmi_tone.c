#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "hdmi_audio_tone.h"
#include "hdmi_audio_runtime.h"

#ifdef CM5_PAULA_HDMI
#include "paula_probe.h"
static uint32_t probe[PAULA_PROBE_WORDS];
uint32_t paula_probe_get(unsigned index) { return probe[index]; }
void paula_probe_set(unsigned index, uint32_t value) { probe[index]=value; }
#endif

#define CORE UINT64_C(0x107c701400)
#define MAI UINT64_C(0x107c720010)
#define RAM UINT64_C(0x107c703890)
#define CFG (CORE+0xc4)
#define STAT (CORE+0xcc)
struct reg { uint64_t addr; uint32_t value; int writable; };
static const struct reg initial[]={
    {0x107c410000,0x07174001,0},{CORE+0xe8,0xcb00b,0},
    {0x107c410018,0x00040438,0},{CORE+0x114,0,0},
    {0x107c700008,0,0},{0x107c720044,0x80010000,0},
    {CORE+0xec,0x0058c780,0},{CORE+0xf0,0x0094002c,0},
    {CORE+0xf4,0x05000438,0},{CORE+0xf8,0x24,0},
    {CORE+0x18c,4,0},{CORE+0x1e4,0x290,0},
    {0x107c701d1c,0x2036,0},{0x107c701d2c,0x407,0},{0x107c702018,0x98100000,0},
    {CFG,0x10014,1},{MAI,0x420,1},{MAI+4,0x00808081,1},
    {MAI+8,0,1},{MAI+16,0,1},{CORE+0xa4,0,1},{CORE+0xa8,0,1},
    {CORE+0xc0,0,1},{CORE+0xd0,0xc000000,1},{CORE+0xd4,0,1},{CORE+0xd8,0,1},
    {RAM,0x111,1},{RAM+4,0x222,1},{RAM+8,3,1},{RAM+12,4,1},{RAM+16,5,1},
    {RAM+20,6,1},{RAM+24,7,1},{RAM+28,8,1},{RAM+32,9,1}
};
struct mock {struct reg r[sizeof initial/sizeof initial[0]]; uint64_t t;
    unsigned writes, samples, result, frames, mode;
    unsigned nonzero[3][2], words, waits, partial, ctl_reads;
    unsigned continuous, raw, block, bad_read, stuck_slot;
    unsigned runtime, drift, drift_seen, restored_skipped, elapsed_ms, refresh_hz, width, height, clock_khz;
    unsigned runtime_nonzero[18][2];
    uint32_t first[8];};
static struct reg *find(struct mock *m,uint64_t a) {
    for(unsigned i=0;i<sizeof initial/sizeof initial[0];i++) if(m->r[i].addr==a)return &m->r[i];
    assert(0); return 0;
}
static uint32_t read(void *ctx,uint64_t a) {
    struct mock *m=ctx;
    assert(a!=MAI+12);
    if (m->drift && m->samples>=600000u && a==CORE+0xec) {
        m->drift_seen=1;
        return m->drift==2u?0x0210c780u:m->drift==3u?0x0058c780u:0;
    }
    if(a==STAT) {
        if(m->mode==2 || m->stuck_slot) return 0x14;
        if(m->mode==4) return 0x04;
        return find(m,CFG)->value&0x14;
    }
    if(a==MAI && (find(m,a)->value&8)) {
        m->ctl_reads++;
        if(m->bad_read) return UINT32_MAX;
        if(m->block || (m->mode==5 && (m->ctl_reads%3u==2u))) return 0x3828;
    }
    if(a==MAI && m->mode==3 && (find(m,a)->value&8))return 0x3828;
    if(a==MAI && !(find(m,a)->value&8)) return find(m,a)->value|0x400u;
    return find(m,a)->value;
}
static void write(void *ctx,uint64_t a,uint32_t v) {
    struct mock *m=ctx; m->writes++;
    assert(!m->drift_seen); /* never restore into a changed video mode */
    if(a==MAI+12) {
        if(m->samples<8u) m->first[m->samples]=v;
        if(m->raw) { m->samples++; return; }
        if(m->runtime) {
            unsigned frame=m->samples/2u, channel=m->samples%2u;
            uint32_t pcm=v&0x0ffffff0u;
            if(frame<5u*CM5_RUNTIME_RATE || frame>=95u*CM5_RUNTIME_RATE)
                assert(pcm==0);
            else {
                unsigned segment=(frame-5u*CM5_RUNTIME_RATE)/(5u*CM5_RUNTIME_RATE);
                assert(segment<18u);
                if ((segment%3u==0u && channel==1u) ||
                    (segment%3u==1u && channel==0u)) assert(pcm==0);
                if(pcm) m->runtime_nonzero[segment][channel]++;
            }
            m->samples++;
            return;
        }
        unsigned frame=m->samples/2u, channel=m->samples%2u;
        uint32_t pcm=v&0x0ffffff0u;
        if(frame<240000u || (m->continuous && frame>=960000u)) assert(pcm==0);
        else {
            unsigned segment=(frame-240000u)/(m->continuous?240000u:48000u);
            assert(segment<3u);
            if((segment==0u&&channel==1u)||(segment==1u&&channel==0u))
                assert(pcm==0);
            if(pcm) m->nonzero[segment][channel]++;
        }
        m->samples++; return;
    }
    struct reg *r=find(m,a); assert(r->writable);
    r->value=v;
}
static uint64_t ticks(void *ctx) {
    struct mock *m=ctx;
    m->t++;
    if (m->runtime) {
        uint64_t paced=(uint64_t)m->samples*1000000u/(2u*CM5_RUNTIME_RATE);
        if(m->t<paced) m->t=paced;
    }
    return m->t;
}
static void report(void *ctx,const char *s,uint32_t v) {
    struct mock *m=ctx;
    if(!strcmp(s,"FRAMES"))m->frames=v;
    if(!strcmp(s,"RESULT"))m->result=v;
    if(!strcmp(s,"WORDS"))m->words=v;
    if(!strcmp(s,"FIFO_WAITS"))m->waits=v;
    if(!strcmp(s,"PARTIAL_FRAME"))m->partial=v;
    if(!strcmp(s,"RESTORE_SKIPPED"))m->restored_skipped=v;
    if(!strcmp(s,"ELAPSED_MS"))m->elapsed_ms=v;
    if(!strcmp(s,"MODE_REFRESH_HZ"))m->refresh_hz=v;
    if(!strcmp(s,"MODE_WIDTH"))m->width=v;
    if(!strcmp(s,"MODE_HEIGHT"))m->height=v;
    if(!strcmp(s,"MODE_TMDS_KHZ"))m->clock_khz=v;
}
static void assert_restored(struct mock *m) {
    for(unsigned i=0;i<sizeof initial/sizeof initial[0];i++)
        if(initial[i].writable&&initial[i].addr!=MAI)
            assert(m->r[i].value==initial[i].value);
    assert(find(m,MAI)->value==(0x420u&0x31f8u));
}
static uint32_t payload(uint32_t w) {return (w>>4)&0xffffffu;}
static void check_parity(uint32_t w) {
    unsigned parity=0;
    for(unsigned bit=4;bit<32;bit++) parity^=(w>>bit)&1u;
    assert(!parity);
}
static void test_backend(void) {
    struct mock m={.raw=1}; memcpy(m.r,initial,sizeof initial);
    struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
    struct cm5_pcm pcm={0};
    assert(cm5_pcm_submit(&pcm,0,0)==CM5_PCM_FAULT);
    assert(cm5_pcm_open(&pcm,&io));
    unsigned writes=m.writes;
    assert(!cm5_pcm_open(&pcm,&io) && m.writes==writes);
    assert(cm5_pcm_submit(&pcm,0,0)==CM5_PCM_FAULT);
    assert(cm5_pcm_start(&pcm) && !cm5_pcm_start(&pcm));
    m.block=1;
    assert(cm5_pcm_submit(&pcm,1,2)==CM5_PCM_WAIT && m.samples==0);
    m.block=0; m.mode=5; m.ctl_reads=0;
    assert(cm5_pcm_submit(&pcm,INT32_MAX,INT32_MIN)==CM5_PCM_WAIT);
    assert(pcm.right_pending && pcm.frames==0 && pcm.words==1 && m.samples==1);
    m.block=1;
    assert(cm5_pcm_submit(&pcm,INT32_MAX,INT32_MIN)==CM5_PCM_WAIT && m.samples==1);
    m.block=0; m.mode=0;
    assert(cm5_pcm_submit(&pcm,INT32_MAX,INT32_MIN)==CM5_PCM_OK);
    assert(pcm.frames==1 && pcm.words==2 && !pcm.right_pending);
    assert(payload(m.first[0])==0x7fffff && payload(m.first[1])==0x800000);
    assert((m.first[0]&15u)==15u && (m.first[1]&15u)==15u);
    check_parity(m.first[0]); check_parity(m.first[1]);
    assert(cm5_pcm_submit(&pcm,-1,1)==CM5_PCM_OK);
    assert(payload(m.first[2])==0xffffff && payload(m.first[3])==1);
    assert((m.first[2]&15u)==0 && (m.first[3]&15u)==0);
    check_parity(m.first[2]); check_parity(m.first[3]);
    for(unsigned i=2;i<192;i++) assert(cm5_pcm_submit(&pcm,0,0)==CM5_PCM_OK);
    assert(pcm.phase==0 && pcm.frames==192);
    m.mode=5; m.ctl_reads=0;
    assert(cm5_pcm_submit(&pcm,0,0)==CM5_PCM_WAIT && pcm.right_pending);
    m.bad_read=1;
    assert(cm5_pcm_submit(&pcm,0,0)==CM5_PCM_FAULT && pcm.fault);
    m.bad_read=0;
    assert(cm5_pcm_submit(&pcm,0,0)==CM5_PCM_FAULT);
    assert(cm5_pcm_close(&pcm));
    assert_restored(&m);
    assert(!cm5_pcm_close(&pcm));
    assert(cm5_pcm_open(&pcm,&io) && pcm.frames==0 && !pcm.right_pending);
    assert(cm5_pcm_start(&pcm));
    m.stuck_slot=1;
    assert(!cm5_pcm_close(&pcm));
    assert((find(&m,CFG)->value&16u)==0);
    puts("PCM API: backpressure, partial stereo, saturation, parity, phase, fault, reopen, restore timeout passed");
}
/* Independent CM5-E2: exercise the exact source-derived mode signatures,
 * runtime drift, all video-control bits and no-write preflight failures. */
static void test_modes(void) {
    const uint64_t vid=UINT64_C(0x107c720044);
    const uint32_t horza[]={0x0058c780u,0x0210c780u};
    const uint32_t colors[]={4u,0x200u};
    const uint32_t controls[]={1u<<30,1u<<29,1u<<23};
    for(unsigned h=0;h<2;h++) for(unsigned c=0;c<2;c++) {
        for(unsigned bits=0;bits<16;bits++) {
            struct mock m={.raw=1}; memcpy(m.r,initial,sizeof initial);
            struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
            struct cm5_pcm pcm={0};
            uint32_t value=0x80010000u;
            for(unsigned b=0;b<3;b++)
                if(bits&(1u<<b)) value|=controls[b];
            if(bits&8u) value|=1u<<19;
            find(&m,CORE+0xec)->value=horza[h];
            find(&m,CORE+0x18c)->value=colors[c];
            find(&m,vid)->value=value;
            if(!c && bits) {
                assert(!cm5_pcm_open(&pcm,&io) && !m.writes);
                continue;
            }
            assert(cm5_pcm_open(&pcm,&io));
            assert(m.refresh_hz==(h?50u:60u));
            assert(cm5_pcm_start(&pcm) && cm5_pcm_session_matches(&pcm));
            assert(find(&m,CORE+0xd0)->value==((1u<<24)|6144u));
            assert(find(&m,CORE+0xd4)->value==148500u);
            assert(find(&m,CORE+0xd8)->value==148500u);
            unsigned writes=m.writes;
            for(unsigned b=0;b<32;b++) {
                find(&m,vid)->value=value^(1u<<b);
                assert(cm5_pcm_session_matches(&pcm)==(b==19u));
            }
            find(&m,vid)->value=value;
            find(&m,CORE+0xec)->value=horza[!h];
            assert(!cm5_pcm_session_matches(&pcm));
            find(&m,CORE+0xec)->value=horza[h];
            find(&m,CORE+0x18c)->value=colors[!c];
            assert(!cm5_pcm_session_matches(&pcm));
            find(&m,CORE+0x18c)->value=colors[c];
            assert(cm5_pcm_session_matches(&pcm) && m.writes==writes);
            assert(cm5_pcm_submit(&pcm,1,-1)==CM5_PCM_OK);
            assert(cm5_pcm_close(&pcm));
            assert_restored(&m);
        }
    }
    const struct {uint64_t addr; uint32_t value;} rejected[]={
        {CORE+0xec,0x0210c781u}, {CORE+0xec,UINT32_MAX},
        {CORE+0x18c,5u}, {CORE+0x18c,0x205u},
        {UINT64_C(0x107c720044),0x08010000u},
        {CORE+0xe8,1u}, {UINT64_C(0x107c410000),0},
        {UINT64_C(0x107c700008),8u},
        {CORE+0xf0,0x0094002du}, {CORE+0xf4,0x05000439u},
        {CORE+0xf8,0x25u}, {CORE+0x1e4,1u},
        {UINT64_C(0x107c701d1c),0x2037u},
        {UINT64_C(0x107c701d2c),0x406u},
        {UINT64_C(0x107c702018),0x98100001u}
    };
    for(unsigned h=0;h<2;h++) for(unsigned c=0;c<2;c++)
        for(unsigned i=0;i<sizeof rejected/sizeof rejected[0];i++) {
            struct mock m={.raw=1}; memcpy(m.r,initial,sizeof initial);
            struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
            struct cm5_pcm pcm={0};
            find(&m,CORE+0xec)->value=horza[h];
            find(&m,CORE+0x18c)->value=colors[c];
            find(&m,rejected[i].addr)->value=rejected[i].value;
            assert(!cm5_pcm_open(&pcm,&io) && !m.writes);
        }
    puts("CM5-E2: 1080p50/60, firmware/modeset, fixed CTS/N, runtime drift and fail-closed preflight passed");
}
/* CM5-P6 hardware failure: bit 19 remains set at session reopen.
 * Exercise repeated open/start/play/close with the exact observed word,
 * including both directions of the already permitted runtime transition. */
static void test_warm_reopen(void) {
    const uint64_t vid=UINT64_C(0x107c720044);
    struct mock m={.raw=1}; memcpy(m.r,initial,sizeof initial);
    struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
    struct cm5_pcm pcm={0};
    find(&m,CORE+0x18c)->value=0x200u;
    for(unsigned cycle=0;cycle<6;cycle++) {
        const uint32_t word=cycle?0xc0090000u:0xc0010000u;
        find(&m,vid)->value=word;
        unsigned writes=m.writes;
        /* An unrelated polarity change must still reject before writes. */
        find(&m,vid)->value=word^(1u<<27);
        assert(!cm5_pcm_open(&pcm,&io) && m.writes==writes);
        find(&m,vid)->value=word;
        assert(cm5_pcm_open(&pcm,&io) && cm5_pcm_start(&pcm));
        assert(cm5_pcm_session_matches(&pcm));
        find(&m,vid)->value=word^(1u<<19);
        assert(cm5_pcm_session_matches(&pcm));
        assert(cm5_pcm_submit(&pcm,1,-1)==CM5_PCM_OK);
        assert(cm5_pcm_close(&pcm));
        assert_restored(&m);
    }
    puts("CM5-P6.1: exact warm-reset HDMI readback and six session reopens passed");
}

/* Independent upstream timing fixtures; calculate the PLL signature
 * and timing words rather than reusing the backend lookup table. */
static void test_general_modes(void) {
    static const unsigned timings[][12]={
        {640, 480, 50, 25200000, 160, 96, 64, 10, 2, 33, 0, 0},
        {640, 480, 60, 25175000, 16, 96, 48, 10, 2, 33, 0, 0},
        {800, 600, 50, 33000000, 40, 128, 88, 1, 4, 20, 1, 1},
        {800, 600, 60, 40000000, 40, 128, 88, 1, 4, 23, 1, 1},
        {1024, 768, 50, 54000000, 24, 136, 160, 3, 6, 27, 0, 0},
        {1024, 768, 60, 65000000, 24, 136, 160, 3, 6, 29, 0, 0},
        {1280, 720, 50, 74250000, 440, 40, 220, 5, 5, 20, 1, 1},
        {1280, 720, 60, 74250000, 110, 40, 220, 5, 5, 20, 1, 1},
        {1280, 800, 50, 59250000, 48, 32, 80, 3, 6, 14, 1, 0},
        {1280, 800, 60, 71000000, 48, 32, 80, 3, 6, 14, 1, 0},
        {1280, 1024, 50, 90000000, 48, 112, 248, 1, 3, 38, 1, 1},
        {1280, 1024, 60, 108000000, 48, 112, 248, 1, 3, 38, 1, 1},
        {1360, 768, 50, 71250000, 64, 112, 256, 3, 6, 18, 1, 1},
        {1360, 768, 60, 85500000, 64, 112, 256, 3, 6, 18, 1, 1},
        {1366, 768, 50, 60250000, 48, 32, 80, 3, 5, 14, 1, 0},
        {1366, 768, 60, 72000000, 48, 32, 80, 3, 5, 14, 1, 0},
        {1440, 900, 50, 88750000, 80, 152, 232, 3, 6, 25, 0, 1},
        {1440, 900, 60, 106500000, 80, 152, 232, 3, 6, 25, 0, 1},
        {1600, 900, 50, 90000000, 24, 80, 96, 1, 3, 96, 1, 1},
        {1600, 900, 60, 108000000, 24, 80, 96, 1, 3, 96, 1, 1},
        {1680, 1050, 50, 99250000, 48, 32, 80, 3, 6, 21, 1, 0},
        {1680, 1050, 60, 119000000, 48, 32, 80, 3, 6, 21, 1, 0},
        {1920, 1080, 50, 148500000, 528, 44, 148, 4, 5, 36, 1, 1},
        {1920, 1080, 60, 148500000, 88, 44, 148, 4, 5, 36, 1, 1},
        {1920, 1200, 50, 128500000, 48, 32, 80, 3, 6, 26, 1, 0},
        {1920, 1200, 60, 154000000, 48, 32, 80, 3, 6, 26, 1, 0},
    };
    for(unsigned i=0;i<sizeof timings/sizeof timings[0];i++) {
        const unsigned *t=timings[i];
        unsigned w=t[0],h=t[1],refresh=t[2],pclk=t[3];
        const uint64_t lane=(uint64_t)pclk*10u;
        unsigned lo=(8000000000ULL+lane-1)/lane;
        unsigned hi=(12000000000ULL-1)/lane;
        unsigned div=(lo+hi)/2;
        uint32_t rm=0x80000000u|(uint32_t)((lane*div*(1ULL<<21))/54000000u);
        uint32_t horza=t[4]*65536u+t[11]*32768u+t[10]*16384u+w;
        uint32_t verta=t[8]*16777216u+t[7]*65536u+h;
        /* Independent fixture: upstream sets inversion bits when the
         * corresponding sync polarity is negative. */
        uint32_t polarity=(t[11]?0u:0x10000000u)|(t[10]?0u:0x08000000u);
        uint32_t vid=0xe0810000u|polarity;
        for(unsigned vfp=0;vfp<2;vfp++) {
            struct mock m={.raw=1}; memcpy(m.r,initial,sizeof initial);
            struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
            struct cm5_pcm pcm={0};
            find(&m,CORE+0xec)->value=horza;
            find(&m,CORE+0xf0)->value=t[6]*65536u+t[5];
            find(&m,CORE+0xf4)->value=vfp?verta:verta&~0x007f0000u;
            find(&m,CORE+0xf8)->value=t[9];
            find(&m,0x107c701d2c)->value=1024u+div;
            find(&m,0x107c702018)->value=rm;
            find(&m,0x107c410018)->value=t[7]*65536u+h;
            find(&m,CORE+0x18c)->value=0x200u;
            find(&m,0x107c720044)->value=vid;
            /* Both polarity flip directions must fail before any writes. */
            for(unsigned bit=27;bit<=28;bit++) {
                find(&m,0x107c720044)->value=vid^(1u<<bit);
                assert(!cm5_pcm_open(&pcm,&io) && !m.writes);
            }
            find(&m,0x107c720044)->value=vid;
            /* Incompatible single-field values must never write anything. */
            const uint64_t addr[]={CORE+0xec,CORE+0xf0,CORE+0xf4,CORE+0xf8,
                                   0x107c701d2c,0x107c702018};
            for(unsigned j=0;j<6;j++) {
                struct reg *r=find(&m,addr[j]); uint32_t old=r->value;
                r->value=UINT32_MAX;
                assert(!cm5_pcm_open(&pcm,&io) && !m.writes);
                r->value=old;
            }
            if(h!=1080) {
                find(&m,CORE+0x114)->value=1;
                assert(!cm5_pcm_open(&pcm,&io) && !m.writes);
                find(&m,CORE+0x114)->value=0;
                find(&m,0x107c410018)->value=0;
                assert(!cm5_pcm_open(&pcm,&io) && !m.writes);
                find(&m,0x107c410018)->value=t[7]*65536u+h;
                find(&m,CORE+0x18c)->value=4;
                find(&m,0x107c720044)->value=0x80010000u;
                assert(!cm5_pcm_open(&pcm,&io) && !m.writes);
                find(&m,CORE+0x18c)->value=0x200u;
                find(&m,0x107c720044)->value=vid;
            }
            /* Exact CM5 hardware readback at 1280x800p60: reset and
             * CLRRGB bits cleared, negative VSync remains set. */
            if(w==1280 && h==800 && refresh==60) {
                vid=0xd0010000u;
                find(&m,0x107c720044)->value=vid;
            }
            assert(cm5_pcm_open(&pcm,&io));
            assert(m.width==w && m.height==h && m.refresh_hz==refresh && m.clock_khz==pclk/1000u);
            assert(find(&m,CORE+0xd0)->value==((1u<<24)|6144u));
            assert(find(&m,CORE+0xd4)->value==pclk/1000u);
            assert(find(&m,CORE+0xd8)->value==pclk/1000u);
            assert(cm5_pcm_start(&pcm) && cm5_pcm_session_matches(&pcm));
            unsigned writes=m.writes;
            for(unsigned bit=27;bit<=28;bit++) {
                find(&m,0x107c720044)->value=vid^(1u<<bit);
                assert(!cm5_pcm_session_matches(&pcm));
            }
            find(&m,0x107c720044)->value=vid;
            for(unsigned j=0;j<6;j++) {
                struct reg *r=find(&m,addr[j]); uint32_t old=r->value;
                r->value^=1u;
                assert(!cm5_pcm_session_matches(&pcm));
                r->value=old;
            }
            /* A 50/60 pair can share all timing words and differ only
             * in PLL setup (1280x800 is one example). Runtime must not
             * silently switch even to a second supported clock. */
            if(w==1280 && h==800) {
                find(&m,0x107c701d2c)->value=refresh==50?0x40eu:0x411u;
                find(&m,0x107c702018)->value=refresh==50?0x97025ed0u:0x9750e38eu;
                assert(!cm5_pcm_session_matches(&pcm));
                find(&m,0x107c701d2c)->value=1024u+div;
                find(&m,0x107c702018)->value=rm;
            }
            assert(cm5_pcm_session_matches(&pcm) && m.writes==writes);
            assert(cm5_pcm_submit(&pcm,1,-1)==CM5_PCM_OK);
            assert(cm5_pcm_close(&pcm)); assert_restored(&m);
        }
    }
    puts("CM5-E3: 26 source modes, sync polarities, 1280x800 hardware readback, PLL/ACR and drift checks passed");
}
#ifdef CM5_PAULA_HDMI
static void test_guard_trace(void) {
    struct mock m={.raw=1}; memcpy(m.r,initial,sizeof initial);
    struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
    struct cm5_pcm pcm={0};
    memset(probe,0,sizeof probe);
    find(&m,CORE+0xec)->value=0x0210c780u;
    find(&m,CORE+0x18c)->value=0x200u;
    find(&m,0x107c720044)->value=0xe0810000u;
    assert(cm5_pcm_open(&pcm,&io) && cm5_pcm_start(&pcm));
    assert(cm5_pcm_session_matches(&pcm) && !probe[PP_DMA_SYNC_GROUPS]);
    find(&m,CORE+0xec)->value=0x0058c780u;
    assert(!cm5_pcm_session_matches(&pcm));
    assert(probe[PP_DMA_SYNC_GROUPS]==(uint32_t)(CORE+0xec));
    assert(probe[PP_DMA_SYNC_CHANNELS]==0x0058c780u);
    assert(probe[PP_AUDIT_WRITES]==0x0210c780u);
    assert(probe[PP_AUDIT_BYTES]==UINT32_MAX);
    find(&m,0x107c720044)->value=0;
    assert(!cm5_pcm_session_matches(&pcm));
    assert(probe[PP_DMA_SYNC_GROUPS]==(uint32_t)(CORE+0xec));
    puts("CM5-E2: live first-failure trace preserves selected mode and first mismatch");
}
#endif

static void test_gate(void) {
    struct cm5_runtime_gate g={0};
    assert(!cm5_runtime_ready(&g) && !cm5_runtime_go(&g) && !cm5_runtime_take(&g));
    assert(cm5_runtime_request(&g) && !cm5_runtime_request(&g));
    assert(!cm5_runtime_go(&g));
    assert(cm5_runtime_ready(&g) && !cm5_runtime_take(&g));
    assert(cm5_runtime_go(&g) && !cm5_runtime_go(&g));
    assert(cm5_runtime_take(&g) && !cm5_runtime_take(&g));
    cm5_runtime_cancel(&g);
    assert(cm5_runtime_state(&g)==CM5_RT_RUNNING);
    assert(cm5_runtime_finish(&g) && !cm5_runtime_request(&g));
    assert(!cm5_runtime_go(&g) && !cm5_runtime_take(&g));
    for(unsigned phase=0;phase<4;phase++) {
        struct cm5_runtime_gate c={0};
        if(phase>0) assert(cm5_runtime_request(&c));
        if(phase>1) assert(cm5_runtime_ready(&c));
        if(phase>2) assert(cm5_runtime_go(&c));
        cm5_runtime_cancel(&c);
        assert(cm5_runtime_state(&c)==CM5_RT_CANCELLED);
        assert(!cm5_runtime_ready(&c) && !cm5_runtime_go(&c) &&
               !cm5_runtime_take(&c) && !cm5_runtime_request(&c));
    }
    puts("CM5-C4 gate: one-shot startup, cancellation, late-worker and duplicate launch rejection passed");
}

static void test_runtime(void) {
    for(unsigned mode=0;mode<8;mode++) {
        struct mock m={.runtime=1};
        memcpy(m.r,initial,sizeof initial);
        if(mode==1) m.mode=5; /* intermittent backpressure */
        if(mode==2) m.drift=1;
        if(mode==3) m.mode=3; /* no progress */
        if(mode==4) find(&m,CORE+0xec)->value=0;
        if(mode==5) m.drift=2; /* 60 -> supported 50 still loses ownership */
        if(mode>=6) {
            find(&m,CORE+0xec)->value=0x0210c780u;
            find(&m,CORE+0x18c)->value=0x200u;
            find(&m,0x107c720044)->value=0xe0810000u;
            if(mode==6) m.drift=3; /* 50 -> supported 60 */
        }
        struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
        unsigned result=cm5_runtime_pcm_test(&io);
        if(mode<=1 || mode==7) {
            assert(!result && !m.result && !m.partial && !m.restored_skipped);
            assert(m.frames==CM5_RUNTIME_FRAMES && m.samples==2u*m.frames && m.words==m.samples);
            assert(m.elapsed_ms>=95999u && m.elapsed_ms<=96001u);
            for(unsigned segment=0;segment<18;segment++) {
                assert((m.runtime_nonzero[segment][0]!=0)==(segment%3u!=1u));
                assert((m.runtime_nonzero[segment][1]!=0)==(segment%3u!=0u));
            }
            if(mode==1) assert(m.waits>0);
            assert_restored(&m);
        }
        if(mode==2 || mode==5 || mode==6) assert(result==6u && m.drift_seen && m.restored_skipped && m.frames<CM5_RUNTIME_FRAMES);
        if(mode==3) { assert(result==3u && !m.frames && !m.restored_skipped); assert_restored(&m); }
        if(mode==4) assert(result==7u && !m.writes);
    }
    puts("CM5-C4 runtime: 96 s pacing, six stereo cycles, FIFO waits, mode drift, timeout and restore passed");
}

int main(void) {
    for(unsigned mode=0;mode<4;mode++){
        struct mock m={.mode=mode};memcpy(m.r,initial,sizeof initial);
        if(mode==1)find(&m,CORE+0xec)->value=0;
        struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
        bcm2712_hdmi_audio_tone(&io);
        if(mode==0){
            assert(m.frames==384000&&m.samples==768000&&m.result==0);
            assert(m.nonzero[0][0]&&m.nonzero[1][1]&&
                   m.nonzero[2][0]&&m.nonzero[2][1]);
            assert(!m.nonzero[0][1]&&!m.nonzero[1][0]);
        }
        if(mode==1){assert(m.writes==0);}
        if(mode==2){assert(m.writes==2&&m.samples==0);}
        if(mode==3){assert(m.frames==0&&m.result==3&&m.samples==0);}
        if(mode!=1){
            for(unsigned i=0;i<sizeof initial/sizeof initial[0];i++)
                if(initial[i].writable&&initial[i].addr!=MAI)
                    assert(m.r[i].value==initial[i].value);
        }
    }
    puts("CM5-C2 tests passed: tone, mode reject, packet timeout, FIFO timeout");
    test_backend();
    for(unsigned mode=0;mode<6;mode++) {
        struct mock m={.mode=mode,.continuous=1}; memcpy(m.r,initial,sizeof initial);
        if(mode==1)find(&m,CORE+0xec)->value=0;
        struct cm5_tone_io io={read,write,ticks,report,&m,1000000u};
        bcm2712_hdmi_audio_pcm_test(&io);
        if(mode==0 || mode==5) {
            assert(m.frames==1008000u && m.words==2016000u && m.samples==m.words);
            assert(m.result==0 && m.partial==0);
            assert(m.nonzero[0][0] && m.nonzero[1][1] &&
                   m.nonzero[2][0] && m.nonzero[2][1]);
            assert(!m.nonzero[0][1] && !m.nonzero[1][0]);
            if(mode==5) assert(m.waits>0);
            assert_restored(&m);
        }
        if(mode==1) assert(m.writes==0);
        if(mode==2) assert(m.writes==2 && m.samples==0);
        if(mode==3) { assert(m.result==3 && !m.samples); assert_restored(&m); }
        if(mode==4) { assert(m.result==1 && !m.samples); assert_restored(&m); }
    }
    puts("CM5-C3 tests passed: 21-second PCM, channel isolation, FIFO waits, reject and timeout cleanup");
    test_modes();
    test_warm_reopen();
    test_general_modes();
#ifdef CM5_PAULA_HDMI
    test_guard_trace();
#endif
    test_gate();
    test_runtime();
}
