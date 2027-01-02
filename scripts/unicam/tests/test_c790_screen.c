/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
typedef uint32_t ULONG;
enum { PAL_MONITOR_ID=0x21000, HIRES_KEY=0x8000 };
#define INVALID_ID UINT32_MAX
struct Screen {struct {int *BitMap;} RastPort; struct {unsigned Modes;} ViewPort; int Width,Height; unsigned Flags;};
struct IntuitionBase {struct Screen *FirstScreen;};
struct GfxBase {int x;};
struct Library {int x;};
static struct IntuitionBase ib,*IntuitionBase;
static struct GfxBase gb,*GfxBase;
static struct Library lib,*cgx;
static int a,b;
static struct Screen wb={{&a},{0},1920,1080,1},pal={{&b},{1},640,256,2},other;
static unsigned fault,held,locks,refs,opened,bars,delays;
static void *OpenLibrary(const char *s,unsigned v)
{
    (void)v;
    if(fault==1 && *s=='g') return NULL;
    ++refs;
    if(*s=='i') return &ib;
    if(*s=='g') return &gb;
    return &lib;
}
static void CloseLibrary(struct Library *l){assert(l && refs && !held);--refs;}
static ULONG LockIBase(unsigned n){assert(!n && !held);held=1;return 7;}
static void UnlockIBase(ULONG n){assert(n==7 && held);held=0;}
static unsigned scenario,switched;
static void Delay(unsigned n){
    assert(!held);delays+=n;
    if(!scenario) return;
    if(scenario==1) ib.FirstScreen=delays<10 || delays>=30?&wb:&pal;
    if(scenario==2) ib.FirstScreen=delays>=10 && delays<14?&pal:&wb;
    if(scenario==3) ib.FirstScreen=delays>=10?&pal:&wb;
    if(scenario==4) ib.FirstScreen=delays>=10 && delays<30?NULL:&wb;
    if(scenario>=6 && scenario<=18) ib.FirstScreen=delays<30 || delays>=80?&wb:&pal;
    if(scenario==16 && delays>=10 && delays<25) ib.FirstScreen=NULL;
    if(scenario==17) ib.FirstScreen=&wb;
    if(scenario==18) ib.FirstScreen=delays%2?&wb:&pal;
    if(scenario>=40 && scenario<=47) {
        const unsigned end=scenario==42?220u:450u;
        ib.FirstScreen=delays<150 || delays>=end?&wb:&pal;
        if(scenario==43 && delays>=200 && delays<205) ib.FirstScreen=NULL;
    }
    if(scenario==5) {
        ib.FirstScreen=delays<10?&wb:&pal;
        pal.Width=640+(delays/6)%2;
    }
}
static void ScreenToFront(struct Screen *s){
    assert(!held && opened);
    if(s==&pal && fault==5) return;
    if(s==&wb && fault==7) return;
    ib.FirstScreen=s;switched=delays;
}
static ULONG cgx_attr(int *p,ULONG t){assert(!held && t==0x80000008u);return p==&a || fault==4;}
static struct Screen *LockPubScreen(const char *s){(void)s;++locks;return &wb;}
static void UnlockPubScreen(const char *s,struct Screen *w){(void)s;assert(w==&wb);--locks;}
static ULONG GetVPModeID(void *v){return v==&pal.ViewPort?(fault==8?INVALID_ID:PAL_MONITOR_ID|HIRES_KEY):0x50010000u;}
static struct Screen *mock_open(void){if(fault==3)return NULL;opened=1;return &pal;}
#define OpenScreenTags(...) mock_open()
static int CloseScreen(struct Screen *s){assert(!held && opened && s==&pal);opened=0;ib.FirstScreen=&wb;return fault!=6;}
#define SetRGB4(...) ((void)0)
#define SetAPen(...) ((void)0)
#define RectFill(...) (++bars)
#define WaitBlit() ((void)0)
#include "../amiga/c790_screen.inc"
#include "../amiga/c790_watch.inc"
#include "../amiga/c790_settle.inc"
#include "../amiga/c790_policy.inc"
#include "../amiga/c790_follow.inc"
static unsigned forbidden;
static void Forbid(void){assert(!forbidden && !held);forbidden=1;}
static void Permit(void){assert(forbidden);forbidden=0;}
#include "../amiga/c790_present.inc"

