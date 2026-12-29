/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../amiga/c790_bridge.h"

enum { GOOD, BAD_ID, NACK, EDID_BAD, FINAL_BAD };
static unsigned scenario, nwrites, nreads, ndelay, ticks, enabled;
static uint8_t edid[256], conf[2];
static int write_reg(uint16_t reg,const uint8_t *p,unsigned n)
{
    ++nwrites;
    if (scenario==NACK && reg==0x0020) return 0;
    assert(n==1||n==2||n==4||n==16);
    if (reg>=0x8c00 && reg<0x8d00) {
        assert(n==16 && !(reg&15));
        memcpy(edid+reg-0x8c00,p,n);
    }
    if (reg==4) {
        assert(n==2);
        memcpy(conf,p,n);
        if ((p[0]&3)==3) {
            assert(!memcmp(edid,c790_edid,256));
            assert(nreads==17); /* chip ID and EDID readback */
            assert(ndelay==3);
            ++enabled;
        }
    }
    return 1;
}
static int read_reg(uint16_t reg,uint8_t *p,unsigned n)
{
    ++nreads;
    if (reg==0) { assert(n==2); p[0]=0; p[1]=scenario==BAD_ID; return 1; }
    if (reg==4) {
        assert(n==2);
        memcpy(p,conf,2);
        if (scenario==FINAL_BAD) p[0]=0;
        return 1;
    }
    assert(reg>=0x8c00&&reg<0x8d00&&n==16&&!(reg&15));
    memcpy(p,edid+reg-0x8c00,n);
    if (scenario==EDID_BAD && reg==0x8c20) p[2]^=1;
    return 1;
}
static void delay(unsigned n) { ++ndelay; ticks+=n; }
int main(void)
{
    struct c790_bridge_ops ops={write_reg,read_reg,delay};
    const enum c790_init_result results[]={
        C790_INIT_OK,C790_INIT_ID,C790_INIT_WRITE,C790_INIT_VERIFY,C790_INIT_VERIFY
    };
    for (unsigned b=0;b<2;++b) {
        unsigned sum=0;
        for (unsigned i=0;i<128;++i) sum+=c790_edid[b*128+i];
        assert(!(sum&255));
    }
    for (scenario=0;scenario<5;++scenario) {
        nwrites=nreads=ndelay=ticks=enabled=0;
        memset(edid,0,sizeof(edid)); memset(conf,0,sizeof(conf));
        struct c790_init_report r=c790_bridge_init(&ops);
        assert(r.result==results[scenario]);
        assert(r.bridge_changed==(scenario!=BAD_ID));
        if (scenario==GOOD) {
            assert(r.completed==sizeof(c790_profile)/sizeof(*c790_profile));
            assert(enabled==1&&ticks==24&&nreads==18);
        } else if (scenario==BAD_ID) {
            assert(!nwrites&&!enabled&&!ndelay);
        } else if (scenario==NACK) {
            assert(r.reg==0x0020&&!enabled);
        } else if (scenario==EDID_BAD) {
            assert(r.reg==0x8c20&&!enabled);
        } else assert(r.reg==4&&enabled==1);
    }
    puts("CM5-U3: EDID checksums, profile delays, verified EDID before TX enable, fail-fast and TX readback passed");
    return 0;
}
