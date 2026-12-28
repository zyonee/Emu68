/* SPDX-License-Identifier: MIT
 * Scalar diagnostic register bank. Never calls the Amiga bus or renderer.
 */
#include "paula_probe.h"
#ifdef CM5_PAULA_CACHE_TEST
#include "paula_mirror.h"
#endif

static uint32_t metrics[PAULA_PROBE_WORDS];
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
/* CPU0 and CPU3 can publish independent startup flags concurrently. */
void paula_cm5_boot_flags_or(uint32_t bits)
{
    __atomic_fetch_or(&metrics[PP_CM5_BOOT_FLAGS],bits,__ATOMIC_RELAXED);
}
#endif
#ifdef PAULA_DIAGNOSTICS
/* Each stream has exactly one producer. Control never waits for a producer. */
static uint32_t trace[2][PD_CAPACITY][5];
static uint32_t count[2], lost[2], busy[2], active, selector;
#ifdef PAULA_PCM_CAPTURE
static int32_t pcm[PD_PCM_LIMIT][2];
static uint32_t pcm_count, pcm_selector;
void paula_diag_pcm(int32_t left, int32_t right)
{
    if (!__atomic_load_n(&active,__ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&busy[1],1,__ATOMIC_SEQ_CST);
    if (__atomic_load_n(&active,__ATOMIC_SEQ_CST)) {
        uint32_t n=__atomic_load_n(&pcm_count,__ATOMIC_RELAXED);
        if (n<PD_PCM_LIMIT) {
            pcm[n][0]=left; pcm[n][1]=right;
            __atomic_store_n(&pcm_count,n+1,__ATOMIC_RELEASE);
        }
    }
    __atomic_store_n(&busy[1],0,__ATOMIC_SEQ_CST);
}
#endif
int paula_diag_active(void)
{
    return __atomic_load_n(&active,__ATOMIC_ACQUIRE) != 0;
}
void paula_diag_event(unsigned stream, uint32_t kind, uint32_t a, uint32_t b)
{
#ifdef PAULA_PCM_CAPTURE
    if (stream==0 && (kind & 0xf0000000u)!=0xb0000000u) return;
#endif
#ifdef PAULA_SAMPLE_AUDIT
    /* Reserve the existing streams for sample evidence, not register noise. */
    if ((kind & 0xf0000000u)!=0xa0000000u) return;
#endif
    if (!__atomic_load_n(&active,__ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&busy[stream],1,__ATOMIC_SEQ_CST);
    if (__atomic_load_n(&active,__ATOMIC_SEQ_CST)) {
        uint32_t n=__atomic_load_n(&count[stream],__ATOMIC_RELAXED);
        if (n<PD_CAPACITY) {
            uint64_t ticks=0;
#if defined(__aarch64__)
            __asm__ volatile("mrs %0, cntvct_el0" : "=r"(ticks));
#endif
            trace[stream][n][0]=(uint32_t)(ticks>>32);
            trace[stream][n][1]=(uint32_t)ticks;
            trace[stream][n][2]=kind;
            trace[stream][n][3]=a;
            trace[stream][n][4]=b;
            __atomic_store_n(&count[stream],n+1,__ATOMIC_RELEASE);
        } else __atomic_add_fetch(&lost[stream],1,__ATOMIC_RELAXED);
    }
    __atomic_store_n(&busy[stream],0,__ATOMIC_SEQ_CST);
}

#endif

#ifdef CM5_PAULA_CAPTURE_TEST
/* Serialized CPU0 reset; no other trace producer in this mode. */
void paula_cm5_reset_trace(void)
{
    __atomic_store_n(&active,0,__ATOMIC_SEQ_CST);
    for (unsigned i=0;i<2;++i) {
        __atomic_store_n(&count[i],0,__ATOMIC_RELAXED);
        __atomic_store_n(&lost[i],0,__ATOMIC_RELAXED);
    }
    selector=0;
}
#endif

/* Keep the configuration vocabulary in one place. Exact matching also
 * rejects non-NUL-terminated properties and DT string lists. */
static const char *const reconstruction_names[] = {
    "nearest", "linear", "cubic", "sinc", "blep", "default"
};

static int mode_matches(const char *value, uint32_t length, const char *name)
{
    if (!value) return 0;
    uint32_t i=0;
    while (i<length && name[i] && value[i]==name[i]) ++i;
    return i<length && i+1u==length && name[i]==0 && value[i]==0;
}

const char *paula_mixer_reconstruction_name(uint32_t word)
{
    switch (word & PM_INTERP_MASK) {
        case PM_LINEAR: return reconstruction_names[1];
        case PM_CUBIC: return reconstruction_names[2];
        case PM_SINC: return reconstruction_names[3];
        case PM_BLEP: return reconstruction_names[4];
        default: return reconstruction_names[0];
    }
}

int paula_probe_init(const char *mode, uint32_t length)
{
    return paula_probe_init_mixer(mode,length,100,100);
}

int paula_probe_init_mixer(const char *mode, uint32_t length,
                           unsigned volume, unsigned stereo)
{
    uint32_t startup=PM_DEFAULT;
    int valid=(!mode && !length); /* overlay absent */
    for (unsigned i=0;i<6u;++i) {
        if (!mode_matches(mode,length,reconstruction_names[i])) continue;
        if (i<5u) startup=(PM_DEFAULT & ~PM_INTERP_MASK) |
                         (paula_mixer_pack(0,0,i,0) & PM_INTERP_MASK);
        valid=1;
        break;
    }
    /* Independent fallback for malformed percentages. Keep the resolved
     * reconstruction selection and all other bits unchanged. */
    startup=(startup & ~0x3fffu) | (volume<=100 ? volume : 100u) |
            ((stereo<=100 ? stereo : 100u)<<7);
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i) {
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
        /* Secondary startup occurs before mixer initialization. */
        if (i>=PP_CM5_BOOT_MAGIC && i<=PP_CM5_BOOT_CPU1_RC) continue;
#endif
        __atomic_store_n(&metrics[i],0u,__ATOMIC_RELAXED);
    }
    __atomic_store_n(&metrics[PM_DEFAULTS],startup,__ATOMIC_RELEASE);
    __atomic_store_n(&metrics[PM_REQUEST],startup,__ATOMIC_RELEASE);
    return valid;
}

#ifdef CM5_PAULA_HDMI
/* Worker is parked and CPU0 exclusively owns the mirror at reset. Keep
 * current/default mixer settings across a guest reboot, not stale counts. */
void paula_cm5_probe_reset_runtime(void)
{
#ifdef PAULA_DIAGNOSTICS
    __atomic_store_n(&active,0,__ATOMIC_SEQ_CST);
    for (unsigned i=0;i<2;++i) {
        __atomic_store_n(&count[i],0,__ATOMIC_RELAXED);
        __atomic_store_n(&lost[i],0,__ATOMIC_RELAXED);
    }
    selector=0;
#ifdef PAULA_PCM_CAPTURE
    __atomic_store_n(&pcm_count,0,__ATOMIC_RELAXED);
    pcm_selector=0;
#endif
#endif
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i) {
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
        if (i>=PP_CM5_BOOT_MAGIC && i<=PP_CM5_BOOT_CPU1_RC) continue;
#endif
        if (i!=PM_DEFAULTS && i!=PM_REQUEST)
            __atomic_store_n(&metrics[i],0,__ATOMIC_RELAXED);
    }
}
#endif

