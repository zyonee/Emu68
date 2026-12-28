#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../src/bcm2712/c790_isolation_test.h"

static struct c790_iso_window win;
static uint16_t cmd;
static unsigned writes,cmdwrites,narrows,fail_mode,quiet_calls;
static uint32_t *field(unsigned off)
{
    switch(off) {
    case C790_ISO_LO:return &win.lo;
    case C790_ISO_HI:return &win.hi;
    case C790_ISO_RLO:return &win.rlo;
    case C790_ISO_RHI:return &win.rhi;
    case C790_ISO_MISC:return &win.misc;
    default:assert(0);return 0;
    }
}
static const struct c790_iso_window original={21,0x10,1,0,0xa8263480};
static uint32_t rd(unsigned off){return *field(off);}
static void wr(unsigned off,uint32_t v)
{
    assert(!(cmd&4u));
    ++writes;
    if(off==C790_ISO_LO && (v&31u)==8u) ++narrows;
    if(off==C790_ISO_LO && (v&31u)==8u && fail_mode==3) return;
    if(off==C790_ISO_LO && v==21u && fail_mode==4) return;
    if(off==C790_ISO_RHI || off==C790_ISO_HI)
        assert(!(win.lo&31u) && !(win.misc&C790_ISO_SIZE_MASK));
    *field(off)=v;
}
static uint16_t getcmd(void){return cmd;}
static void setcmd(uint16_t v)
{
    ++cmdwrites;
    if(v&4u) assert(c790_iso_equal(win,original));
    if(fail_mode==1 && !(v&4u)) return;
    cmd=v;
}
static int quiet(void)
{
    ++quiet_calls;
    return fail_mode!=2 || quiet_calls==1;
}
static void delay(unsigned us){assert(us==10||us==1000);}
static struct c790_iso_report setup(void)
{
    struct c790_iso_report r={0};
    win=original;cmd=0x106;writes=cmdwrites=narrows=fail_mode=quiet_calls=0;
    r.version=1;r.base=0x3b000000;
    return r;
}
int main(void)
{
    const struct c790_iso_ops o={rd,wr,getcmd,setcmd,quiet,delay};
    struct c790_iso_report r=setup();
    c790_iso_run(&o,&r);
    assert(r.result==C790_ISO_PASS&&narrows==1&&cmdwrites==2);
    assert(r.narrow.lo==0x3b000008&&r.narrow.rlo==0x3b000001);
    assert(r.narrow.hi==0x10&&r.narrow.rhi==0&&r.narrow.misc==0x40263480);
    assert(c790_iso_equal(r.after,original)&&cmd==0x106);
    r=setup();r.base=0x3b200000;c790_iso_run(&o,&r);
    assert(r.result==C790_ISO_PRECONDITION&&!writes&&!cmdwrites);
    r=setup();fail_mode=1;c790_iso_run(&o,&r);
    assert(r.result==C790_ISO_MASTER&&!writes&&cmd==0x106);
    r=setup();fail_mode=2;c790_iso_run(&o,&r);
    assert(r.result==C790_ISO_BUSY&&!writes&&quiet_calls==101&&cmd==0x106);
    r=setup();fail_mode=3;c790_iso_run(&o,&r);
    assert(r.result==C790_ISO_READBACK&&c790_iso_equal(win,original)&&cmd==0x106);
    r=setup();fail_mode=4;c790_iso_run(&o,&r);
    assert(r.result==C790_ISO_RESTORE_FATAL&&!(cmd&4u)&&cmdwrites==1);
    puts("CM5-U5D: disabled-master aperture rehearsal, reject, timeout, rollback and fatal restore passed");
    return 0;
}
