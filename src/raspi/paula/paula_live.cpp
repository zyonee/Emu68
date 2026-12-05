/*
 * Register-level live mirror of the original Akustikrausch Paula core.
 * MIT license in LICENSE. No Amiga hardware is driven from this file.
 */
#include "paula.h"
#include "paula_live.h"
#include "paula_mirror.h"
#include "paula_probe.h"
#include "paula_led_filter.h"

inline void *operator new(__SIZE_TYPE__, void *p) noexcept { return p; }

namespace {
alignas(amiga::Paula) unsigned char storage[sizeof(amiga::Paula)];
amiga::Paula *core = nullptr;
float master_gain = 1.0f;
float master_target = 1.0f;
uint32_t last_mixer = 0u;
unsigned waiting_for_cache = 0u;
float output_gate = 1.0f;
float last_left = 0.0f, last_right = 0.0f;
unsigned prefetch_countdown = 0u;
PaulaLedFilter led_filter;

amiga::Paula::Interp mixer_interp(uint32_t word) noexcept
{
    if (word & PM_BLEP) return amiga::Paula::Interp::Blep;
    if (word & PM_SINC) return amiga::Paula::Interp::Sinc;
    if (word & PM_CUBIC) return amiga::Paula::Interp::Cubic;
    if (word & PM_LINEAR) return amiga::Paula::Interp::Linear;
    return amiga::Paula::Interp::Nearest;
}

#ifdef PAULA_DMA_SYNC
/* AHI programs the next block before acknowledging AUD0. The previous
 * acknowledgement's programmed block is our candidate for the active one.
 * Require two successive alternating, matched stereo/multichannel blocks.
 * This is an opt-in heuristic, not a physical DMA pointer measurement. */
amiga::Paula::ChannelState previous[4]{};
unsigned previous_mask=0, alternating=0;
void reset_sync() { previous_mask=alternating=0; }
void sync_ack(uint16_t value) {
    if ((value & 0x8780u)!=0x0080u) return;
    amiga::Paula::ChannelState current[4];
    unsigned mask=0;
    for (unsigned ch=0;ch<4;++ch) {
        current[ch]=core->channelState(ch);
        if (current[ch].dmaEnabled) mask|=1u<<ch;
    }
    bool match=(mask==3u || mask==15u) && mask==previous_mask;
    for (unsigned ch=0;ch<4;++ch) if (mask & (1u<<ch)) {
        const auto &a=current[ch], &b=previous[ch];
        match=match && a.lenWords>=32 && a.lenWords<=2048 &&
            a.lenWords==current[0].lenWords && a.periodTicks==current[0].periodTicks &&
            a.periodTicks>=124 && a.periodTicks==b.periodTicks &&
            a.lenWords==b.lenWords && a.locPtr!=b.locPtr &&
            !(a.locPtr&1u) && a.locPtr<PAULA_MIRROR_CHIP_LIMIT &&
            b.locPtr<PAULA_MIRROR_CHIP_LIMIT &&
            b.locPtr+2u*b.lenWords<=PAULA_MIRROR_CHIP_LIMIT;
    }
    alternating=match ? (alternating<2u ? alternating+1u : 2u) : 0u;
    if (alternating>=2u) {
        for (unsigned ch=0;ch<4;++ch) if (mask & (1u<<ch)) {
            core->syncBlock(ch,previous[ch].locPtr,previous[ch].lenWords);
            paula_probe_add(PP_DMA_SYNC_CHANNELS,1);
        }
        paula_probe_add(PP_DMA_SYNC_GROUPS,1);
        prefetch_countdown=0;
    }
    for (unsigned ch=0;ch<4;++ch) previous[ch]=current[ch];
    previous_mask=mask;
}
#endif

#ifdef PAULA_DMA_BLOCK_QUEUE
/* AHI-like streaming protocol: complete LC/PER/VOL/LEN writes, AUD0 ack,
 * then a group DMACON SET. The first descriptor starts DMA normally;
 * subsequent complete descriptors are consumed exactly once per channel at
 * natural reload. Never restart a cursor or change source phase here.
 * CPU1 owns all state. On ambiguity, abandon until the next DMA transition. */
struct Block { uint32_t loc, words; };
struct BlockGroup { Block ch[4]; };
constexpr unsigned block_capacity=8;
BlockGroup blocks[block_capacity]{}, last_block{}, first_block{};
unsigned block_write=0, block_read[4]{}, block_mask=0, block_groups=0;
unsigned block_seen[4]{}, block_ack=0, block_period=0;
bool block_active=false, block_rejected=false;

void block_reset() {
    block_write=block_mask=block_groups=block_ack=block_period=0;
    block_active=block_rejected=false;
    for (unsigned ch=0;ch<4;++ch) block_seen[ch]=block_read[ch]=0;
}
void block_reject() {
    if (block_active) paula_probe_add(PP_BLOCK_FALLBACKS,1);
    block_active=false;
    block_rejected=true;
}
unsigned dma_mask(uint16_t dma) { return (dma&0x200u) ? dma&15u : 0u; }
void block_observe(uint32_t r, uint16_t value, uint16_t before) {
    const unsigned old=dma_mask(before), now=dma_mask(core->rawDmaCon());
    if (old!=now && old!=0) block_reset();
    if (!now && r==0x096u) { block_reset(); return; }
    if (r>=0xa0u && r<=0xd8u && !(r&1u)) {
        unsigned ch=(r-0xa0u)>>4, reg=(r&15u)>>1;
        if (reg<5) block_seen[ch]|=1u<<reg;
    }
    if (r==0x09cu && (value&0x8780u)==0x0080u) block_ack=1;
    if (r!=0x096u || !(value&0x8000u) || !(value&15u) || block_rejected) return;
    if ((now!=3u && now!=15u) || (value&15u)!=now || (old && old!=now)) {
        block_reject(); return;
    }
    BlockGroup group{};
    const auto c0=core->channelState(0);
    bool valid=block_ack && c0.periodTicks>=124 && c0.periodTicks<=1024 &&
        c0.lenWords>=32 && c0.lenWords<=2048;
    for (unsigned ch=0;ch<4;++ch) if (now&(1u<<ch)) {
        const auto c=core->channelState(ch);
        group.ch[ch]={c.locPtr,c.lenWords};
        valid=valid && block_seen[ch]==31u && c.dmaEnabled &&
            c.periodTicks==c0.periodTicks && c.lenWords==c0.lenWords &&
            c.volume==(ch<2?64u:1u) && !(c.locPtr&1u) &&
            c.locPtr<PAULA_MIRROR_CHIP_LIMIT &&
            c.locPtr+2u*c.lenWords<=PAULA_MIRROR_CHIP_LIMIT;
        for (unsigned j=0;j<ch;++j) if (now&(1u<<j)) {
            const auto b=group.ch[j];
            valid=valid && (c.locPtr+2u*c.lenWords<=b.loc || b.loc+2u*b.words<=c.locPtr);
        }
        if (block_groups) {
            valid=valid && c.locPtr!=last_block.ch[ch].loc;
        }
    }
    for (unsigned ch=0;ch<4;++ch) block_seen[ch]=0;
    block_ack=0;
    if (!valid) { block_reject(); return; }
    if (!block_groups) {
        if (old) { block_reject(); return; }
        block_mask=now; block_period=c0.periodTicks;
        first_block=last_block=group; block_groups=1;
        return;
    }
    if (now!=block_mask || c0.periodTicks!=block_period) { block_reject(); return; }
    /* The two addresses are kept separately from the circular FIFO. */
    static BlockGroup second_block{};
    if (block_groups==1u) second_block=group;
    else for (unsigned ch=0;ch<4;++ch) if (now&(1u<<ch)) {
        const auto &expected=(block_groups&1u)?second_block:first_block;
        if (group.ch[ch].loc!=expected.ch[ch].loc) { block_reject(); return; }
    }
    for (unsigned ch=0;ch<4;++ch) if (now&(1u<<ch))
        if (block_write-block_read[ch]>=block_capacity) { block_reject(); return; }
    blocks[block_write%block_capacity]=group;
    ++block_write; ++block_groups;
    last_block=group;
    block_active=true;
    paula_probe_add(PP_BLOCK_GROUPS,1);
}
void block_reload(int ch, uint32_t &loc, uint32_t &words) {
    if (!block_active || !(block_mask&(1u<<ch))) {
        /* A natural reload before recognition means we missed alignment. */
        if (block_groups && !block_active) block_reject();
        return;
    }
    if (block_read[ch]==block_write) { block_reject(); return; }
    const auto b=blocks[block_read[ch]++%block_capacity].ch[ch];
    paula_probe_add(PP_BLOCK_RELOADS,1);
    if (loc!=b.loc || words!=b.words) paula_probe_add(PP_BLOCK_DIFFERENT,1);
    loc=b.loc; words=b.words;
}
#endif


uint8_t read_sample(uint32_t address)
{
    return paula_mirror_read_byte(address);
}
void virtual_irq(uint16_t mask)
{
    paula_probe_add(PP_VIRTUAL_IRQS,1);
#ifdef PAULA_DIAGNOSTICS
    if (paula_diag_active()) for (unsigned ch=0;ch<4;++ch) if (mask & (0x80u<<ch)) {
        const auto state=core->fetchState(ch);
        paula_diag_event(1,mask,state.cursor,state.wordsLeft);
    }
#else
    (void)mask;
#endif
    /* The physical Paula remains the sole source of real audio IRQs. */
}
}

