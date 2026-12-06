/* Experimental Emu68 BCM2711 boot audio test. MPL-2.0.
 * Register layout reference: Linux vc4_hdmi_regs.h and bcm2711.dtsi.
 * No video/PHY/clock-tree writes. Firmware must already enable HDMI.
 */
#include <stdint.h>
#include <stdarg.h>
#include "support.h"
#include "devicetree.h"

extern void put_char(uint8_t c);
extern void *framebuffer;
extern uint32_t pitch, fb_width, fb_height, text_x, text_y;
static void diag_char(void *unused, char c)
{
    (void)unused;
    if (!framebuffer || fb_height < 21 || fb_width < 16) return;
    if (text_x >= (fb_width-8)/8) put_char(10);
    if (text_y >= (fb_height-5)/16) return;
    put_char((uint8_t)c);
}
static unsigned live_mode;
static void diag(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (!live_mode) vkprintf_pc(diag_char, 0, fmt, ap);
    va_end(ap);
    if (!live_mode) {
        va_start(ap, fmt);
        vkprintf(fmt, ap);
        va_end(ap);
    }
    if (!live_mode && framebuffer && pitch && fb_height)
        arm_flush_cache((uintptr_t)framebuffer, pitch*fb_height);
}


static uint64_t ticks(void)
{
    uint64_t v;
    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(v));
    return v;
}
static uint64_t frequency(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
}
static uintptr_t peripheral_base(void)
{
    of_node_t *soc = dt_find_node("/soc");
    if (!soc) return 0;
    of_property_t *p = dt_find_property(soc, "ranges");
    if (!p || !p->op_value) return 0;
    /* BCM2711: one bus cell, two parent cells, one size cell. */
    if (dt_get_property_value_u32(soc, "#address-cells", 0, 0) != 1 ||
        dt_get_property_value_u32(soc->on_parent, "#address-cells", 0, 0) != 2 ||
        dt_get_property_value_u32(soc, "#size-cells", 0, 0) != 1) return 0;
    const uint32_t *r = p->op_value;
    for (unsigned i = 0; i + 4 <= p->op_length / 4; i += 4)
        if (BE32(r[i]) == 0x7e000000 && BE32(r[i+1]) == 0 &&
            BE32(r[i+3]) >= 0x00f20100) return BE32(r[i+2]);
    return 0;
}
static int wait_bit(uintptr_t reg, uint32_t mask, int set, uint64_t timeout)
{
    uint64_t start = ticks();
    do {
        if (!!(rd32le(reg) & mask) == set) return 1;
    } while (ticks() - start < timeout);
    return 0;
}
static uint32_t subframe(int32_t sample, unsigned frame)
{
    static const uint8_t status[] = {4,0,0,2,0xdb};
    uint32_t v = ((uint32_t)sample & 0xffffffu) << 4;
    if (frame < 40 && (status[frame/8] & (1u << (frame%8)))) v |= 1u<<30;
    uint32_t p = v;
    p ^= p >> 16; p ^= p >> 8; p ^= p >> 4;
    if ((0x6996u >> (p & 15)) & 1) v |= 1u<<31;
    return v | (frame == 0 ? 15u : 0u);
}
#ifdef PAULA_HDMI
#include "paula_boot.h"
#include "paula/paula_live.h"
#include "paula/paula_mirror.h"
#include "paula/paula_replay.h"
#include "paula/paula_timed_frame.h"
#include "paula_probe.h"
static uint64_t virtual_ticks(void) {
    uint64_t v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v;
}
#ifdef PAULA_PROFILE
/* Serialize instruction execution around the sampled work intervals. This
 * adds overhead only to the explicitly profiled build. */
static uint64_t profile_ticks(void) {
    uint64_t v;
    __asm__ volatile("isb; mrs %0, cntvct_el0; isb" : "=r"(v) :: "memory");
    return v;
}
#endif
static int32_t poc_float_to_s24(float sample)
{
    if (sample > 1.0f) sample = 1.0f;
    if (sample < -1.0f) sample = -1.0f;
    return (int32_t)(sample * 8388607.0f);
}

typedef struct {
    uint32_t loc[4];
    uint16_t len[4];
    uint16_t dma;
} poc_live_state;