static unsigned present_fault,present_writes,present_valid,present_seen,present_dual,present_flips;
static uint32_t present_saved[9],present_list[9];
static struct c790_present_image present_image;
static uint32_t present_read(uint32_t addr)
{
    if(addr==C790_HVS_BASE) return present_fault==1?0x2453u:0x2454u;
    if(addr==C790_PRESENT_CTRL) return present_fault==2?0:((1919u<<16)|1079u);
    if(addr==C790_PRESENT_HEAD) {
        if(present_fault==3) return 0x300u;
        if(ib.FirstScreen==&pal && present_fault!=7) {
            present_seen=1;
            if(present_fault==16 && present_flips) return 0x300u;
            return C790_HVS_BLANK_HEAD;
        }
        if(present_seen && present_fault==8) return C790_HVS_BLANK_HEAD;
        return C790_HVS_RTG_HEAD;
    }
    if(addr==C790_PRESENT_STATUS)
        return (present_fault==9 || (present_seen && present_fault==10) ||
                (present_fault==17 && present_flips && ib.FirstScreen==&pal))?0:(delays&63u)<<16;
    if(addr>=C790_PRESENT_BLANK && addr<C790_PRESENT_BLANK+36u) {
        unsigned i=(addr-C790_PRESENT_BLANK)/4u;
        if(i==4 && present_seen && present_valid) present_list[i]=0x1234u;
        if(i==6 && present_seen && present_fault==11) present_list[i]=0x9876u;
        return present_list[i];
    }
    switch(addr-C790_PRESENT_RTG) {
        case 0:return present_fault==4?0x480cc005u:0x480cc007u;
        case 4:return 0;
        case 12:return (1079u<<16)|1919u;
        case 20:return 0;
        case 24:return present_fault==5?0x3b410000u:0x3c000000u;
        case 28:return 7680u;
    }
    assert(!"unapproved register read");return 0;
}
static void present_write(uint32_t addr,uint32_t value)
{
    assert(forbidden && addr>=C790_PRESENT_BLANK && addr<C790_PRESENT_BLANK+36u &&
           !(addr&3u));
    unsigned i=(addr-C790_PRESENT_BLANK)/4u;
    if(present_read(C790_PRESENT_HEAD)==C790_HVS_BLANK_HEAD) {
        assert(present_dual && i==6 && present_valid && ib.FirstScreen==&pal);
        assert(value==((present_flips&1u)?C790_PRESENT_ADDR:C790_PRESENT_ADDR_B));
        ++present_flips;
        ++present_writes;
        if(present_fault==14) return;
        present_list[i]=present_fault==15?0x12345678u:value;
        return;
    }
    assert(present_read(C790_PRESENT_HEAD)==C790_HVS_RTG_HEAD);
    ++present_writes;
    if(present_fault==6 && present_writes==3) return;
    if(!i && value==C790_PRESENT_CTL) {
        assert(present_writes==9 && present_list[8]==C790_PRESENT_END &&
               present_list[6]==C790_PRESENT_ADDR && present_list[7]==present_image.pitch &&
               present_list[1]==((((1080u-present_image.height)/2u)<<16)|((1920u-present_image.width)/2u)) &&
               present_list[3]==(((present_image.height-1u)<<16)|(present_image.width-1u)));
        present_valid=1;
    } else {
        if(!i) {assert(value==C790_PRESENT_END);present_valid=0;}
        else assert(present_list[0]==C790_PRESENT_END);
    }
    if(present_fault==12 && present_writes==10) return;
    present_list[i]=value;
}
static void test_present(void)
{
    const struct c790_present_io io={present_read,present_write,0x3c000000u,0x01000000u};
    static const unsigned rgb[]={7,6,3,2,5,4,1,0};
    for(unsigned i=0;i<C790_PRESENT_BYTES;i+=4u) {
        uint32_t v=c790_present_word(i);
        for(unsigned b=0;b<4;++b) {
            unsigned p=i+b;
            unsigned want=(rgb[(p%1920u)/240u]&(1u<<(p%3u)))?255u:0;
            assert(((v>>(8u*b))&255u)==want);
        }
    }
    static const struct c790_present_image images[]={
        {640,480,1920},{720,576,2160},{720,577,2160},{800,600,2400},{800,601,2400}};
    for(unsigned k=0;k<sizeof(images)/sizeof(images[0]);++k) {
      present_image=images[k];
      for(present_fault=0;present_fault<=13;++present_fault) {
        unsigned safe=0;
        scenario=fault=delays=present_seen=present_valid=present_writes=0;
        ib.FirstScreen=&wb;
        for(unsigned i=0;i<9;++i) present_saved[i]=present_list[i]=i?0xabc00000u+i:C790_PRESENT_END;
        if(present_fault==13) present_saved[0]=present_list[0]=0x480cc007u;
        assert(c790_screen_present(&io,&present_image,&safe)==(present_fault?20:0));
        assert(!held && !forbidden && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(delays<500);
        const int retained=present_fault==8 || present_fault==10 || present_fault==11 || present_fault==12;
        assert(safe==!retained);
        if(safe) {
            assert(!present_valid);
            for(unsigned i=0;i<9;++i) assert(present_list[i]==present_saved[i]);
        }
        if((present_fault>=1 && present_fault<=5) || present_fault==9 || present_fault==13)
            assert(!present_writes);
        if(!present_fault) assert(present_writes==18 && present_seen);
      }
    }
    present_fault=0;
    struct c790_present_state state;
    const struct c790_present_image invalid={720,578,2160};
    present_writes=0;
    assert(!c790_present_begin(&io,&state,&invalid) && !state.touched && !present_writes);
    puts("CM5-U17A: BGR pattern, exact D0/RTG gates, dormant list publication, frame advances, partial rollback, ownership drift and retained-buffer containment passed");
}
static void test_flip(void)
{
    const struct c790_present_io io={present_read,present_write,0x3c000000u,0x01000000u};
    present_image=(struct c790_present_image){720,577,2160};
    for(unsigned test=0;test<6;++test) {
        unsigned safe=0;
        scenario=fault=delays=present_seen=present_valid=present_writes=present_flips=0;
        present_dual=1;
        present_fault=test==0?0:test==1?14:test==2?15:test==3?16:test==4?17:8;
        ib.FirstScreen=&wb;
        for(unsigned i=0;i<9;++i) present_saved[i]=present_list[i]=i?0xabc00000u+i:C790_PRESENT_END;
        assert(c790_screen_flip(&io,&present_image,&safe)==(test?20:0));
        assert(!held && !forbidden && !refs && !locks && !opened);
        assert(safe==(test!=2 && test!=5));
        assert(present_flips==(test==0 || test==5?6u:1u));
        if(safe) {
            assert(!present_valid);
            for(unsigned i=0;i<9;++i) assert(present_saved[i]==present_list[i]);
        }
        if(!test) assert(present_writes==24 && delays>=350 && delays<400);
    }
    present_dual=present_fault=0;
    puts("CM5-U17D: six active pointer-only flips, dropped/unknown readback, ownership drift, frame stall and failed RTG drain passed");
}

static unsigned overlap_case,overlap_calls;
static int overlap_mock(void *context,struct c790_present_watch *w)
{
    assert(context==&overlap_calls && !held && !forbidden && opened &&
           ib.FirstScreen==&pal && delays-switched>=150u && present_valid &&
           present_list[6]==C790_PRESENT_ADDR && present_writes==9);
    ++overlap_calls;
    if(overlap_case==1) return 20; /* capture failure */
    assert(c790_present_watch_sample(w,1,7));
    if(overlap_case!=2) Delay(1); /* HVS frame change */
    if(overlap_case==4) {
        ib.FirstScreen=&other;
        assert(!c790_present_watch_sample(w,1,8));
        ib.FirstScreen=&pal;
        assert(!c790_present_watch_sample(w,1,8)); /* sticky */
        return 0;
    }
    assert(c790_present_watch_sample(w,1,overlap_case==3?7:8));
    assert(c790_present_watch_sample(w,0,8));
    assert(c790_present_watch_proven(w)==(overlap_case!=2 && overlap_case!=3));
    return 0;
}
static void test_overlap(void)
{
    const struct c790_present_io io={present_read,present_write,0x3c000000u,0x01000000u};
    present_image=(struct c790_present_image){720,577,2160};
    for(overlap_case=0;overlap_case<10u;++overlap_case) {
        unsigned safe=0;
        scenario=fault=delays=bars=present_seen=present_valid=present_writes=present_flips=0;
        overlap_calls=0;present_dual=1;present_fault=0;
        ib.FirstScreen=&wb;
        for(unsigned i=0;i<9;++i) present_saved[i]=present_list[i]=i?0xabc00000u+i:C790_PRESENT_END;
        if(overlap_case==5) present_fault=14; /* dropped pointer update */
        if(overlap_case==6) present_fault=15; /* unknown pointer */
        if(overlap_case==7) present_fault=8; /* failed RTG drain */
        if(overlap_case==8) fault=5; /* no native front */
        if(overlap_case==9) present_fault=17; /* stalled scanout after flip */
        assert(c790_screen_overlap(&io,&present_image,&safe,overlap_mock,&overlap_calls)
               ==(overlap_case?20:0));
        assert(overlap_calls==(overlap_case!=8));
        assert(present_flips==(overlap_case==0 || overlap_case==5 || overlap_case==6 ||
                               overlap_case==7 || overlap_case==9));
        assert(safe==(overlap_case!=6 && overlap_case!=7));
        assert(!held && !forbidden && !refs && !locks && !opened && bars==8);
        if(safe)
            for(unsigned i=0;i<9;++i) assert(present_saved[i]==present_list[i]);
        if(!overlap_case) assert(present_writes==19 && delays>=400 && delays<430);
    }
    present_dual=present_fault=fault=0;
    unsigned safe=0;
    const struct c790_present_image invalid={720,576,2160};
    present_writes=0;
    assert(c790_screen_overlap(&io,&invalid,&safe,overlap_mock,&overlap_calls)==20 &&
           safe && !present_writes);
    puts("CM5-U17E: same-screen capture callback, active HVS/CSI evidence, sticky ownership loss, single flip, stall and restoration passed");
}

/* Exercise the source excursion separately from the HVS publication.
 * A failed callback, blank-list mismatch or failed RTG drain cannot
 * authorize the later presentation. No HVS writes are allowed here. */
static unsigned fresh_calls,fresh_fail;
static int capture_mock(void *context)
{
    assert(context==&fresh_calls && ib.FirstScreen==&pal && !held &&
           !forbidden && opened && delays-switched>=150u);
    ++fresh_calls;
    return fresh_fail?20:0;
}
static void test_fresh_source(void)
{
    const struct c790_present_io io={present_read,present_write,0x3c000000u,0x01000000u};
    for(unsigned test=0;test<10u;++test) {
        scenario=fault=delays=present_seen=present_valid=present_writes=0;
        fresh_calls=fresh_fail=present_fault=0;
        ib.FirstScreen=&wb;
        for(unsigned i=0;i<9;++i) present_saved[i]=present_list[i]=i?0xabc00000u+i:C790_PRESENT_END;
        if(test==1) fault=3; /* no native screen */
        if(test==2) fault=5; /* no PAL activation */
        if(test==3) present_fault=7; /* driver not switched to blank */
        if(test==4) fresh_fail=1;
        if(test==5) present_fault=8; /* failed RTG return */
        if(test==6) present_fault=9; /* no frame counter advance */
        if(test==7) present_fault=10; /* failed return drain */
        if(test==8) present_list[0]=0x480cc007u; /* unexpected ownership */
        if(test==9) fault=6; /* close rejected */
        assert(c790_screen_capture(&io,capture_mock,&fresh_calls)==(test?20:0));
        assert(fresh_calls==(test==0 || test==4 || test==5 || test==7 || test==9));
        assert(!present_writes && !held && !forbidden && !refs && !locks && !opened);
    }
    puts("CM5-U17C: native source settle, single bounded callback, rejection and RTG drain; zero HVS writes before stopped proof passed");
}
/* Separate mock address space for stopped-slot copy. No reads/writes may
 * escape the source or the exact active scratch extent. */
static uint32_t copy_src[C790_FRAME_SLOT_LEN/4u],copy_dst[C790_PRESENT_MAX_BYTES/4u],copy_alt[C790_PRESENT_MAX_BYTES/4u];
static unsigned copy_bytes,copy_reads,copy_writes,copy_fault;
static uint32_t copy_read(uint32_t addr)
{
    assert(!(addr&3u));
    if(addr>=C790_PRESENT_SOURCE && addr<C790_PRESENT_SOURCE+C790_FRAME_SLOT_LEN) {
        ++copy_reads;
        unsigned i=(addr-C790_PRESENT_SOURCE)/4u;
        if(copy_fault==2 && copy_writes && i==0) return copy_src[0]^0xffu;
        return copy_src[i];
    }
    if(addr>=C790_PRESENT_ADDR_B && addr<C790_PRESENT_ADDR_B+copy_bytes)
        return copy_alt[(addr-C790_PRESENT_ADDR_B)/4u];
    assert(addr>=C790_PRESENT_ADDR && addr<C790_PRESENT_ADDR+copy_bytes);
    return copy_dst[(addr-C790_PRESENT_ADDR)/4u];
}
static void copy_write(uint32_t addr,uint32_t v)
{
    assert(!(addr&3u));
    if(addr>=C790_PRESENT_ADDR_B && addr<C790_PRESENT_ADDR_B+copy_bytes) {
        ++copy_writes;
        if(copy_fault==3 && copy_writes==7) return;
        copy_alt[(addr-C790_PRESENT_ADDR_B)/4u]=v;
        return;
    }
    assert(addr>=C790_PRESENT_ADDR && addr<C790_PRESENT_ADDR+copy_bytes);
    ++copy_writes;
    if(copy_fault==1 && copy_writes==7) return;
    copy_dst[(addr-C790_PRESENT_ADDR)/4u]=v;
}
static uint32_t copy_hash(const uint32_t *p,unsigned length)
{
    uint32_t h=2166136261u;
    for(unsigned i=0;i<length;++i) h=(h^((p[i/4u]>>((i&3u)*8u))&255u))*16777619u;
    return h;
}
static void test_present_copy(void)
{
    const struct c790_present_io io={copy_read,copy_write,0,0};
    static const struct c790_present_image images[]={
        {720,576,2160},{720,577,2160},{800,600,2400},{800,601,2400}};
    struct c790_present_copy r;
    for(unsigned k=0;k<4;++k) {
        const struct c790_present_image *im=&images[k];
        copy_bytes=im->pitch*im->height;
        assert(c790_present_frame_layout(im));
        for(unsigned i=0;i<C790_FRAME_SLOT_LEN/4u;++i)
            copy_src[i]=i<copy_bytes/4u?0x12345678u^i:C790_CAP_FILL;
        const uint32_t hash=copy_hash(copy_src,C790_FRAME_SLOT_LEN);
        const uint32_t active=copy_hash(copy_src,copy_bytes);
        for(copy_fault=0;copy_fault<=2;++copy_fault) {
            for(unsigned i=0;i<C790_PRESENT_MAX_BYTES/4u;++i) copy_dst[i]=C790_CAP_FILL;
            copy_reads=copy_writes=0;
            assert(c790_present_copy_frame(&io,im,hash,&r)==
                   (copy_fault?C790_PRESENT_COPY_READBACK:C790_PRESENT_COPY_OK));
            assert(r.touched && r.slot_hash==hash && r.active_hash==active && !r.tail_errors);
            assert(copy_writes==copy_bytes/4u);
            if(!copy_fault) {
                assert(!r.mismatch && r.dest_hash==active && r.nonzero_words==copy_bytes/4u);
                for(unsigned i=0;i<copy_bytes/4u;++i) assert(copy_src[i]==copy_dst[i]);
            }
            for(unsigned i=copy_bytes/4u;i<C790_PRESENT_MAX_BYTES/4u;++i)
                assert(copy_dst[i]==C790_CAP_FILL);
            assert(copy_hash(copy_src,C790_FRAME_SLOT_LEN)==hash);
        }
        copy_fault=copy_writes=0;
        assert(c790_present_copy_frame(&io,im,hash^1u,&r)==C790_PRESENT_COPY_HASH &&
               !r.touched && !copy_writes);
        copy_src[copy_bytes/4u]=0;
        assert(c790_present_copy_frame(&io,im,copy_hash(copy_src,C790_FRAME_SLOT_LEN),&r)==
               C790_PRESENT_COPY_HASH && r.tail_errors==1 && !r.touched && !copy_writes);
        for(unsigned i=0;i<C790_FRAME_SLOT_LEN/4u;++i)
            copy_src[i]=i<copy_bytes/4u?0:C790_CAP_FILL;
        const uint32_t black=copy_hash(copy_src,C790_FRAME_SLOT_LEN);
        if(k==3) assert(black==0xe158c3e5u);
        assert(c790_present_copy_frame(&io,im,black,&r)==C790_PRESENT_COPY_BLACK &&
               !r.nonzero_words && !r.touched && !copy_writes);
    }
    static const struct c790_present_image invalid[]={
        {640,480,1920},{720,576,2164},{720,575,2160},{800,602,2400},
        {0,0,0},{UINT32_MAX,UINT32_MAX,UINT32_MAX}};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        copy_reads=copy_writes=0;
        assert(c790_present_copy_frame(&io,&invalid[i],0,&r)==C790_PRESENT_COPY_LAYOUT &&
               !r.touched && !copy_reads && !copy_writes);
    }
    puts("CM5-U17B: four exact frame geometries, full-slot/active hashes, byte-exact BGR copy, black/tail/layout rejection, write-drop and source drift passed");
}
static void test_overlap_buffers(void)
{
    const struct c790_present_io io={copy_read,copy_write,0,0};
    const struct c790_present_image im={C790_OVERLAP_W,C790_OVERLAP_H,C790_OVERLAP_PITCH};
    copy_bytes=C790_OVERLAP_BYTES;
    for(unsigned i=0;i<C790_FRAME_SLOT_LEN/4u;++i)
        copy_src[i]=i<copy_bytes/4u?0x5500ffffu^i:C790_CAP_FILL;
    for(unsigned i=0;i<C790_PRESENT_MAX_BYTES/4u;++i)
        copy_dst[i]=copy_alt[i]=C790_CAP_FILL;
    const uint32_t full=copy_hash(copy_src,C790_FRAME_SLOT_LEN),active=copy_hash(copy_src,copy_bytes);
    copy_fault=copy_writes=0;
    copy_dst[1]=0;
    assert(!c790_present_gray_prepare(&io) && !copy_writes);
    copy_dst[1]=C790_CAP_FILL;
    copy_fault=1;
    assert(!c790_present_gray_prepare(&io));
    for(unsigned i=0;i<copy_bytes/4u;++i) copy_dst[i]=C790_CAP_FILL;
    copy_fault=copy_writes=0;
    assert(c790_present_gray_prepare(&io) && copy_writes==copy_bytes/4u);
    struct c790_present_copy r;
    copy_writes=0;
    assert(c790_present_copy_frame_to(&io,&im,full,C790_PRESENT_SOURCE,&r)
        ==C790_PRESENT_COPY_LAYOUT && !r.touched && !copy_writes);
    copy_alt[1]=0;
    assert(c790_present_copy_frame_to(&io,&im,full,C790_PRESENT_ADDR_B,&r)
        ==C790_PRESENT_COPY_READBACK && !r.touched && !copy_writes);
    copy_alt[1]=C790_CAP_FILL;copy_fault=3;
    assert(c790_present_copy_frame_to(&io,&im,full,C790_PRESENT_ADDR_B,&r)
        ==C790_PRESENT_COPY_READBACK && r.touched && r.mismatch==1);
    assert(c790_present_gray(&io) && !c790_present_live_frame_check(&io,active));
    for(unsigned i=0;i<copy_bytes/4u;++i) copy_alt[i]=C790_CAP_FILL;
    copy_fault=copy_writes=0;
    assert(c790_present_copy_frame_to(&io,&im,full,C790_PRESENT_ADDR_B,&r)==0 &&
           r.active_hash==active && r.dest_hash==active && copy_writes==copy_bytes/4u);
    assert(c790_present_live_frame_check(&io,active));
    assert(!c790_present_live_frame_check(&io,active^1u));
    copy_dst[3]^=1;
    assert(!c790_present_live_frame_check(&io,active));
    copy_dst[3]^=1;copy_alt[10]^=1;
    assert(!c790_present_live_frame_check(&io,active));
    for(unsigned i=copy_bytes/4u;i<C790_PRESENT_MAX_BYTES/4u;++i)
        assert(copy_dst[i]==C790_CAP_FILL && copy_alt[i]==C790_CAP_FILL);
    assert(copy_hash(copy_src,C790_FRAME_SLOT_LEN)==full);
    puts("CM5-U17E: immutable gray A, exact verified B copy, dirty buffer/write-drop/hash faults, source and extent isolation passed");
}