extern "C" void paula_live_filter_configure(unsigned mode)
{
    led_filter.configure(mode);
    paula_probe_set(PP_FILTER_MODE,led_filter.mode);
    paula_probe_set(PP_FILTER_HARDWARE,0);
    paula_probe_set(PP_FILTER_ACTIVE,led_filter.target());
}
extern "C" void paula_live_filter_hardware(unsigned on)
{
    led_filter.setHardware(on);
    paula_probe_set(PP_FILTER_HARDWARE,led_filter.hardware);
    paula_probe_set(PP_FILTER_ACTIVE,led_filter.target());
}
extern "C" int paula_live_filter_event(uint32_t address,uint16_t value,unsigned width)
{
    if (address!=PAULA_LED_EVENT) return 0;
    if (width==1 && value<=1) paula_live_filter_hardware(value);
    else paula_probe_add(PP_IGNORED,1);
    return 1;
}
extern "C" void paula_live_init(void)
{
    paula_live_filter_configure(PAULA_LED_AUTO);
    core = new (storage) amiga::Paula(amiga::kPalColorClockHz);
    core->setReadByteCallback(read_sample);
    core->setInterruptCallback(virtual_irq);
#ifdef PAULA_DMA_BLOCK_QUEUE
    core->setReloadCallback(block_reload);
    block_reset();
#endif
    const uint32_t defaults=paula_probe_get(PM_DEFAULTS);
    /* Apply startup levels before rendering the first frame; runtime changes
     * retain the existing output-only 2 ms ramps. */
    core->setStereoSeparation((float)((defaults>>7)&127u)*0.01f,true);
    core->setInterpolation(mixer_interp(defaults));
    master_gain = master_target = (float)(defaults&127u)*0.01f;
    last_mixer = 0u;
    waiting_for_cache=0u;
    output_gate=1.0f;
    last_left=last_right=0.0f;
    prefetch_countdown=0u;
#ifdef PAULA_DMA_SYNC
    reset_sync();
#endif
    for (unsigned ch=0;ch<4;++ch)
        paula_probe_set(PP_CHANNEL_BASE+ch*PP_CHANNEL_STRIDE+PP_CH_PER,1);
}

