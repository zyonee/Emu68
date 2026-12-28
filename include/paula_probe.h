/* SPDX-License-Identifier: MIT
 * PaulaProbe v1: read-only diagnostics over Emu68's existing debug hole.
 * Do not use this address for physical hardware on a non-Emu68 machine.
 */
#ifndef PAULA_PROBE_H
#define PAULA_PROBE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define PAULA_PROBE_BASE 0xDEADB000UL
#define PAULA_PROBE_MAGIC 0x5041554cUL
#define PAULA_PROBE_VERSION 1u
#define PAULA_PROBE_WORDS 128u

enum {
    PP_MAGIC=0, PP_VERSION, PP_WORDS, PP_FLAGS,
    PP_PCM_FRAMES, PP_CAPTURED, PP_DROPPED, PP_CONSUMED,
    PP_PENDING, PP_LAST_ADDR, PP_LAST_VALUE, PP_LAST_TICKS_LO,
    PP_LAST_TICKS_HI, PP_CACHE_MISSES, PP_CACHE_READY, PP_CACHE_PENDING,
    PP_CACHE_FETCHES, PP_CACHE_INVALIDATIONS, PP_CACHE_INVALID_ADDR,
    PP_APPLIED, PP_IGNORED, PP_AUDDAT_WRITES, PP_DMACON,
    PP_INTENA, PP_INTREQ, PP_ADKCON, PP_NONZERO_FRAMES,
    PP_PEAK_LEFT, PP_PEAK_RIGHT, PP_MAI_CTL, PP_MAI_ERROR,
    PP_SAMPLE_RATE, PP_COUNTER_FREQ, PP_RENDER_FRAMES,
    PP_SAMPLE_READS, PP_VIRTUAL_IRQS, PP_CACHE_REQUESTS,
    PP_CAPTURE_LOCK_DROPS, PP_CAPTURE_FULL_DROPS,
    PP_CACHE_STALE, PP_RESYNCS, PP_RESYNC_SKIPPED,
    PP_REPLAY_LAG_US, PP_REPLAY_SILENT_FRAMES, PP_SNAPSHOT_RETRIES,
    PP_CACHE_ZERO_RETURNS, PP_CACHE_MISS_READY,
    PP_CACHE_WAIT_FRAMES, PP_CACHE_WAIT_RECOVERIES, PP_CACHE_PREFETCH_PAGES,
    PP_CACHE_WRITE_BYTES,
    /* Retired stage 4F counters: retain slots 51/52 for the probe ABI. */
    PP_DMA_SYNC_GROUPS, PP_DMA_SYNC_CHANNELS,
    PP_AUDIT_WRITES, PP_AUDIT_BYTES, PP_AUDIT_PHYS_MISMATCH,
    PP_AUDIT_CACHE_MISMATCH, PP_AUDIT_READS, PP_AUDIT_PCM,
    PP_AUDIT_CLIPPED, PP_AUDIT_CORE_WORDS,
    PP_HISTORY_QUEUED_BYTES, PP_HISTORY_APPLIED_BYTES, PP_HISTORY_FAILURES
};
/* Mixer v5: atomic complete settings word.
 * bit31 valid, 0..6 master, 7..13 stereo, 14 linear, 15..18 mute mask, 19 cubic, 20 sinc, 21 BLEP.
 * Reconstruction modes are mutually exclusive. Nearest has no mode bit set.
 * The original diagnostic ABI remains unchanged.
 */
#define PAULA_MIXER_MAGIC 0x504d4958u
#define PAULA_MIXER_VERSION 5u
/* Kernel-published capability, NOT an overlay parameter. Six big-endian
 * cells on /emu68, present only in a Paula HDMI-capable firmware build. */
#define PAULA_MIXER_CAP_PROPERTY "zyonee,paula-mixer"
#define PAULA_MIXER_CAP_VALUES { PAULA_PROBE_MAGIC, PAULA_PROBE_BASE, \
    PAULA_PROBE_VERSION, PAULA_PROBE_WORDS, PAULA_MIXER_MAGIC, PAULA_MIXER_VERSION }
