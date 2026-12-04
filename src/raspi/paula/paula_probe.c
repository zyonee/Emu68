/* SPDX-License-Identifier: MIT
 * Scalar diagnostic register bank. Never calls the Amiga bus or renderer.
 */
#include "paula_probe.h"

static uint32_t metrics[PAULA_PROBE_WORDS];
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

void paula_probe_init(void)
{
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i)
        __atomic_store_n(&metrics[i],0u,__ATOMIC_RELAXED);
    __atomic_store_n(&metrics[PM_REQUEST],PM_DEFAULT,__ATOMIC_RELEASE);
    __atomic_store_n(&metrics[PM_APPLIED],0u,__ATOMIC_RELEASE);
}

void paula_probe_set(unsigned index, uint32_t value)
{
    if ((index>=3u && index<PM_MAGIC) || index==PM_APPLIED ||
        (index>=PP_EARLY_REQUESTS && index<=PP_EARLY_LATE_BASELINES))
        __atomic_store_n(&metrics[index],value,
                         index==PM_APPLIED ? __ATOMIC_RELEASE : __ATOMIC_RELAXED);
}

void paula_probe_add(unsigned index, uint32_t value)
{
    if ((index>=3u && index<PM_MAGIC) ||
        (index>=PP_EARLY_REQUESTS && index<=PP_EARLY_LATE_BASELINES))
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
    if (index==PM_MAGIC) return PAULA_MIXER_MAGIC;
    if (index==PM_VERSION) return PAULA_MIXER_VERSION;
    if (index==PM_DEFAULTS) return PM_DEFAULT;
    if (index==PP_MAGIC) return PAULA_PROBE_MAGIC;
    if (index==PP_VERSION) return PAULA_PROBE_VERSION;
    if (index==PP_WORDS) return PAULA_PROBE_WORDS;
    if (index>=PAULA_PROBE_WORDS) return 0;
    return __atomic_load_n(&metrics[index],
        (index==PM_REQUEST || index==PM_APPLIED) ?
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
        if (value==1 && spins) {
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
    if (size==4 && address==PAULA_PROBE_BASE+PM_REQUEST*4u &&
        paula_mixer_valid((uint32_t)value))
        __atomic_store_n(&metrics[PM_REQUEST],(uint32_t)value,__ATOMIC_RELEASE);
    return 1;
}
