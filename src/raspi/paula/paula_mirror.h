/* SPDX-License-Identifier: MIT
 * Experimental CPU-write Paula mirror. The physical Amiga is never driven
 * by this module. All sample-memory bus reads are serviced on CPU0.
 */
#ifndef EMU68_PAULA_MIRROR_H
#define EMU68_PAULA_MIRROR_H
#include <stdint.h>
#include <stddef.h>
#include "paula_led.h"
#ifdef __cplusplus
extern "C" {
#endif

#define PAULA_MIRROR_CHIP_LIMIT 0x200000u
#define PAULA_MIRROR_PAGE_SIZE 256u
#define PAULA_MIRROR_EVENT_CAPACITY 8192u

typedef struct {
    uint64_t ticks;
    uint32_t address;
    uint16_t value;
    uint8_t width;
    uint8_t reserved;
} paula_mirror_event;

/* Best-effort reconstruction after an incomplete event stream.
 * The producer keeps the latest observed register state even when its
 * event ring is full. Snapshot atomically discards older queued events.
 * It cannot reconstruct Copper writes or the physical DMA byte position.
 */
typedef struct {
    uint16_t reg[4][6];       /* LCH,LCL,LEN,PER,VOL,DAT */
    uint8_t seen[4];          /* bit per register */
    uint16_t dma, intena, intreq, adkcon;
    uint32_t seen_global;
    uint64_t ticks;
    uint32_t skipped;
    uint32_t dropped;
    unsigned led_on;
} paula_mirror_snapshot;

int paula_mirror_snapshot_take(paula_mirror_snapshot *snapshot);
uint32_t paula_mirror_pending(void);
/* CPU0 boot only. Return zero without arming capture on allocation failure. */
int paula_mirror_enable(void *(*allocate)(size_t));
#ifdef CM5_PAULA_CAPTURE_TEST
void paula_cm5_capture_reset(void);
#ifdef CM5_PAULA_CACHE_TEST
void paula_cm5_cache_command(uint32_t command);
void paula_cm5_cache_select(uint32_t offset);
uint32_t paula_cm5_cache_status(void);
uint32_t paula_cm5_cache_data(void);
#endif
#endif
#ifdef CM5_PAULA_HDMI
void paula_cm5_mirror_disable(void);
#endif
/* CPU0 only; seed also called after a guest hardware RESET. */
void paula_mirror_cia_seed(unsigned pra, unsigned ddra);
void paula_mirror_cia_write(uint32_t address, unsigned value);
void paula_mirror_capture(uint32_t address, uint32_t value, unsigned width);
#if defined(PAULA_HDMI) && defined(PAULA_DIAGNOSTICS)
/* Observe only existing aligned guest word reads; never issue a bus read. */
void paula_mirror_observe_read(uint32_t address, uint32_t value, unsigned width);
#if !defined(PAULA_SAMPLE_AUDIT) && !defined(PAULA_PCM_CAPTURE)
/* Compare completed guest Chip RAM reads to the live (not delayed) cache. */
void paula_mirror_observe_chip_read(uint32_t address, uint64_t hi, uint64_t lo, unsigned width);
#endif
void paula_mirror_ambiguous_write(uint32_t address, unsigned width);
#endif
void paula_mirror_write(uint32_t address, uint64_t hi, uint64_t lo, unsigned width);
void paula_mirror_invalidate(uint32_t address, unsigned width);
int paula_mirror_peek(paula_mirror_event *event);
void paula_mirror_pop(void);
uint32_t paula_mirror_dropped(void);
uint32_t paula_mirror_captured(void);

uint8_t paula_mirror_read_byte(uint32_t address);
#ifdef PAULA_SAMPLE_HISTORY
/* CPU audio worker: advance the delayed sample view before rendering.
 * Returns zero if due writes remain after the bounded drain. */
int paula_history_advance(uint64_t ticks);
#endif
/* Audio-worker-only frame tracking: detect synthetic zeros without changing
 * the existing byte callback ABI or performing a physical bus read. */
void paula_mirror_render_begin(void);
int paula_mirror_render_missed(void);
void paula_mirror_prefetch(uint32_t address, uint32_t length);
uint32_t paula_mirror_misses(void);
uint32_t paula_mirror_pages_ready(void);

/* Called only from the CPU0 JIT dispatcher. Returns immediately if idle. */
extern uint32_t paula_request_head, paula_request_tail;
#ifdef PAULA_EARLY_PREFETCH
extern uint32_t paula_early_head, paula_early_tail;
#endif
#ifdef CM5_PAULA_HDMI
extern uint32_t paula_cm5_enabled;
#endif
static inline __attribute__((always_inline)) int paula_mirror_pending_hint(void) {
#ifdef CM5_PAULA_HDMI
    /* A stopped worker may leave requests queued. Avoid saving the guest
     * register context on every dispatch after audio is disabled. */
    if (!__atomic_load_n(&paula_cm5_enabled,__ATOMIC_ACQUIRE)) return 0;
#endif
#ifdef PAULA_EARLY_PREFETCH
    if (__atomic_load_n(&paula_early_head,__ATOMIC_ACQUIRE) !=
        __atomic_load_n(&paula_early_tail,__ATOMIC_RELAXED)) return 1;
#endif
    return __atomic_load_n(&paula_request_head, __ATOMIC_ACQUIRE) !=
           __atomic_load_n(&paula_request_tail, __ATOMIC_RELAXED);
}
int paula_mirror_service_pending(void);
void paula_mirror_service(void);

#ifdef __cplusplus
}
#endif
#endif