extern "C" void paula_live_reset(void)
{
    if (core) core->reset();
    led_filter.reset();
#ifdef PAULA_DMA_BLOCK_QUEUE
    block_reset();
#endif
    waiting_for_cache=0u;
    output_gate=1.0f;
    last_left=last_right=0.0f;
    prefetch_countdown=0u;
#ifdef PAULA_DMA_SYNC
    reset_sync();
#endif
    paula_probe_set(PP_DMACON,0);
    paula_probe_set(PP_INTENA,0);
    paula_probe_set(PP_INTREQ,0);
    paula_probe_set(PP_ADKCON,0);
    for (unsigned ch=0;ch<4;++ch) {
        const unsigned b=PP_CHANNEL_BASE+ch*PP_CHANNEL_STRIDE;
        paula_probe_set(b+PP_CH_LOC,0);
        paula_probe_set(b+PP_CH_LEN,0);
        paula_probe_set(b+PP_CH_PER,1);
        paula_probe_set(b+PP_CH_VOL,0);
        paula_probe_set(b+PP_CH_DAT,0);
        paula_probe_set(b+PP_CH_FLAGS,0);
    }
}

static void shadow_setclr(unsigned index, uint16_t value)
{
    uint32_t bits=paula_probe_get(index);
    if (value & 0x8000u) bits |= value & 0x7fffu;
    else bits &= ~(uint32_t)(value & 0x7fffu);
    paula_probe_set(index,bits);
}