#define PM_MAGIC 96u
#define PM_VERSION 97u
#define PM_REQUEST 98u
#define PM_APPLIED 99u
#define PM_DEFAULTS 100u
#define PM_VALID 0x80000000u
#define PM_ALLOWED 0x803fffffu
#define PM_LINEAR (1u << 14)
#define PM_CUBIC (1u << 19)
#define PM_SINC (1u << 20)
#define PM_BLEP (1u << 21)
#define PM_INTERP_MASK (PM_LINEAR | PM_CUBIC | PM_SINC | PM_BLEP)
#define PM_DEFAULT (PM_VALID | 100u | (100u << 7))
static inline uint32_t paula_mixer_pack(unsigned master, unsigned stereo,
                                         unsigned interpolation, unsigned mute)
{
    return PM_VALID | (master & 127u) | ((stereo & 127u) << 7) |
           (interpolation == 1u ? PM_LINEAR : interpolation == 2u ? PM_CUBIC :
            interpolation == 3u ? PM_SINC : interpolation == 4u ? PM_BLEP : 0u) |
           ((mute & 15u) << 15);
}
static inline int paula_mixer_valid(uint32_t word)
{
    return (word & ~PM_ALLOWED) == 0u &&
           (word & PM_VALID) != 0u &&
           ((word & PM_INTERP_MASK) == 0u ||
            (word & PM_INTERP_MASK) == PM_LINEAR ||
            (word & PM_INTERP_MASK) == PM_CUBIC ||
            (word & PM_INTERP_MASK) == PM_SINC ||
            (word & PM_INTERP_MASK) == PM_BLEP) &&
           (word & 127u) <= 100u &&
           ((word >> 7) & 127u) <= 100u;
}

#define PP_CHANNEL_BASE 64u
#define PP_CHANNEL_STRIDE 8u
enum {
    PP_CH_LOC=0, PP_CH_LEN, PP_CH_PER, PP_CH_VOL,
    PP_CH_DAT, PP_CH_FLAGS, PP_CH_WRITES, PP_CH_RESERVED
};
#define PP_FLAG_ARMED 1u
#define PP_FLAG_HDMI_READY 2u
#define PP_FLAG_RENDERING 4u
#define PP_FLAG_CAPTURE_FAILED 8u
#define PP_FLAG_MAI_FAILED 16u
#define PP_FLAG_CACHE_WORKER 32u

/* CM5-P3.1 only: the CM5 experimental build excludes physical sample
 * audit, so reuse its inactive words 55..60. Guard words 51..54 remain
 * untouched. The signature distinguishes old snapshots and other builds. */
#define PP_CM5_BOOT_MAGIC 55u
#define PP_CM5_BOOT_STAGE 56u
#define PP_CM5_BOOT_FLAGS 57u
#define PP_CM5_BOOT_CPU2_RC 58u
#define PP_CM5_BOOT_CPU3_RC 59u
#define PP_CM5_BOOT_CPU1_RC 60u
#define CM5_BOOT_SIGNATURE 0x50334231u /* P3B1 */
enum {
    CM5_B_CONFIG=1, CM5_B_POLICY_REJECTED, CM5_B_REQUIRED_NOT_READY,
    CM5_B_ASYNC_LOG, CM5_B_AFFINITY_REJECTED, CM5_B_BOOT_LOCK_BUSY,
    CM5_B_STACK_FAILED, CM5_B_REQUEST_FAILED, CM5_B_CPU_ON_FAILED,
    CM5_B_READY_TIMEOUT, CM5_B_CPU1_READY, CM5_B_CAPTURE_FAILED,
    CM5_B_CAPTURE_READY, CM5_B_GO_FAILED, CM5_B_GO,
    CM5_B_OVERLAY_DISABLED
};
#define CM5_BF_PPC (1u<<0)
#define CM5_BF_REQUESTED (1u<<1)
#define CM5_BF_ALLOWED (1u<<2)
#define CM5_BF_CPU2_ATTEMPT (1u<<3)
#define CM5_BF_CPU2_ACK (1u<<4)
#define CM5_BF_CPU3_ATTEMPT (1u<<5)
#define CM5_BF_CPU3_ACK (1u<<6)
#define CM5_BF_AFFINITY (1u<<7)
#define CM5_BF_CPU1_ON (1u<<8)
#define CM5_BF_CAPTURE_ATTEMPT (1u<<9)
#define CM5_BF_RESET_DISARM (1u<<10)
#define CM5_BF_GO_ATTEMPT (1u<<11)
/* P3.2: CPU3 publishes these milestones with atomic OR, independently
 * of CPU0's observations. A late CPU3 can still update the report. */
