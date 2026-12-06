/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include "amiga/mixer_control.h"

static uint32_t read_probe(unsigned index)
{
    uint64_t value=0, hi=0;
    assert(paula_probe_bus_read(&value,&hi,4,PAULA_PROBE_BASE+4u*index));
    return (uint32_t)value;
}
static void write_probe(unsigned index,uint32_t value)
{
    assert(paula_probe_bus_write(value,4,PAULA_PROBE_BASE+4u*index));
}
int main(void)
{
    unsigned cases=0;
    static const unsigned levels[]={0,1,25,50,99,100};
    for (unsigned m=0;m<5;m++) for (unsigned mask=0;mask<16;mask++)
    for (unsigned v=0;v<sizeof(levels)/sizeof(*levels);v++)
    for (unsigned s=0;s<sizeof(levels)/sizeof(*levels);s++) {
        uint32_t old=paula_mixer_pack(levels[v],levels[s],m,mask), w;
        assert(mixer_mode(old)==m);
        for (unsigned n=0;n<=100;n++) {
            assert(mixer_edit(old,MIX_MASTER,n,&w));
            assert(w==paula_mixer_pack(n,levels[s],m,mask));
            assert(mixer_edit(old,MIX_STEREO,n,&w));
            assert(w==paula_mixer_pack(levels[v],n,m,mask));
            cases+=2;
        }
        for(unsigned n=0;n<5;n++) {
            assert(mixer_edit(old,MIX_RECONSTRUCTION,n,&w));
            assert(w==paula_mixer_pack(levels[v],levels[s],n,mask)); ++cases;
        }
        for(unsigned ch=0;ch<4;ch++) for(unsigned n=0;n<=1;n++) {
            assert(mixer_edit(old,(enum paula_mixer_field)(MIX_MUTE0+ch),n,&w));
            assert(w==paula_mixer_pack(levels[v],levels[s],m,(mask&~(1u<<ch))|(n<<ch))); ++cases;
        }
        w=0xdeadbeefu;
        assert(!mixer_edit(old,MIX_MASTER,101,&w) && w==0xdeadbeefu);
        assert(!mixer_edit(old,MIX_STEREO,UINT32_MAX,&w));
        assert(!mixer_edit(old,MIX_RECONSTRUCTION,5,&w));
        assert(!mixer_edit(old,MIX_MUTE3,2,&w));
        assert(!mixer_edit(old,MIX_DEFAULTS,0,&w));
        assert(!mixer_edit(old,(enum paula_mixer_field)99,0,&w));
        assert(!mixer_edit(0,MIX_MASTER,50,&w));
        assert(!mixer_edit(old,MIX_MASTER,50,NULL));
    }
    for(unsigned flags=0;flags<64;flags++)
        assert(mixer_running(flags)==((flags&7u)==7u && !(flags&24u)));
    assert(paula_probe_init_mixer("blep",5,73,61));
    assert(read_probe(PP_MAGIC)==PAULA_PROBE_MAGIC);
    assert(read_probe(PM_MAGIC)==PAULA_MIXER_MAGIC && read_probe(PM_VERSION)==5);
    const uint32_t defaults=paula_mixer_pack(73,61,4,0);
    assert(read_probe(PM_DEFAULTS)==defaults && read_probe(PM_REQUEST)==defaults);
    /* Simulate a CLI edit after the GUI's old display; use fresh request. */
    write_probe(PM_REQUEST,paula_mixer_pack(20,33,1,6));
    uint32_t w;
    assert(mixer_edit(read_probe(PM_REQUEST),MIX_MUTE0,1,&w));
    write_probe(PM_REQUEST,w);
    assert(read_probe(PM_REQUEST)==paula_mixer_pack(20,33,1,7));
    assert(read_probe(PM_APPLIED)!=w); /* only the audio worker acknowledges */
    paula_probe_set(PM_APPLIED,w);
    assert(read_probe(PM_APPLIED)==read_probe(PM_REQUEST));
    write_probe(PM_REQUEST,0);
    assert(read_probe(PM_REQUEST)==w);
    assert(mixer_edit(read_probe(PM_REQUEST),MIX_DEFAULTS,read_probe(PM_DEFAULTS),&w));
    write_probe(PM_REQUEST,w);
    assert(read_probe(PM_REQUEST)==defaults && read_probe(PM_APPLIED)!=defaults);
    assert(read_probe(PM_DEFAULTS)==defaults);
    printf("%u valid field edits; invalid values, all flags, fresh requests, boot defaults and worker acknowledgement passed\n",cases);
    return 0;
}