void paula_probe_set(unsigned index, uint32_t value)
{
    if ((index>=3u && index<PM_MAGIC) || index==PM_APPLIED ||
        (index>=PP_EARLY_REQUESTS && index<=PP_MIRROR_HEAP_BYTES))
        __atomic_store_n(&metrics[index],value,
                         index==PM_APPLIED ? __ATOMIC_RELEASE : __ATOMIC_RELAXED);
}

void paula_probe_add(unsigned index, uint32_t value)
{
    if ((index>=3u && index<PM_MAGIC) ||
        (index>=PP_EARLY_REQUESTS && index<=PP_FILTER_ACTIVE))
        __atomic_add_fetch(&metrics[index],value,__ATOMIC_RELAXED);
}

void paula_probe_flag(uint32_t mask, int enabled)
{
    if (enabled)
        __atomic_fetch_or(&metrics[PP_FLAGS],mask,__ATOMIC_RELAXED);
    else
        __atomic_fetch_and(&metrics[PP_FLAGS],~mask,__ATOMIC_RELAXED);
}

uint32_t paula_probe_get(unsigned index)
{
#ifdef PAULA_DIAGNOSTICS
#ifdef PAULA_PCM_CAPTURE
    if (index==PD_PCM_COUNT) return __atomic_load_n(&pcm_count,__ATOMIC_ACQUIRE);
    if (index==PD_PCM_DATA && !paula_diag_active() &&
        pcm_selector/2u<__atomic_load_n(&pcm_count,__ATOMIC_ACQUIRE))
        return (uint32_t)pcm[pcm_selector/2u][pcm_selector%2u];
#endif
    if (index==PD_MAGIC) return PD_SIGNATURE;
    if (index==PD_CONTROL) return __atomic_load_n(&active,__ATOMIC_ACQUIRE);
    if (index==PD_COUNT0 || index==PD_COUNT1) return __atomic_load_n(&count[index-PD_COUNT0],__ATOMIC_ACQUIRE);
    if (index==PD_LOST0 || index==PD_LOST1) return __atomic_load_n(&lost[index-PD_LOST0],__ATOMIC_RELAXED);
    if (index==PD_DATA) {
        unsigned stream=selector>>31, word=selector&0x7fffffffu;
        if (!__atomic_load_n(&active,__ATOMIC_ACQUIRE) && word/5<__atomic_load_n(&count[stream],__ATOMIC_ACQUIRE))
            return trace[stream][word/5][word%5];
        return 0;
    }
#endif
#ifdef CM5_PAULA_CACHE_TEST
    if (index==PC2_MAGIC) return PC2_SIGNATURE;
    if (index==PC2_STATUS) return paula_cm5_cache_status();
    if (index==PC2_DATA) return paula_cm5_cache_data();
#endif
#ifdef CM5_PAULA_CAPTURE_TEST
    if (index>=PM_MAGIC && index<=PM_DEFAULTS) return 0;
#else
    if (index==PM_MAGIC) return PAULA_MIXER_MAGIC;
    if (index==PM_VERSION) return PAULA_MIXER_VERSION;
#endif
    if (index==PP_MAGIC) return PAULA_PROBE_MAGIC;
    if (index==PP_VERSION) return PAULA_PROBE_VERSION;
    if (index==PP_WORDS) return PAULA_PROBE_WORDS;
    if (index>=PAULA_PROBE_WORDS) return 0;
    return __atomic_load_n(&metrics[index],
        (index==PM_REQUEST || index==PM_APPLIED || index==PM_DEFAULTS) ?
        __ATOMIC_ACQUIRE : __ATOMIC_RELAXED);
}