static void poc_prefetch_channel(const poc_live_state *state, unsigned ch)
{
    const uint32_t bytes = (state->len[ch] ? state->len[ch] : 65536u) * 2u;
    /* Only warm the beginning. The sample callback requests subsequent
     * pages as playback advances; never queue a whole 128 KiB sample. */
    paula_mirror_prefetch(state->loc[ch], bytes < 1024u ? bytes : 1024u);
}

/* Keep the original register ordering and SET/CLR semantics. This is a
 * virtual write only; the physical bus transaction has already happened. */
static void poc_apply_live_event(void *context,
                                 const paula_mirror_event *event)
{
    poc_live_state *state=context;
    if (paula_live_filter_event(event->address,event->value,event->width)) return;
    if (event->width != 1u && event->width != 2u) {
        paula_probe_add(PP_IGNORED,1);
        return;
    }
    if (event->width == 2u && (event->address & 1u)) {
        paula_probe_add(PP_IGNORED,1);
        return;
    }

    const uint32_t r = event->address & 0xffeu;
    const uint16_t value = event->width == 1u
        ? (uint16_t)((event->value & 255u) * 0x0101u)
        : event->value;

    if (r >= 0xa0u && r <= 0xdau) {
        const unsigned ch = (r - 0xa0u) >> 4;
        const unsigned reg = (r - 0xa0u) & 0x0fu;
        if (ch < 4u) {
            if (reg == 0u)
                state->loc[ch] = (state->loc[ch] & 0xffffu) |
                                 ((uint32_t)value << 16);
            else if (reg == 2u) {
                state->loc[ch] = (state->loc[ch] & 0xffff0000u) | value;
                if (state->len[ch])
                    poc_prefetch_channel(state, ch);
            } else if (reg == 4u) {
                state->len[ch] = value;
                poc_prefetch_channel(state, ch);
            }
        }
    } else if (r == 0x096u) {
        const uint16_t before = state->dma;
        if (value & 0x8000u)
            state->dma |= value & 0x7fffu;
        else
            state->dma &= (uint16_t)~(value & 0x7fffu);
        if (state->dma & 0x0200u) {
            for (unsigned ch = 0; ch < 4u; ++ch) {
                const uint16_t mask = (uint16_t)(0x0200u | (1u << ch));
                if ((state->dma & mask) == mask &&
                    (before & mask) != mask)
                    poc_prefetch_channel(state, ch);
            }
        }
    }

    paula_live_write(0xdff000u | r, value);
    if (r==0x096u || (r>=0x0a0u && r<=0x0dau &&
        ((r-0x0a0u)&15u)<=4u))
        paula_live_prefetch();
}

/* Recover from a lost event or excessive backlog without permanently
 * silencing HDMI. This reconstructs the latest CPU-observed register state,
 * not the exact internal DMA byte position of physical Paula. */
static int poc_restore_live_state(poc_live_state *state,
                                  paula_mirror_snapshot *snapshot)
{
    if (!paula_mirror_snapshot_take(snapshot))
        return 0;

    paula_probe_flag(PP_FLAG_CAPTURE_FAILED,1);
    paula_live_reset();
    paula_live_filter_hardware(snapshot->led_on);
    for (unsigned ch = 0; ch < 4u; ++ch) {
        state->loc[ch] = 0;
        state->len[ch] = 0;
    }
    state->dma = 0;

    /* Restore pointer/length/period/volume first. DMA is enabled last.
     * Do not replay AUDxDAT: a past CPU-fed word is not a persistent
     * configuration register, and the snapshot has no byte-phase state. */
    for (unsigned ch = 0; ch < 4u; ++ch) {
        for (unsigned reg = 0; reg < 5u; ++reg) {
            if (!(snapshot->seen[ch] & (1u << reg)))
                continue;
            const uint32_t address = 0xdff0a0u + ch * 16u + reg * 2u;
            paula_mirror_event event;
            event.address = address;
            event.value = snapshot->reg[ch][reg];
            event.width = 2u;
            event.reserved = 0;
            event.ticks = snapshot->ticks;
            poc_apply_live_event(state, &event);
        }
    }
    if (snapshot->seen_global & 2u)
        paula_live_write(0xdff09au, (uint16_t)(0x8000u | snapshot->intena));
    if (snapshot->seen_global & 4u)
        paula_live_write(0xdff09cu, (uint16_t)(0x8000u | snapshot->intreq));
    if (snapshot->seen_global & 8u)
        paula_live_write(0xdff09eu, (uint16_t)(0x8000u | snapshot->adkcon));
    if (snapshot->seen_global & 1u) {
        paula_mirror_event event;
        event.address = 0xdff096u;
        event.value = (uint16_t)(0x8000u | snapshot->dma);
        event.width = 2u;
        event.reserved = 0;
        event.ticks = snapshot->ticks;
        poc_apply_live_event(state, &event);
    }

    paula_probe_add(PP_RESYNCS,1u);
    paula_probe_add(PP_RESYNC_SKIPPED,snapshot->skipped);
    paula_probe_flag(PP_FLAG_CAPTURE_FAILED,0);
    return 1;
}