static void test_flip_buffers(void)
{
    const struct c790_present_io io={copy_read,copy_write,0,0};
    static const struct c790_present_image images[]={
        {720,576,2160},{720,577,2160},{800,600,2400},{800,601,2400}};
    struct c790_present_pair r;
    for(unsigned k=0;k<4;++k) {
        const struct c790_present_image *im=&images[k];
        copy_bytes=im->pitch*im->height;
        assert(c790_present_extents(copy_bytes,copy_bytes));
        assert(c790_present_extents(copy_bytes,0));
        assert(!c790_present_extents(copy_bytes,copy_bytes+4));
        assert(!c790_present_extents(copy_bytes-1,0));
        assert(!c790_present_extents(C790_PRESENT_MAX_BYTES+4,0));
        assert(!c790_present_scratch_word(C790_PRESENT_OFFSET-4,copy_bytes,copy_bytes));
        assert(c790_present_scratch_word(C790_PRESENT_OFFSET+copy_bytes-4,copy_bytes,copy_bytes));
        assert(!c790_present_scratch_word(C790_PRESENT_OFFSET+copy_bytes,copy_bytes,copy_bytes));
        assert(c790_present_scratch_word(C790_PRESENT_OFFSET_B,copy_bytes,copy_bytes));
        assert(!c790_present_scratch_word(C790_PRESENT_OFFSET_B+copy_bytes,copy_bytes,copy_bytes));
        for(unsigned i=0;i<C790_PRESENT_MAX_BYTES/4u;++i) {
            copy_dst[i]=copy_src[i]=i<copy_bytes/4u?0x12345678u^i:C790_CAP_FILL;
            copy_alt[i]=C790_CAP_FILL;
        }
        const uint32_t expected=copy_hash(copy_dst,copy_bytes);
        copy_fault=copy_writes=0;
        assert(c790_present_pair_prepare(&io,im,expected,&r) && r.touched);
        assert(r.normal_hash==expected && r.alternate_hash==copy_hash(copy_alt,copy_bytes));
        assert(copy_writes==copy_bytes/4u && !r.mismatch);
        for(unsigned i=0;i<copy_bytes/4u;++i) assert(copy_alt[i]==~copy_src[i] && copy_dst[i]==copy_src[i]);
        for(unsigned i=copy_bytes/4u;i<C790_PRESENT_MAX_BYTES/4u;++i) assert(copy_alt[i]==C790_CAP_FILL);
        assert(c790_present_pair_check(&io,im,expected,&r));
        copy_alt[1]^=1;
        assert(!c790_present_pair_check(&io,im,expected,&r));
        copy_writes=0;
        assert(!c790_present_pair_prepare(&io,im,expected,&r) && !r.touched && !copy_writes);
        for(unsigned i=0;i<C790_PRESENT_MAX_BYTES/4u;++i) copy_alt[i]=C790_CAP_FILL;
        copy_writes=0;
        assert(!c790_present_pair_prepare(&io,im,expected^1,&r) && !r.touched && !copy_writes);
        copy_dst[0]^=1;
        assert(!c790_present_pair_prepare(&io,im,expected,&r) && !r.touched && !copy_writes);
        copy_dst[0]^=1;
        copy_fault=3;
        assert(!c790_present_pair_prepare(&io,im,expected,&r) && r.touched && r.mismatch==1);
    }
    copy_fault=0;
    puts("CM5-U17D: four geometries, disjoint exact guard extents, immutable complemented frame, source/readback/dirty scratch rejection passed");
}
static unsigned link_calls,read_calls;
static int mock_value(uint16_t reg,unsigned size,uint32_t *v)
{
    static const uint16_t regs[]={0x8520,0x8522,0x8582,0x8588,0x85a1,0x858a,0x858c,0x8520};
    static const unsigned sizes[]={1,1,2,2,2,2,2,1};
    static const uint32_t vals[]={0x87,0,0xe2d0,0xe241,0xf0c4,0xe3a0,0xc4aa,0x87};
    assert(!held && read_calls<8 && regs[read_calls]==reg && sizes[read_calls]==size);
    *v=vals[read_calls++];
    if(scenario==7 && read_calls==3) return 0;
    if(scenario==8 && read_calls==8) *v=0x07;
    return 1;
}
static int mock_link(struct c790_link_sample *l)
{
    ++link_calls;read_calls=0;
    int ok=c790_link_read(mock_value,l);
    if(ok) {
        assert(l->width==720 && l->height==577 && l->interval==196 &&
               l->htotal==928 && l->vraw==1194);
        assert(c790_link_locked(l)==(scenario!=8));
    }
    if(scenario==9 && link_calls==1) ib.FirstScreen=&pal;
    return ok;
}
static unsigned timeline_io;
static struct c790_clock_sample timeline_clock(void)
{
    uint64_t ticks=(uint64_t)UINT32_MAX-500u+(uint64_t)delays*(scenario==17?100u:20u)+timeline_io;
    uint32_t rate=(scenario==13 && delays>=20)?1001u:1000u;
    if(scenario==14 && delays>=20) ticks-=1000;
    if(scenario==15) ticks=1;
    return (struct c790_clock_sample){(uint32_t)(ticks>>32),(uint32_t)ticks,rate};
}
static int timeline_link(struct c790_link_sample *l)
{
    assert(!held);
    ++link_calls;timeline_io+=2;
    *l=(struct c790_link_sample){0x8f,0x8f,0,800,601,167,1057,1258};
    if(scenario==11 && link_calls==4) return 0;
    if(ib.FirstScreen==&pal) {
        if(delays<45) {
            l->first=l->last=0x0f;l->width=1272;l->height=1027;l->interval=634;
        } else {
            l->width=720;l->height=577;l->interval=196;l->htotal=929;l->vraw=1196;
        }
    }
    if(scenario==12 && link_calls==2) ib.FirstScreen=&pal;
    return 1;
}
static void test_settle_policy(void)
{
    struct c790_settle_candidate c={0};
    struct c790_link_sample a={0x8f,0x8f,0,800,601,167,1057,1258},b=a;
    assert(c790_settle_supported(&a));
    for(unsigned i=0;i<4;++i) {
        b.interval=167+i%2;
        assert(c790_settle_update(&c,&b,1,i*100,1000)==(i==3));
    }
    assert(c.count==4 && c.first==0);
    assert(!c790_settle_update(&c,&b,1,1000,1000) && c.count==1);
    b.interval=171;
    assert(!c790_settle_update(&c,&b,1,1100,1000) && c.first==1100);
    b.interval=173;
    assert(!c790_settle_update(&c,&b,1,1200,1000) && c.count==2);
    b.interval=175; /* Drift versus anchor despite 2-tick steps. */
    assert(!c790_settle_update(&c,&b,1,1300,1000) && c.count==1);
    b=a;b.last=0x0f;
    assert(!c790_settle_update(&c,&b,1,1400,1000) && !c.count);
    b=a;b.width=1272;b.height=1027;
    assert(!c790_settle_update(&c,&b,1,1500,1000) && !c.count);
    b=a;b.vi=1;
    assert(!c790_settle_supported(&b));
    b=a;b.interval=196;
    assert(!c790_settle_supported(&b));
    b=(struct c790_link_sample){0x8f,0x8f,0,720,577,196,929,1196};
    assert(c790_settle_supported(&b));
    assert(!c790_settle_update(&c,&b,0,1600,1000) && !c.count);
    assert(!c790_settle_update(&c,&b,1,1700,1000) && c.count==1);
    b.height=576;
    assert(!c790_settle_update(&c,&b,1,1800,1000) && c.count==1);
}
static int policy_link(struct c790_link_sample *l)
{
    assert(!held);
    ++link_calls;timeline_io+=2;
    const struct c790_link_sample ntsc={0x8f,0x8f,0,800,601,167,1057,1258};
    const struct c790_link_sample palmode={0x8f,0x8f,0,720,577,196,929,1196};
    unsigned age=delays-switched;
    *l=ntsc;
    if(ib.FirstScreen==&pal && scenario!=21) {
        if(age>=80) *l=palmode;
        else if(age>=30) {l->first=l->last=0x0f;l->width=1272;l->height=1027;}
        if(scenario==22 && age>=210) l->first=l->last=0x0f;
    }
    if(ib.FirstScreen==&wb && switched && age<35) *l=palmode;
    if(scenario==23 && link_calls==4) return 0;
    if(scenario==24 && ib.FirstScreen==&pal && age>=90) ib.FirstScreen=&other;
    if(scenario==25) *l=palmode;
    return 1;
}
static void test_switch_policy(void)
{
    struct c790_switch_policy p={0};
    struct c790_link_sample a={0x8f,0x8f,0,800,601,167,1057,1258};
    struct c790_link_sample b={0x8f,0x8f,0,720,577,196,929,1196};
    /* No request: even an indefinitely stable PAL input cannot show. */
    for(unsigned t=0;t<=1000;t+=100)
        assert(!c790_switch_sample(&p,&b,1,t,1000));
    c790_switch_front(&p,1,1000,1000);
    for(unsigned t=1000;t<=1800;t+=100)
        assert(!c790_switch_sample(&p,&a,1,t,1000) && !p.input.count);
    /* Old supported family rejected; four new PAL samples are still
     * insufficient to bypass the independent 2500-ms foreground hold. */
    for(unsigned t=1900;t<=3500;t+=100)
        assert(c790_switch_sample(&p,&b,1,t,1000)==(t>=3500));
    assert(p.ready);
    c790_switch_front(&p,0,3501,1000);
    assert(!p.ready && !p.native && !p.input.count);
    for(unsigned t=3600;t<=5000;t+=100)
        assert(!c790_switch_sample(&p,&b,1,t,1000));
    c790_switch_front(&p,1,5000,1000);
    for(unsigned t=5000;t<=7500;t+=100)
        assert(c790_switch_sample(&p,&b,1,t,1000)==(t==7500));
    b.last=0x0f;
    assert(!c790_switch_sample(&p,&b,1,7600,1000) && !p.input.count);
    b.last=0x8f;
    for(unsigned t=7700;t<=8000;t+=100)
        assert(c790_switch_sample(&p,&b,1,t,1000)==(t==8000));
    c790_switch_front(&p,1,8501,1000);
    assert(!p.ready && !p.input.count);
    assert(!c790_switch_sample(&p,&b,1,8600,1000));
    assert(!c790_switch_sample(&p,&b,0,8700,1000) && !p.native);
    c790_switch_front(&p,1,8800,1000);
    c790_switch_front(&p,1,8799,1000);
    assert(!p.native);
}
/* Controlled screen lifecycle, including no unsafe calls under LockIBase. */
static void test_policy_integration(void)
{
    for(scenario=20;scenario<=25;++scenario) {
        fault=0;ib.FirstScreen=&wb;
        delays=link_calls=timeline_io=switched=bars=0;
        assert(c790_screen_policy(policy_link,timeline_clock)==(scenario==20?0:20));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(bars==8 && ib.FirstScreen==&wb && delays<1000);
    }
    for(fault=1;fault<=8;++fault) {
        scenario=20;ib.FirstScreen=fault==2?&other:&wb;
        delays=link_calls=timeline_io=switched=bars=0;
        assert(c790_screen_policy(policy_link,timeline_clock)==20);
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(delays<1000);
    }
    fault=0;
}