extern "C" void paula_live_write(uint32_t address, uint16_t value)
{
    if (!core) return;
#if defined(PAULA_DMA_SYNC) || defined(PAULA_DMA_BLOCK_QUEUE)
    const uint16_t old_dma=core->rawDmaCon();
#endif
    core->writeRegister16(address,value);
#ifdef PAULA_DMA_BLOCK_QUEUE
    block_observe(address&0xfffu,value,old_dma);
#endif
#ifdef PAULA_DMA_SYNC
    if (((old_dma ^ core->rawDmaCon()) & 0x020fu)!=0) reset_sync();
    if ((address & 0xfffu)==0x09cu) sync_ack(value);
#endif
    paula_probe_add(PP_APPLIED,1);
    const uint32_t r=address & 0xfffu;

    if (r==0x096u) {
        shadow_setclr(PP_DMACON,value);
        const uint32_t dma=paula_probe_get(PP_DMACON);
        for (unsigned ch=0;ch<4;++ch)
            paula_probe_set(PP_CHANNEL_BASE+ch*PP_CHANNEL_STRIDE+PP_CH_FLAGS,
                            ((dma & 0x0200u) && (dma & (1u<<ch))) ? 1u : 0u);
    } else if (r==0x09au) shadow_setclr(PP_INTENA,value);
    else if (r==0x09cu) shadow_setclr(PP_INTREQ,value);
    else if (r==0x09eu) shadow_setclr(PP_ADKCON,value);
    else if (r>=0x0a0u && r<=0x0dau) {
        const unsigned ch=(r-0x0a0u)>>4;
        const unsigned reg=(r-0x0a0u)&15u;
        const unsigned b=PP_CHANNEL_BASE+ch*PP_CHANNEL_STRIDE;
        if (ch>=4u) return;
        if (reg==0u) {
            paula_probe_set(b+PP_CH_LOC,
                (paula_probe_get(b+PP_CH_LOC)&0xffffu)|((uint32_t)value<<16));
        } else if (reg==2u) {
            paula_probe_set(b+PP_CH_LOC,
                (paula_probe_get(b+PP_CH_LOC)&0xffff0000u)|value);
        } else if (reg==4u) paula_probe_set(b+PP_CH_LEN,value);
        else if (reg==6u) paula_probe_set(b+PP_CH_PER,value);
        else if (reg==8u) paula_probe_set(b+PP_CH_VOL,value&0x7fu);
        else if (reg==10u) {
            paula_probe_set(b+PP_CH_DAT,value);
            paula_probe_add(PP_AUDDAT_WRITES,1);
        } else paula_probe_add(PP_IGNORED,1);
        paula_probe_add(b+PP_CH_WRITES,1);
    } else paula_probe_add(PP_IGNORED,1);
}