#define CM5_BF_CPU3_ENTRY (1u<<12)
#define CM5_BF_CPU3_INIT_BEGIN (1u<<13)
#define CM5_BF_CPU3_INIT_DONE (1u<<14)
#define CM5_BF_CPU3_RELEASED (1u<<15)
#define CM5_BF_CPU3_TIMED_WAIT (1u<<16)
/* Sticky evidence over this Emu68 boot; never used as permission to rearm. */
#define CM5_BF_RESET_PPC_ACK (1u<<17)
#define CM5_BF_RESET_AUDIO_ACK (1u<<18)
#define CM5_BF_RESET_LINK_READY (1u<<19)
#define CM5_BF_RESET_REARMED (1u<<20)
#define CM5_BF_RESET_EXTENDED_WAIT (1u<<21)
#define CM5_BF_RESET_PPC_NOT_RUNNING (1u<<22)
#define CM5_BF_RESET_PPC_NO_CONTEXT (1u<<23)
#define CM5_BF_RESET_PPC_TIMEOUT_RUNNING (1u<<24)
#define CM5_BF_RESET_PPC_TIMEOUT_CLEANUP (1u<<25)
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
void paula_cm5_boot_flags_or(uint32_t bits);
#endif


/* Stage 4D: bounded trace, first 8192 records per stream. */
#define PD_MAGIC 101u
#define PD_CONTROL 102u
#define PD_COUNT0 103u
#define PD_COUNT1 104u
#define PD_SELECT 105u
#define PD_DATA 106u
#define PD_LOST0 107u
#define PD_LOST1 108u
#define PD_CAPACITY 8192u
/* Audit trace kinds (a=address or left PCM; b=packed bytes or right PCM). */
#define PD_AUDIT_PHYS 0xA0000001u
#define PD_AUDIT_READ 0xA0000002u
#define PD_AUDIT_PCM  0xA0000003u
#define PD_AUDIT_WORD 0xA0000010u /* + channel */
#define PD_PCM_COUNT 109u
#define PD_PCM_SELECT 110u
#define PD_PCM_DATA 111u
#define PD_PCM_LIMIT 240000u
#define PD_HISTORY_META 0xB0000010u /* + channel: address, length */
#define PD_HISTORY_DATA 0xB0000020u /* + channel: address, four bytes */
#define PD_HISTORY_SKIP 0xB0000030u /* + channel: address, length */
/* Stage 4J: cumulative counters in previously unused probe words. */
#define PP_EARLY_REQUESTS 112u
#define PP_EARLY_FETCHES 113u
#define PP_EARLY_PENDING_WRITE_BYTES 114u
#define PP_EARLY_LATE_BASELINES 115u
/* Stage 4K: completed streaming descriptors and natural reload selection. */
#define PP_BLOCK_GROUPS 116u
#define PP_BLOCK_RELOADS 117u
#define PP_BLOCK_DIFFERENT 118u
#define PP_BLOCK_FALLBACKS 119u
#define PP_FILTER_MODE 120u
#define PP_FILTER_HARDWARE 121u
#define PP_FILTER_ACTIVE 122u
/* Stage 6A: previous reporting interval, in architectural counter ticks.
 * Work excludes clock pacing and MAI FIFO waits. Zero when not compiled. */