static uint32_t hvs_ver,hvs_head,hvs_word,hvs_end;
static unsigned hvs_reads;
static uint32_t mock_hvs_read(uint32_t addr)
{
    assert(!held);
    unsigned i=hvs_reads++;
    uint32_t headreg=C790_HVS_BASE+((hvs_ver&0xffu)==0x54u?0x110u:0x3cu);
    if(!i) {assert(addr==C790_HVS_BASE);return hvs_ver;}
    if(i==1) {assert(addr==headreg);return hvs_head;}
    if(i==2 && (hvs_head==0x200u || hvs_head==0x280u)) {
        assert(addr==C790_HVS_BASE+(hvs_head==0x200u?0x4800u:0x4a00u));
        return hvs_word;
    }
    assert(addr==headreg && i<=3);
    return hvs_end;
}
static void test_hvs_read(void)
{
    for(unsigned step=0x53;step<=0x54;++step) {
        hvs_ver=0x100u|step;
        hvs_head=hvs_end=0x200u;hvs_word=0x49008007u;hvs_reads=0;
        assert(c790_hvs_read(mock_hvs_read,hvs_ver).owner==C790_HVS_RTG && hvs_reads==4);
        hvs_word=0xc9008007u;hvs_reads=0;
        assert(c790_hvs_read(mock_hvs_read,hvs_ver).owner==C790_HVS_UNKNOWN);
        hvs_head=hvs_end=0x280u;hvs_word=0x80000000u;hvs_reads=0;
        assert(c790_hvs_read(mock_hvs_read,hvs_ver).owner==C790_HVS_BLANK && hvs_reads==4);
        hvs_word|=1u;hvs_reads=0;
        assert(c790_hvs_read(mock_hvs_read,hvs_ver).owner==C790_HVS_UNKNOWN);
        hvs_word=0x80000000u;hvs_end=0x200u;hvs_reads=0;
        assert(c790_hvs_read(mock_hvs_read,hvs_ver).owner==C790_HVS_UNKNOWN && hvs_reads==4);
        hvs_head=hvs_end=0xffffffffu;hvs_reads=0;
        assert(c790_hvs_read(mock_hvs_read,hvs_ver).owner==C790_HVS_UNKNOWN && hvs_reads==3);
        hvs_reads=0;
        assert(c790_hvs_read(mock_hvs_read,hvs_ver^0x100u).owner==C790_HVS_UNKNOWN && hvs_reads==1);
    }
    hvs_ver=0x55u;hvs_reads=0;
    assert(c790_hvs_read(mock_hvs_read,hvs_ver).owner==C790_HVS_UNKNOWN && hvs_reads==1);
    assert(c790_hvs_read(NULL,hvs_ver).owner==C790_HVS_UNKNOWN);
}
static unsigned owner_calls,owner_last_io;
static struct c790_hvs_sample mock_owner(void)
{
    assert(!held);
    unsigned age=delays-switched, after=timeline_io!=owner_last_io;
    owner_last_io=timeline_io;++owner_calls;
    unsigned blank=ib.FirstScreen==&pal && age>=10;
    if(scenario==31) blank=0; /* RTG persists despite settled PAL */
    if(scenario==32) blank=1; /* blank is not sufficient on Workbench */
    if(scenario==33 && ib.FirstScreen==&pal && age>=195 && age<=205)
        return (struct c790_hvs_sample){.version=0x54};
    if(scenario==34 && ib.FirstScreen==&pal && after) blank=0; /* bracket changed */
    uint32_t head=blank?0x280u:0x200u;
    return (struct c790_hvs_sample){0x54,head,blank?0x80000000u:0x49008007u,head,
                                  blank?C790_HVS_BLANK:C790_HVS_RTG};
}
static void test_owner_integration(void)
{
    for(scenario=30;scenario<=34;++scenario) {
        fault=0;ib.FirstScreen=&wb;
        delays=link_calls=timeline_io=switched=bars=owner_calls=owner_last_io=0;
        assert(c790_screen_owner(policy_link,timeline_clock,mock_owner)==(scenario==30?0:20));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(bars==8 && ib.FirstScreen==&wb && delays<1000 && owner_calls>link_calls);
    }
    assert(c790_screen_owner(policy_link,timeline_clock,NULL)==20);
}

