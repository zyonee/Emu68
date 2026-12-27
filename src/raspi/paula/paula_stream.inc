/* Shared Paula replay/render loop. Included by each HDMI transport. */
#ifdef PAULA_STREAM_HOST_TEST
extern uint64_t paula_stream_host_ticks(void);
static uint64_t virtual_ticks(void) { return paula_stream_host_ticks(); }
#define PAULA_STREAM_YIELD() ((void)0)
#else
#define PAULA_STREAM_YIELD() __asm__ volatile("yield")
static uint64_t virtual_ticks(void) {
    uint64_t v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v;
}
#endif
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

#ifdef CM5_PAULA_HDMI
static unsigned cm5_render(struct cm5_pcm *pcm, uint64_t hz)
#else
static void cm4_render(uintptr_t mai, uint64_t hz)
#endif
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
#ifdef CM5_PAULA_HDMI
    uint64_t guard=virtual_ticks();
#else
    uint32_t frame=0;
#endif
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
#ifdef CM5_PAULA_HDMI
        if (cm5_live_state()!=CM5_LIVE_RUN) return 8u;
        uint64_t check=virtual_ticks();
        if (check-guard>=hz/100u) {
            guard=check;
            if (!cm5_pcm_session_matches(pcm)) return 6u;
        }
#endif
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
            PAULA_STREAM_YIELD();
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
#ifdef CM5_PAULA_HDMI
        /* A partially accepted stereo frame must be retried unchanged. */
        uint64_t progress=virtual_ticks(), words=pcm->words;
        for (;;) {
            enum cm5_pcm_result r=cm5_pcm_submit(pcm,sample_l,sample_r);
            if (r==CM5_PCM_OK) break;
            if (r==CM5_PCM_FAULT) return 5u;
            uint64_t t=virtual_ticks();
            if (pcm->words!=words) { words=pcm->words; progress=t; }
            if (t-progress>=hz/100u) return 3u;
            PAULA_STREAM_YIELD();
        }
#else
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
#endif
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
#ifdef CM5_PAULA_HDMI
            paula_probe_set(PP_MAI_CTL,pcm->io->read(pcm->io->ctx,UINT64_C(0x107c720010)));
#else
            paula_probe_set(PP_MAI_CTL,rd32le(mai));
#endif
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


#undef PAULA_STREAM_YIELD