static void cm4_render(uintptr_t mai, uint64_t hz)
{
    paula_probe_set(PP_SAMPLE_RATE,48000u);
    paula_probe_set(PP_COUNTER_FREQ,(uint32_t)hz);
    paula_live_init();
    paula_live_filter_configure(paula_boot.filter);
    paula_live_analog_configure(paula_boot.analog);
    paula_probe_flag(PP_FLAG_HDMI_READY|PP_FLAG_RENDERING,1);
    poc_live_state state;
    for (unsigned ch=0;ch<4u;++ch) {
        state.loc[ch]=0;
        state.len[ch]=0;
    }
    state.dma=0;

    paula_mirror_event event;
    paula_mirror_snapshot snapshot;
    uint32_t frame=0;
    uint32_t frames_written=0;
    uint32_t last_drop=paula_mirror_dropped();
    unsigned recovery_pending=0;
    uint64_t last_report=virtual_ticks();
    const uint64_t frequency=hz;
    /* Register history is delayed, but Chip RAM cache writes are live.
     * Keep the delay shorter than typical streaming audio buffers.
     * 50 ms remains available for an otherwise identical A/B build. */
    const uint64_t latency=frequency*paula_boot.latency_ms/1000u;
    const uint64_t max_lag=frequency/4u;      /* 250 ms */
    paula_replay_clock clock;
    paula_replay_start(&clock,last_report,(uint32_t)frequency,latency);
    const int subframe_timing=paula_boot.timing==PAULA_TIMING_SUBFRAME;
    float left,right;
#ifdef PAULA_PROFILE
    uint64_t work_ticks=0, max_ticks=0;
    uint32_t prof_frames=0, over_budget=0;
    const uint64_t budget=frequency/48000u;
#endif

    for (;;) {
#ifdef PAULA_PROFILE
        const uint64_t work_start=profile_ticks();
#endif
        /* CPU1 owns the mixer. Adopt controls even while replay is recovering
         * or waiting for an audio frame; never perform bus I/O here. */
        paula_live_mixer_apply();
        uint64_t now=virtual_ticks();
        const uint32_t drops=paula_mirror_dropped();

        /* A lost event invalidates the exact register history. Reconstruct
         * the latest CPU-observed state instead of muting forever. Also
         * prevent a sustained backlog from reaching the ring's hard limit. */
        if (drops!=last_drop ||
            paula_mirror_pending()>=PAULA_MIRROR_EVENT_CAPACITY*3u/4u ||
            paula_replay_late(&clock,now,latency,max_lag))
            recovery_pending=1;

        if (recovery_pending) {
            paula_probe_flag(PP_FLAG_CAPTURE_FAILED,1);
            if (poc_restore_live_state(&state,&snapshot)) {
                /* Use the count captured with the snapshot. A new drop
                 * during restoration must trigger another recovery. */
                last_drop=snapshot.dropped;
                paula_replay_start(&clock,virtual_ticks(),
                                   (uint32_t)frequency,latency);
                recovery_pending=0;
            } else {
                paula_probe_add(PP_SNAPSHOT_RETRIES,1u);
            }
        }
        const unsigned recovering=recovery_pending;

        /* Do not run the renderer faster than its 48 kHz audio clock.
         * MAI FIFO backpressure remains the final output pacing source. */
#ifdef PAULA_PROFILE
        const uint64_t before_wait=profile_ticks();
#endif
        paula_replay_clock next_clock=clock;
        paula_replay_advance(&next_clock);
        const uint64_t deadline=(subframe_timing ? next_clock.tick : clock.tick)+latency;
        while (!recovering && !paula_replay_due(virtual_ticks(),deadline))
            __asm__ volatile("yield");
#ifdef PAULA_PROFILE
        const uint64_t after_wait=profile_ticks();
#endif

        left=right=0.0f;
        if (subframe_timing) {
            if (recovering || !paula_timed_frame(clock.tick,next_clock.tick,
                    &state,poc_apply_live_event,&left,&right)) {
                // A partial frame cannot be rolled back: use the existing
                // snapshot recovery before rendering again. Never publish
                // output with a partially advanced BLEP or cache history.
                recovery_pending=1;
                left=right=0.0f;
                paula_probe_add(PP_REPLAY_SILENT_FRAMES,1u);
            }
        } else {
            /* Apply events in timestamp order at the corresponding audio frame.
             * A bounded burst never monopolizes CPU1 indefinitely. If more
             * events are due, emit silence for this frame and continue draining
             * rather than rendering audio with an incomplete register state. */
            unsigned processed=0;
            while (!recovering && processed<PAULA_REPLAY_EVENT_BURST &&
                   paula_mirror_peek(&event)) {
                if (!paula_replay_due(clock.tick,event.ticks))
                    break;
                poc_apply_live_event(&state,&event);
                paula_mirror_pop();
                ++processed;
            }

            unsigned backlog=0;
            if (!recovering && paula_mirror_peek(&event) &&
                paula_replay_due(clock.tick,event.ticks))
                backlog=1;

#ifdef PAULA_SAMPLE_HISTORY
            /* Use exactly the same timestamp as register replay. A bounded
             * backlog emits silence using the existing recovery convention. */
            if (!recovering && !paula_history_advance(clock.tick)) backlog=1;
#endif
            /* The sample cache is asynchronous. A missing page returns zero and
             * requests a CPU0 refill; it never makes CPU1 touch the Amiga bus. */
            if (!recovering && !backlog)
                paula_live_render(&left,&right,1u);
            else
                paula_probe_add(PP_REPLAY_SILENT_FRAMES,1u);
        }

        const int32_t sample_l=poc_float_to_s24(left);
        const int32_t sample_r=poc_float_to_s24(right);
#ifdef PAULA_PCM_CAPTURE
        paula_diag_pcm(sample_l,sample_r);
#endif
#ifdef PAULA_SAMPLE_AUDIT
        if (paula_diag_active()) {
            if (left>1.0f || left< -1.0f || right>1.0f || right< -1.0f)
                paula_probe_add(PP_AUDIT_CLIPPED,1);
            if (paula_probe_get(PP_AUDIT_PCM)<1024u) {
                paula_probe_add(PP_AUDIT_PCM,1);
                paula_diag_event(1,PD_AUDIT_PCM,(uint32_t)sample_l,(uint32_t)sample_r);
            }
        }
#endif
        if (sample_l || sample_r)
            paula_probe_add(PP_NONZERO_FRAMES,1u);
        const uint32_t abs_l=(uint32_t)(sample_l<0 ? -sample_l : sample_l);
        const uint32_t abs_r=(uint32_t)(sample_r<0 ? -sample_r : sample_r);
        if (abs_l>paula_probe_get(PP_PEAK_LEFT))
            paula_probe_set(PP_PEAK_LEFT,abs_l);
        if (abs_r>paula_probe_get(PP_PEAK_RIGHT))
            paula_probe_set(PP_PEAK_RIGHT,abs_r);

#ifdef PAULA_PROFILE
        const uint64_t work=before_wait-work_start+profile_ticks()-after_wait;
        work_ticks+=work;
        if (work>max_ticks) max_ticks=work;
        ++prof_frames;
        if (work>budget) ++over_budget;
#endif
        /* Preserve the validated POC5 HDMI FIFO and IEC958 write sequence. */
        if (!wait_bit(mai,1u<<11,0,hz/4)) {
            paula_probe_set(PP_MAI_ERROR,2u);
            paula_probe_flag(PP_FLAG_MAI_FAILED,1);
            paula_probe_flag(PP_FLAG_RENDERING,0);
            wr32le(mai,0);
            return;
        }
        wr32le((mai+12),subframe(sample_l,frame));

        if (!wait_bit(mai,1u<<11,0,hz/4)) {
            paula_probe_set(PP_MAI_ERROR,2u);
            paula_probe_flag(PP_FLAG_MAI_FAILED,1);
            paula_probe_flag(PP_FLAG_RENDERING,0);
            wr32le(mai,0);
            return;
        }
        wr32le((mai+12),subframe(sample_r,frame));

        if (++frame==192u) frame=0;
        ++frames_written;
        paula_probe_set(PP_PCM_FRAMES,frames_written);
        clock=next_clock;

        now=virtual_ticks();
        if (now-last_report>=frequency) {
            const uint64_t target=clock.tick+latency;
            const uint64_t lag=paula_replay_due(now,target)
                ? now-target : 0;
            paula_probe_set(PP_REPLAY_LAG_US,
                (uint32_t)((lag*1000000u)/frequency));
            paula_probe_set(PP_MAI_CTL,rd32le(mai));
#ifdef PAULA_PROFILE
            paula_probe_set(PP_PROFILE_WORK_TICKS,(uint32_t)(work_ticks>UINT32_MAX?UINT32_MAX:work_ticks));
            paula_probe_set(PP_PROFILE_MAX_TICKS,(uint32_t)(max_ticks>UINT32_MAX?UINT32_MAX:max_ticks));
            paula_probe_set(PP_PROFILE_FRAMES,prof_frames);
            paula_probe_set(PP_PROFILE_OVER_BUDGET,over_budget);
            work_ticks=max_ticks=0;
            prof_frames=over_budget=0;
#endif
            last_report=now;
        }
    }
}