static void follow_baseline(struct c790_follow_policy *p,uint32_t start)
{
    const struct c790_link_sample l={0x8f,0x8f,0,800,601,167,1057,1258};
    for(unsigned i=0;i<4;++i) {
        c790_follow_observe(p,C790_FOLLOW_WB,C790_HVS_RTG,i==0,start+i*100,1000);
        c790_follow_sample(p,&l,C790_HVS_RTG,1,start+i*100,1000);
    }
    assert(p->armed && !p->epoch && !p->native.ready);
}
static void test_follow_policy(void)
{
    struct c790_follow_policy p={0};
    struct c790_link_sample l={0x8f,0x8f,0,720,577,196,929,1196};
    for(unsigned t=0;t<=3000;t+=100) {
        c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,t==0,t,1000);
        c790_follow_sample(&p,&l,C790_HVS_BLANK,1,t,1000);
        assert(!p.epoch && !p.native.ready);
    }
    follow_baseline(&p,4000);
    /* Stale baseline can't authorize an excursion. */
    c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,1,4801,1000);
    assert(!p.epoch);
    follow_baseline(&p,5000);
    c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_RTG,1,5400,1000);
    assert(p.epoch && !p.native.native);
    for(unsigned t=5400;t<=8400;t+=100) {
        c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_RTG,0,t,1000);
        c790_follow_sample(&p,&l,C790_HVS_RTG,1,t,1000);
        assert(!p.native.ready);
    }
    /* A fresh blank interval with a supported source qualifies only
     * after the native hold, and loss of that selection revokes at poll. */
    for(unsigned t=8500;t<=11000;t+=100) {
        c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,0,t,1000);
        c790_follow_sample(&p,&l,C790_HVS_BLANK,1,t,1000);
        assert(p.native.ready==(t>=11000));
    }
    c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_RTG,0,11001,1000);
    assert(!p.native.ready);
    c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,1,11002,1000);
    assert(!p.epoch && !p.native.ready);
    follow_baseline(&p,12000);
    c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,1,12400,1000);
    assert(p.epoch);
    c790_follow_observe(&p,C790_FOLLOW_NONE,C790_HVS_BLANK,1,12410,1000);
    c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,1,12420,1000);
    assert(!p.epoch && !p.native.ready);
    follow_baseline(&p,13000);
    c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,1,13400,1000);
    for(unsigned t=13400;t<=15900;t+=100) {
        c790_follow_observe(&p,C790_FOLLOW_OTHER,C790_HVS_BLANK,0,t,1000);
        c790_follow_sample(&p,&l,C790_HVS_BLANK,1,t,1000);
    }
    assert(p.native.ready);
    c790_follow_sample(&p,&l,C790_HVS_BLANK,0,15901,1000);
    assert(!p.native.ready);
    c790_follow_observe(&p,C790_FOLLOW_WB,C790_HVS_RTG,1,15902,1000);
    assert(!p.epoch && !p.armed && !p.native.ready);
}
static int follow_link(struct c790_link_sample *l)
{
    assert(!held);
    ++link_calls;timeline_io+=2;
    *l=(struct c790_link_sample){0x8f,0x8f,0,800,601,167,1057,1258};
    if(scenario==47 && link_calls==4) return 0;
    if(ib.FirstScreen==&pal && delays>=230 && scenario!=45)
        *l=(struct c790_link_sample){0x8f,0x8f,0,720,577,196,929,1196};
    if(scenario==46 && ib.FirstScreen==&pal && delays>=300)
        pal.Width=640+(delays&1u);
    return 1;
}
static struct c790_hvs_sample follow_owner(void)
{
    assert(!held);
    unsigned blank=ib.FirstScreen==&pal && scenario!=41;
    if(scenario==44 && delays>=350 && delays<370)
        return (struct c790_hvs_sample){.version=0x54};
    uint32_t head=blank?0x280u:0x200u;
    return (struct c790_hvs_sample){0x54,head,blank?0x80000000u:0x49008007u,head,
                                  blank?C790_HVS_BLANK:C790_HVS_RTG};
}
static void test_follow_integration(void)
{
    for(scenario=40;scenario<=47;++scenario) {
        fault=0;ib.FirstScreen=&wb;pal.Width=640;
        delays=link_calls=timeline_io=bars=0;
        assert(c790_screen_follow(follow_link,timeline_clock,follow_owner)==(scenario==40?0:20));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(!bars && delays<1000);
    }
    pal.Width=640;
}
int main(void)
{
    for(fault=0;fault<=8;++fault) {
        ib.FirstScreen=fault==2?&other:&wb;
        bars=delays=0;
        assert(c790_screen_test()==(fault?20:0));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(delays<1000);
        if(!fault) assert(bars==8 && delays==328 && ib.FirstScreen==&wb);
    }
    fault=0;
    for(scenario=1;scenario<=5;++scenario) {
        ib.FirstScreen=&wb;
        delays=0;
        assert(c790_screen_watch()==(scenario==1?0:20));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        if(scenario==5) assert(delays>=96 && delays<110);
        else assert(delays==(scenario==1?34:1500));
    }
    for(scenario=6;scenario<=9;++scenario) {
        ib.FirstScreen=&wb;
        delays=link_calls=0;
        assert(c790_screen_watch_link(mock_link)==(scenario==7?20:0));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        assert(link_calls==(scenario==7?1:scenario==9?7:6));
        assert(delays==(scenario==7?4:104));
    }
    test_settle_policy();
    for(scenario=10;scenario<=18;++scenario) {
        ib.FirstScreen=&wb;
        delays=link_calls=timeline_io=0;
        assert(c790_screen_settle(timeline_link,timeline_clock)==
               (scenario==10 || scenario==12 || scenario==16?0:20));
        assert(!held && !refs && !locks && !opened && !cgx && !IntuitionBase && !GfxBase);
        if(scenario==10 || scenario==12 || scenario==16) {
            assert(delays>=320 && delays<=335 && link_calls>=60 && link_calls<=75);
        } else if(scenario==11) assert(link_calls==4);
        else if(scenario==15) assert(delays==1);
        else if(scenario==17) assert(delays>=390 && delays<=400);
        else if(scenario==18) assert(delays>=400 && delays<=401 && link_calls==400);
        else assert(delays==20);
    }
    /* No transition: bounded timeout and no leaked public screen lock. */
    scenario=0;ib.FirstScreen=&wb;delays=link_calls=timeline_io=0;
    assert(c790_screen_settle(timeline_link,timeline_clock)==20);
    assert(delays==1500 && link_calls==300 && !held && !refs && !locks);
    test_switch_policy();
    test_policy_integration();
    test_hvs_read();
    test_owner_integration();
    test_follow_policy();
    test_follow_integration();
    test_present();
    test_present_copy();
    test_fresh_source();
    test_flip();
    test_flip_buffers();
    test_overlap();
    test_overlap_buffers();
    puts("CM5-U16G: passive single-epoch baseline, RTG other-screen rejection, stale/missing/changed front, hold, bracket failure and cleanup passed");
    puts("CM5-U16F: fixed HVS allowlist, stepping, RTG/blank validation, mismatch, torn head, independent ownership gate and cleanup passed");
    puts("CM5-U16E: explicit PAL ownership, stale-family and hold rejection, immediate return, unlock/gap/movement, two dry-run cycles and cleanup passed");
    puts("CM5-U16D: elapsed transition timeline, wrap, candidate loss/drift/gaps, unsupported timing, moving screen, timer failure and bounded cleanup passed");
    puts("CM5-U16C: bridge read order, link loss, screen transition during sample, read failure and settled return passed");
    puts("CM5-U16B: watch, short transient, missing front, timeout, overflow and cleanup passed");
    puts("CM5-U16A: three PAL/Workbench cycles, mode rejection, timeout and cleanup passed");
}