extern "C" void paula_live_mixer_apply(void)
{
    if (!core) return;
    const uint32_t word=paula_probe_get(PM_REQUEST);
    if (word==last_mixer || !paula_mixer_valid(word)) return;
    const unsigned master=word&127u;
    const unsigned stereo=(word>>7)&127u;
    const unsigned muted=(word>>15)&15u;
    master_target=(float)master*0.01f;
    core->setStereoSeparation((float)stereo*0.01f);
    core->setInterpolation(mixer_interp(word));
    for(unsigned ch=0;ch<4u;++ch)
        core->setChannelMuted((int)ch,(muted&(1u<<ch))!=0u);
    last_mixer=word;
    /* Acknowledges adoption of the settings, not completion of gain ramps. */
    paula_probe_set(PM_APPLIED,word);
}

/* At most 1024 bytes per channel. This is a lookahead, not a bulk
 * sample upload: CPU0 remains the only physical Chip RAM reader. The loop
 * window is included when the remaining one-shot is shorter than 1024. */
extern "C" void paula_live_prefetch(void)
{
    if (!core) return;
    for (int ch=0;ch<4;++ch) {
        const amiga::Paula::FetchState f=core->fetchState(ch);
        if (!f.enabled) continue;
        uint32_t bytes=f.wordsLeft>512u ? 1024u : f.wordsLeft*2u;
        if (bytes)
            paula_mirror_prefetch(f.cursor,bytes);
        if (bytes<1024u && f.loopWords) {
            uint32_t remaining=1024u-bytes;
            const uint32_t loopbytes=f.loopWords>512u ? 1024u : f.loopWords*2u;
            if (remaining>loopbytes) remaining=loopbytes;
            paula_mirror_prefetch(f.loop,remaining);
        }
    }
}

extern "C" void paula_live_render(float *left, float *right, unsigned frames)
{
    if (!core) return;
    paula_live_mixer_apply();
    for (unsigned i=0;i<frames;++i) {
        /* Refresh ahead of the live cursor, including during recovery.
         * One full request sweep every 32 output frames; no busy waiting. */
        if (!prefetch_countdown) {
            paula_live_prefetch();
            prefetch_countdown=32u;
        }
        --prefetch_countdown;

        /* DMA time must advance even when sample data is unavailable.
         * The replay clock and physical Paula do not pause for cache misses.
         * Missing bytes are zero-filled by the cache; conceal the affected
         * output frame, but commit the DMA cursor, phase and virtual IRQs. */
        float l=0.0f, r=0.0f;
        paula_mirror_render_begin();
        core->render(&l,&r,1,48000.0);
        led_filter.process(l,r);
        if (paula_mirror_render_missed()) {
            if (!waiting_for_cache) {
                waiting_for_cache=1u;
                prefetch_countdown=0u;
            }
            paula_probe_add(PP_CACHE_WAIT_FRAMES,1u);
            /* Fade the last valid output to silence while DMA advances. */
            output_gate-=1.0f/96.0f;
            if (output_gate<0.0f) output_gate=0.0f;
            left[i]=last_left*output_gate;
            right[i]=last_right*output_gate;
            continue;
        }

        if (waiting_for_cache) {
            waiting_for_cache=0u;
            paula_probe_add(PP_CACHE_WAIT_RECOVERIES,1u);
        }
        float delta=master_target-master_gain;
        const float step=1.0f/96.0f;
        if(delta>step) delta=step;
        if(delta< -step) delta= -step;
        master_gain+=delta;
        l*=master_gain;
        r*=master_gain;
        last_left=l;
        last_right=r;
        if (output_gate<1.0f) {
            output_gate+=1.0f/96.0f;
            if (output_gate>1.0f) output_gate=1.0f;
        }
        left[i]=l*output_gate;
        right[i]=r*output_gate;
    }
    paula_probe_add(PP_RENDER_FRAMES,frames);
}
