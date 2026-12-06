/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "amiga/capture_format.h"
static struct pdc_writer w;
static unsigned calls, fail_at;
static int sink(void *ctx,const uint8_t *p,unsigned n)
{
    ++calls;
    if (fail_at==calls) return 0;
    return fwrite(p,1,n,ctx)==n;
}
int main(int argc,char **argv)
{
    assert(argc==3);
    uint32_t s[128]={0}, t[128]={0};
    s[0]=PAULA_PROBE_MAGIC; s[1]=1; s[2]=128; s[101]=PD_SIGNATURE;
    s[31]=48000; s[32]=54000000;
    memcpy(t,s,sizeof(t));
    t[103]=PD_CAPACITY; t[104]=PD_CAPACITY; t[109]=PD_PCM_LIMIT;
    t[107]=17; t[108]=23;
    FILE *f=fopen(argv[1],"wb"); assert(f);
    w.context=f; w.write=sink;
    assert(pdc_begin(&w,s,t));
    for (unsigned i=0;i<5u*2*PD_CAPACITY;++i) assert(pdc_word(&w,i,1));
    for (unsigned i=0;i<PD_PCM_LIMIT;++i) {
        assert(pdc_word(&w,0x007fffffu,1)); assert(pdc_word(&w,0xff800000u,1));
    }
    assert(pdc_finish(&w)); assert(!fclose(f));
    assert(calls==((12+256+5u*2*PD_CAPACITY+2u*PD_PCM_LIMIT+2)*4+PDC_BUFFER_BYTES-1)/PDC_BUFFER_BYTES);
    printf("Maximum capture: %u buffered writes\n",calls);
    f=fopen(argv[2],"wb"); assert(f); w.context=f;
    t[103]=t[104]=t[109]=0; assert(pdc_begin(&w,s,t)); assert(pdc_finish(&w)); assert(!fclose(f));
    t[103]=PD_CAPACITY+1; assert(!pdc_begin(&w,s,t)); t[103]=0;
    t[109]=PD_PCM_LIMIT+1; assert(!pdc_begin(&w,s,t)); t[109]=0;
    t[PD_CONTROL]=1; assert(!pdc_begin(&w,s,t)); t[PD_CONTROL]=0;
    f=tmpfile(); assert(f); w.context=f; fail_at=calls+1;
    assert(pdc_begin(&w,s,t)); assert(!pdc_finish(&w)); fclose(f);
    return 0;
}