#define PP_PROFILE_WORK_TICKS 123u
#define PP_PROFILE_MAX_TICKS 124u
#define PP_PROFILE_FRAMES 125u
#define PP_PROFILE_OVER_BUDGET 126u
#define PP_MIRROR_HEAP_BYTES 127u
/* Stage 7E readback discrepancies: a=physical masked value,
 * b=(known CPU-written bit mask << 16) | CPU-expected masked value.
 * These are observations, not synthetic register writes. */
#define PD_READBACK_DMA 0xC0000001u
#define PD_READBACK_ADK 0xC0000002u
/* Stage 7F: a=Chip RAM byte address, b=(live cache byte << 8)|physical byte.
 * A discrepancy is observation-time evidence, never a replay write. */
#define PD_READBACK_CHIP 0xC0000003u
#define PD_SIGNATURE 0x50444934u
/* CM5-D1: logical Chip RAM writes, low bits encode byte count (1..4). */
#define PD_CM5_CHIP_WRITE 0xD0000000u
#define PAULA_CM5_CAPTURE_CAP_PROPERTY "zyonee,paula-cm5-capture"
#define PAULA_CM5_CAPTURE_CAP_VALUES { PAULA_PROBE_MAGIC, PAULA_PROBE_BASE, \
    PAULA_PROBE_VERSION, PAULA_PROBE_WORDS, PD_SIGNATURE, 1u }
/* CM5-D2 only: reuse the inactive mixer slots, with a different signature.
 * The D1 device-tree capability must be verified before reading PC2_MAGIC.
 * No mixer is advertised by this build. Commands select aligned Chip pages. */
#define PC2_MAGIC 96u
#define PC2_COMMAND 97u
#define PC2_STATUS 98u
#define PC2_SELECT 99u
#define PC2_DATA 100u
#define PC2_SIGNATURE 0x50434432u
#define PC2_LOAD 0x10000000u
#define PC2_DROP 0x20000000u
#define PC2_IDLE 0u
#define PC2_PENDING 1u
#define PC2_READY 3u
#define PC2_FAILED 4u
#define PC2_REJECTED 5u
#ifdef CM5_PAULA_CAPTURE_TEST
void paula_cm5_reset_trace(void);
#endif
#ifdef PAULA_DIAGNOSTICS
void paula_diag_event(unsigned stream, uint32_t kind, uint32_t a, uint32_t b);
int paula_diag_active(void);
#ifdef PAULA_PCM_CAPTURE
void paula_diag_pcm(int32_t left, int32_t right);
#endif
#endif

#ifdef CM5_PAULA_HDMI
void paula_cm5_probe_reset_runtime(void);
#endif

/* Internal firmware APIs: atomic 32-bit scalar metrics, no bus I/O. */
/* Initialize before releasing the audio worker. The mode is a bounded DT
 * string including its terminating NUL. NULL/0 means no overlay. Invalid
 * values fall back to PM_DEFAULT and return zero. */
int paula_probe_init(const char *mode, uint32_t length);
int paula_probe_init_mixer(const char *mode, uint32_t length,
                           unsigned volume, unsigned stereo);
const char *paula_mixer_reconstruction_name(uint32_t word);
void paula_probe_set(unsigned index, uint32_t value);
void paula_probe_add(unsigned index, uint32_t value);
uint32_t paula_probe_get(unsigned index);
void paula_probe_flag(uint32_t mask, int enabled);

/* Called before the normal SYSReadValFromAddr handlers on Classic only. */
int paula_probe_bus_write(uint64_t value, int size, uint64_t address);
int paula_probe_bus_read(uint64_t *value, uint64_t *value2,
                         int size, uint64_t address);

#ifdef __cplusplus
}
#endif
#endif
