/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../amiga/c790_view_snapshot.h"

static uint32_t hash(const uint8_t *p,size_t n)
{
    uint32_t h=2166136261u;
    for(size_t i=0;i<n;++i) h=(h^p[i])*16777619u;
    return h;
}

static unsigned paint_calls,paint_result,paint_pixels;
static const uint8_t *paint_expected;
static int mock_paint(const uint8_t *rgb,uint32_t *plotted)
{
    assert(rgb==paint_expected && *plotted==0);
    ++paint_calls;
    *plotted=paint_pixels;
    return paint_result;
}

int main(void)
{
    const unsigned modes[][2]={{720,576},{720,577},{800,600},{800,601}};
    uint8_t *src=malloc(C790_FRAME_SLOT_LEN);
    assert(src);
    for(unsigned m=0;m<4;++m) {
        unsigned w=modes[m][0],h=modes[m][1];
        size_t size=c790_view_size(w,h);
        assert(size==(size_t)w*h*3);
        uint8_t *dst=malloc(size+2);
        assert(dst);
        memset(src,0x5a,C790_FRAME_SLOT_LEN);
        memset(dst,0xcc,size+2);
        for(unsigned y=0;y<h;++y)
            for(unsigned x=0;x<w;++x) {
                size_t at=((size_t)y*w+x)*3;
                src[at]=(uint8_t)x;
                src[at+1]=(uint8_t)y;
                src[at+2]=(uint8_t)(x+y+73u);
            }
        uint32_t expected=hash(src,C790_FRAME_SLOT_LEN);
        assert(!c790_view_copy(dst+1,size-1,src,C790_FRAME_SLOT_LEN,w,h,expected));
        assert(!c790_view_copy(dst+1,size,src,C790_FRAME_SLOT_LEN-1,w,h,expected));
        assert(!c790_view_copy(dst+1,size,src,C790_FRAME_SLOT_LEN,w+1,h,expected));
        assert(!c790_view_copy(NULL,size,src,C790_FRAME_SLOT_LEN,w,h,expected));
        for(size_t i=0;i<size+2;++i) assert(dst[i]==0xcc);
        assert(c790_view_copy(dst+1,size,src,C790_FRAME_SLOT_LEN,w,h,expected));
        assert(dst[0]==0xcc && dst[size+1]==0xcc);
        for(size_t i=0;i<size;i+=3) {
            assert(dst[i+1]==src[i+2]);
            assert(dst[i+2]==src[i+1]);
            assert(dst[i+3]==src[i]);
        }
        assert(hash(src,C790_FRAME_SLOT_LEN)==expected);
        uint8_t *rgb=malloc(size+2);
        assert(rgb);memset(rgb,0xcc,size+2);
        assert(!c790_view_convert_bgr(rgb+1,size-1,src,C790_FRAME_SLOT_LEN,w,h));
        assert(!c790_view_convert_bgr(src+1,size,src,C790_FRAME_SLOT_LEN,w,h));
        assert(!c790_view_convert_bgr(rgb+1,size,src,C790_FRAME_SLOT_LEN-1,w,h));
        assert(!c790_view_convert_bgr(rgb+1,size,src,C790_FRAME_SLOT_LEN,w+1,h));
        assert(c790_view_convert_bgr(rgb+1,size,src,C790_FRAME_SLOT_LEN,w,h));
        assert(!memcmp(rgb,dst,size+2));
        assert(c790_view_rgb_matches(rgb+1,size,src,C790_FRAME_SLOT_LEN,w,h));
        uint32_t plotted=99;
        paint_calls=0;paint_expected=rgb+1;paint_result=1;paint_pixels=w*h;
        assert(!c790_view_paint_checked(rgb+1,size-1,w,h,mock_paint,&plotted));
        assert(!c790_view_paint_checked(rgb+1,size,w+1,h,mock_paint,&plotted));
        assert(!c790_view_paint_checked(rgb+1,size,w,h,NULL,&plotted));
        assert(!paint_calls);
        assert(c790_view_paint_checked(rgb+1,size,w,h,mock_paint,&plotted));
        assert(paint_calls==1 && plotted==w*h);
        --paint_pixels;
        assert(!c790_view_paint_checked(rgb+1,size,w,h,mock_paint,&plotted));
        paint_pixels=w*h;paint_result=0;
        assert(!c790_view_paint_checked(rgb+1,size,w,h,mock_paint,&plotted));
        assert(paint_calls==3);
        rgb[size]^=1;
        assert(!c790_view_rgb_matches(rgb+1,size,src,C790_FRAME_SLOT_LEN,w,h));
        assert(hash(src,C790_FRAME_SLOT_LEN)==expected);
        free(rgb);
        src[C790_FRAME_SLOT_LEN-1]^=1; /* tail included in verification */
        assert(!c790_view_copy(dst+1,size,src,C790_FRAME_SLOT_LEN,w,h,expected));
        src[C790_FRAME_SLOT_LEN-1]^=1;
        src[size/2]^=1;
        assert(!c790_view_copy(dst+1,size,src,C790_FRAME_SLOT_LEN,w,h,expected));
        /* Private snapshot presence and tail checks on both resolutions. */
        const uint32_t fill=0xa55ac33cu;
        for(size_t i=0;i<C790_FRAME_SLOT_LEN;++i)
            src[i]=(uint8_t)(fill>>((i&3u)*8u));
        for(unsigned y=0;y<h;++y) src[(size_t)y*w*3]^=1;
        struct c790_view_check check;
        assert(c790_view_check_full(src,C790_FRAME_SLOT_LEN,w,h,fill,&check));
        assert(check.rows==h && !check.tail && check.hash==hash(src,C790_FRAME_SLOT_LEN));
        assert(c790_view_check_words(src,C790_FRAME_SLOT_LEN,w,h,fill));
        assert(!c790_view_check_words(src+1,C790_FRAME_SLOT_LEN,w,h,fill));
        assert(!c790_view_check_words(src,C790_FRAME_SLOT_LEN-4,w,h,fill));
        uint8_t *fused=malloc(size+2);
        assert(fused);
        memset(fused,0xcc,size+2);
        struct c790_view_check check2;
        assert(c790_view_copy(dst+1,size,src,C790_FRAME_SLOT_LEN,w,h,check.hash));
        assert(c790_view_prepare(fused+1,size,src,C790_FRAME_SLOT_LEN,w,h,fill,&check2));
        assert(!memcmp(fused,dst,size+2) && check2.hash==check.hash &&
               check2.rows==check.rows && check2.tail==check.tail);
        assert(!c790_view_prepare(fused+1,size-1,src,C790_FRAME_SLOT_LEN,w,h,fill,&check2));
        assert(!c790_view_prepare(fused+1,size,src,C790_FRAME_SLOT_LEN-1,w,h,fill,&check2));
        assert(!c790_view_prepare(fused+1,size,src,C790_FRAME_SLOT_LEN,w+1,h,fill,&check2));
        src[0]^=1;
        assert(!c790_view_prepare(fused+1,size,src,C790_FRAME_SLOT_LEN,w,h,fill,&check2));
        assert(check2.rows==h-1);
        assert(!c790_view_check_full(src,C790_FRAME_SLOT_LEN,w,h,fill,&check));
        assert(check.rows==h-1);
        assert(!c790_view_check_words(src,C790_FRAME_SLOT_LEN,w,h,fill));
        src[0]^=1;src[C790_FRAME_SLOT_LEN-1]^=1;
        assert(!c790_view_check_full(src,C790_FRAME_SLOT_LEN,w,h,fill,&check));
        assert(check.tail==1);
        assert(!c790_view_check_words(src,C790_FRAME_SLOT_LEN,w,h,fill));
        assert(!c790_view_prepare(fused+1,size,src,C790_FRAME_SLOT_LEN,w,h,fill,&check2));
        assert(check2.tail==1 && check2.hash==check.hash);
        assert(fused[0]==0xcc && fused[size+1]==0xcc);
        free(fused);
        assert(!c790_view_check_full(src,C790_FRAME_SLOT_LEN-1,w,h,fill,&check));
        assert(!c790_view_check_full(src,C790_FRAME_SLOT_LEN,w+1,h,fill,&check));
        free(dst);
    }
    /* Aligned slot copy preserves every byte, including the tail. */
    const size_t n=C790_FRAME_SLOT_LEN;
    uint8_t *dst=malloc(n+8);
    assert(dst);
    memset(dst,0xcc,n+8);
    for(size_t i=0;i<n;++i) src[i]=(uint8_t)((i*37u)^(i>>8));
    uint32_t source_hash=hash(src,n);
    assert(!c790_view_copy_words(dst+4,n-1,src,n));
    assert(!c790_view_copy_words(dst+4,n,src,n-4));
    assert(!c790_view_copy_words(dst+1,n,src,n));
    assert(!c790_view_copy_words(dst+4,n,src+1,n));
    assert(!c790_view_copy_words(src,n,src,n));
    assert(!c790_view_copy_words(src+4,n,src,n));
    assert(!c790_view_copy_words(NULL,n,src,n));
    assert(!c790_view_copy_words(dst+4,n,NULL,n));
    for(size_t i=0;i<n+8;++i) assert(dst[i]==0xcc);
    assert(c790_view_copy_words(dst+4,n,src,n));
    assert(!memcmp(dst+4,src,n) && hash(dst+4,n)==source_hash);
    assert(hash(src,n)==source_hash);
    for(size_t i=0;i<4;++i) assert(dst[i]==0xcc && dst[n+4+i]==0xcc);
    free(dst);
    puts("CM5-U13G: aligned native-endian word copy, whole-slot equivalence, guards, overlap and invalid lengths passed");
    assert(!c790_view_size(0,0));
    assert(!c790_view_size(65535,65535));
    unsigned index,slots[2]={0};
    for(unsigned frame=2;frame<=120;++frame) {
        unsigned slot=(frame-1u)&1u;
        assert(c790_view_slot_index(frame,slot,120,1,&index) && index==slot);
        ++slots[index];
        assert(!c790_view_slot_index(frame,slot^1u,120,1,&index));
        if(frame<=8) assert(c790_view_slot_index(frame,slot,8,0,&index) && index==frame-2);
    }
    assert(slots[0]==59 && slots[1]==60);
    assert(!c790_view_slot_index(1,0,120,1,&index));
    assert(!c790_view_slot_index(121,0,120,1,&index));
    assert(!c790_view_slot_index(2,1,120,0,&index));
    assert(!c790_view_slot_index(2,1,8,1,&index));
    assert(!c790_view_slot_index(2,1,7,0,&index));
    assert(!c790_view_slot_index(2,1,120,1,NULL));
    slots[0]=slots[1]=0;
    for(unsigned frame=2;frame<=C790_LIVE_SUSTAINED_FRAMES;++frame) {
        unsigned slot=(frame-1u)&1u;
        assert(c790_view_slot_index(frame,slot,C790_LIVE_SUSTAINED_FRAMES,1,&index) && index==slot);
        assert(!c790_view_slot_index(frame,slot^1u,C790_LIVE_SUSTAINED_FRAMES,1,&index));
        ++slots[index];
    }
    assert(slots[0]==599 && slots[1]==600);
    assert(!c790_view_slot_index(1201,0,C790_LIVE_SUSTAINED_FRAMES,1,&index));
    assert(!c790_view_slot_index(2,1,C790_LIVE_SUSTAINED_FRAMES,0,&index));
    assert(!c790_view_slot_index(2,1,1201,1,&index));
    puts("CM5-U14F: 1199 snapshots reuse exactly two private slots");
    free(src);
    puts("CM5-U13E: fused conversion equivalence, row/tail/hash failures, bounds and rolling slot indexing passed");
    puts("CM5-U14E: private painter, full pixel count, short draw, cancellation and bounds passed");
    puts("CM5-U14D: packed RGB conversion, independent stopped comparison, bounds and overlap passed");
    puts("CM5-U13A: four geometries, BGR to RGB, source isolation, bounds and full-slot hash rejection passed");
    puts("CM5-U13C: private snapshot row, tail, hash and bounds checks passed");
    return 0;
}