/* The existing Emu68 debug page 0xDEADB000 is deliberately unmapped.
 * The Amiga accesses only the first 512 bytes of that page.
 * Return CPU-native values; the existing JIT read path applies its normal
 * guest byte-order handling. No new MMU mapping or physical access.
 */
int paula_probe_bus_read(uint64_t *value, uint64_t *value2,
                         int size, uint64_t address)
{
    if (address<PAULA_PROBE_BASE ||
        address>=PAULA_PROBE_BASE+PAULA_PROBE_WORDS*4u)
        return 0;

    const uint32_t offset=(uint32_t)(address-PAULA_PROBE_BASE);
    if (value2) *value2=0;
    if (value) *value=0;
    if (!value) return 1;

    /* The Amiga CLI deliberately uses aligned 32-bit reads. Reject other
     * sizes without falling through to an unrelated physical bus handler. */
    if (size!=4 || (offset&3u)) return 1;
    *value=paula_probe_get(offset>>2);
    return 1;
}

/* Consume every access within the diagnostic page. Only a valid aligned
 * command is accepted. Never forward a rejected access to physical hardware.
 */
int paula_probe_bus_write(uint64_t value, int size, uint64_t address)
{
    if (address<PAULA_PROBE_BASE ||
        address>=PAULA_PROBE_BASE+PAULA_PROBE_WORDS*4u)
        return 0;
#ifdef PAULA_DIAGNOSTICS
#ifdef PAULA_PCM_CAPTURE
    if (size==4 && address==PAULA_PROBE_BASE+PD_PCM_SELECT*4u) pcm_selector=(uint32_t)value;
#endif
    if (size==4 && address==PAULA_PROBE_BASE+PD_SELECT*4u) selector=(uint32_t)value;
    if (size==4 && address==PAULA_PROBE_BASE+PD_CONTROL*4u) {
        __atomic_store_n(&active,0,__ATOMIC_SEQ_CST);
        /* Bounded wait: do not reset a stream still being published. */
        unsigned spins=100000;
        while ((__atomic_load_n(&busy[0],__ATOMIC_SEQ_CST) || __atomic_load_n(&busy[1],__ATOMIC_SEQ_CST)) && --spins) {}
        if (value==1 && spins
#if defined(PAULA_HDMI) || defined(CM5_PAULA_CAPTURE_TEST)
            && (paula_probe_get(PP_FLAGS)&PP_FLAG_ARMED)
#endif
        ) {
#ifdef PAULA_PCM_CAPTURE
            __atomic_store_n(&pcm_count,0,__ATOMIC_RELAXED);
#endif
#ifdef PAULA_SAMPLE_AUDIT
            for (unsigned i=PP_AUDIT_WRITES;i<=PP_AUDIT_CORE_WORDS;++i)
                paula_probe_set(i,0);
#endif
            for (unsigned i=0;i<2;++i) {
                __atomic_store_n(&count[i],0,__ATOMIC_RELAXED);
                __atomic_store_n(&lost[i],0,__ATOMIC_RELAXED);
            }
            __atomic_store_n(&active,1,__ATOMIC_SEQ_CST);
        }
    }
#endif
#ifdef CM5_PAULA_CACHE_TEST
    if (size==4 && address==PAULA_PROBE_BASE+PC2_COMMAND*4u)
        paula_cm5_cache_command((uint32_t)value);
    if (size==4 && address==PAULA_PROBE_BASE+PC2_SELECT*4u)
        paula_cm5_cache_select((uint32_t)value);
#endif
#ifndef CM5_PAULA_CAPTURE_TEST
    if (size==4 && address==PAULA_PROBE_BASE+PM_REQUEST*4u &&
        paula_mixer_valid((uint32_t)value))
        __atomic_store_n(&metrics[PM_REQUEST],(uint32_t)value,__ATOMIC_RELEASE);
#endif
    return 1;
}