#endif

static void run_test(int live)
{
    uintptr_t base = peripheral_base();
    if (!base) { diag("[HDMI-TEST] BCM2711 mapping unavailable\n"); return; }
    unsigned port = PAULA_HDMI_PORT;
#ifdef PAULA_HDMI
    if (live) {
        if (!paula_boot.enabled) return;
        if (paula_boot.port_auto) {
            port=paula_boot_port(&paula_boot,
                !!(rd32le(base+0xf00700+0xbc)&(1u<<16)),
                !!(rd32le(base+0xf00700+0x5000+0xbc)&(1u<<16)));
        } else port=paula_boot.port;
    }
#else
    (void)live;
#endif
    uintptr_t hdmi = base + 0xf00700 + port * 0x5000;
    uintptr_t ram = base + 0xf01b00 + port * 0x5000 + 0x90;
    uintptr_t mai = base + 0xf20010 + port * 0x20;
    uint64_t hz = frequency();
    if (!hz) { diag("[HDMI-TEST] timer unavailable\n"); return; }
    diag("[HDMI-TEST] mapped base=%08x timer=%u\n", (unsigned)base, (unsigned)hz);
    for (unsigned port=0;port<2;port++) {
        uintptr_t h=base+0xf00700+port*0x5000;
        uintptr_t a=base+0xf20010+port*0x20;
        diag("Port %u: cfg=%08x status=%08x MAI=%08x\n", port, rd32le(h+0xbc), rd32le(h+0xc4), rd32le(a));
    }
    uint32_t cfg = rd32le(hdmi+0xbc);
    uint32_t ctl = rd32le(mai);
    diag("[HDMI-TEST] port=%u cfg=%08x ctl=%08x smp=%08x CTS=%08x\n", port, cfg, ctl, rd32le(mai+16), rd32le(hdmi+0xcc));
    if (!(cfg & (1u<<16)) || (ctl & 8u)) { diag("[HDMI-TEST] packet RAM disabled or audio busy; skipped\n"); return; }
    /* Explicit clocks: do not infer TMDS from framebuffer dimensions. */
    uint32_t cts = PAULA_HDMI_TMDS_HZ / 1000u;
    uint32_t n = PAULA_HDMI_AUDIO_HZ / 48000u;
    uint32_t m = 1;
    if (PAULA_HDMI_AUDIO_HZ % 48000u) { n = PAULA_HDMI_AUDIO_HZ / 12000u; m = 4; }
    if (!n || n > 0xffffffu || !cts || cts > 0xfffffu || (uint64_t)n*48000u != (uint64_t)PAULA_HDMI_AUDIO_HZ*m) { diag("[HDMI-TEST] unsupported clock ratio\n"); return; }
    uint32_t old[8] = {rd32le(mai+4),rd32le(mai+8),rd32le(mai+16),rd32le(hdmi+0x9c),rd32le(hdmi+0xa0),rd32le(hdmi+0xb8),rd32le(hdmi+0xc8),rd32le(hdmi+0xcc)};
    uint32_t oldcts1 = rd32le(hdmi+0xd0), packet[9];
    wr32le(hdmi+0xbc,cfg & ~16u);
    if (!wait_bit(hdmi+0xc4,16,0,hz/10)) { wr32le(hdmi+0xbc,cfg); diag("[HDMI-TEST] packet disable timeout\n"); return; }
    for (unsigned i=0;i<9;i++) packet[i]=rd32le(ram+4*i);
    wr32le(mai, 1u|512u|32768u|6u);
    wr32le(mai+16,(n<<8)|(m-1));
    wr32le(mai+8,(9u<<8)|(2u<<16));
    wr32le(mai+4,0x10101010u);
    wr32le(hdmi+0x9c,0x10);
    wr32le(hdmi+0xa0, (3u<<26)|3u);
    wr32le(hdmi+0xb8,(1u<<24)|(1u<<29)|(15u<<10)|3u);
    wr32le(hdmi+0xc8,(1u<<24)|6144u);
    wr32le(hdmi+0xcc,cts); wr32le(hdmi+0xd0,cts);
    wr32le(ram,0x000a0184); wr32le(ram+4,0x00000170);
    for(unsigned i=2;i<9;i++) wr32le(ram+4*i,0);
    wr32le(hdmi+0xbc,cfg|16u);
    unsigned frames=0;
    diag("[HDMI-TEST] N=%u M=%u CTS=%u\n", n,m,cts);
    if (wait_bit(hdmi+0xc4,16,1,hz/10)) {
        wr32le(mai,0x3028u);
#ifdef PAULA_HDMI
        if (live) {
            cm4_render(mai, hz);
        } else
#endif
        {
        uint64_t start=ticks();
        for (;frames<144000 && ticks()-start<4*hz;frames++) {
            /* 1 kHz triangle, about -30 dBFS; identical stereo channels. */
            unsigned phase=frames%48;
            int32_t sample=((int32_t)(phase<24?phase:48-phase)-12)*20000;
            uint32_t word=subframe(sample,frames%192);
            if (!wait_bit(mai,1u<<11,0,hz/100)) break;
            wr32le(mai+12,word);
            if (!wait_bit(mai,1u<<11,0,hz/100)) break;
            wr32le(mai+12,word);
        }
        }
    }
    else diag("[HDMI-TEST] packet enable timeout\n");
    diag("[HDMI-TEST] final MAI=%08x packet=%08x\n", rd32le(mai),rd32le(hdmi+0xc4));
    wr32le(mai,1u|512u); wr32le(mai,0);
    wr32le(hdmi+0xbc,cfg & ~16u);
    if (wait_bit(hdmi+0xc4,16,0,hz/10)) {
        for(unsigned i=0;i<9;i++) wr32le(ram+4*i,packet[i]);
        wr32le(hdmi+0xbc,cfg);
    }
    wr32le(mai+4,old[0]); wr32le(mai+8,old[1]); wr32le(mai+16,old[2]);
    wr32le(hdmi+0x9c,old[3]); wr32le(hdmi+0xa0,old[4]); wr32le(hdmi+0xb8,old[5]);
    wr32le(hdmi+0xc8,old[6]); wr32le(hdmi+0xcc,old[7]); wr32le(hdmi+0xd0,oldcts1);
    diag("[HDMI-TEST] submitted %u frames; continuing boot\n",frames);
}

void hdmi_cm4_test(void)
{
    text_x=0; text_y=0;
    diag("HDMI diagnostic stage 2.1\n");
    run_test(0);
    diag("Photograph this screen - boot resumes in 8 seconds\n");
    uint64_t hz=frequency(), start=ticks();
    while (hz && ticks()-start<8*hz) __asm__ volatile("yield");
}

#ifdef PAULA_HDMI
void hdmi_cm4_live(void)
{
    live_mode=1;
    run_test(1);
    paula_probe_flag(PP_FLAG_RENDERING|PP_FLAG_HDMI_READY,0);
    paula_probe_flag(PP_FLAG_MAI_FAILED,1);
}
#endif
