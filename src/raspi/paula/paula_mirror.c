/* SPDX-License-Identifier: MIT
 * Bounded event ring and asynchronous 2 MiB Chip RAM sample cache.
 * CPU1 owns the request queue; CPU0 owns physical sample reads.
 * No CPU1 GPIO, bus transactions, malloc, logging or blocking waits.
 */
#include "paula_mirror.h"
#include "paula_probe.h"

#define PAGE_COUNT (PAULA_MIRROR_CHIP_LIMIT / PAULA_MIRROR_PAGE_SIZE)
#define PAGE_MASK (PAULA_MIRROR_PAGE_SIZE - 1u)
#define REQUEST_CAPACITY PAGE_COUNT

static paula_mirror_event events[PAULA_MIRROR_EVENT_CAPACITY];
static uint32_t event_head, event_tail, event_lock;
#ifdef CM5_PAULA_HDMI
uint32_t paula_cm5_enabled;
#define enabled paula_cm5_enabled
#else
static uint32_t enabled;
#endif
static uint32_t captured, dropped;
/* Producer-owned register shadow, updated even when the event ring is full.
 * Only the producer lock protects writes; the consumer takes it briefly to
 * obtain a consistent snapshot and discard the obsolete queue prefix. */
static paula_mirror_snapshot latest;
/* CPU0 owns the latch; publish before trying the event lock so even a
 * dropped filter event can be recovered by the existing snapshot path. */
static unsigned cia_state;

#if defined(PAULA_HDMI) && defined(PAULA_DIAGNOSTICS)
/* CPU0-only diagnostic shadow, independent of event-ring drops and replay
 * latency. Only explicitly written bits are known. Not a hardware latch. */
static struct { uint16_t known, expected; } readback[2];
static void readback_reset(void)
{
    readback[0].known=readback[0].expected=0;
    readback[1].known=readback[1].expected=0;
}
static void readback_write(uint32_t address, uint16_t word, unsigned width)
{
    unsigned i;
    uint16_t mask;
    if (address==0xdff096u) { i=0; mask=0x020fu; }
    else if (address==0xdff09eu) { i=1; mask=0x00ffu; }
    else return;
    /* Do not assume unvalidated byte-lane semantics. */
    if (width!=2u) { readback[i].known=0; return; }
    const uint16_t bits=word & mask;
    readback[i].known |= bits;
    if (word & 0x8000u) readback[i].expected |= bits;
    else readback[i].expected &= (uint16_t)~bits;
}
void paula_mirror_ambiguous_write(uint32_t address,unsigned width)
{
    if (!__atomic_load_n(&enabled,__ATOMIC_RELAXED)) return;
    for (unsigned j=0;j<width;++j) {
        uint32_t reg=(address+j)&~1u;
        if (reg==0xdff096u) readback[0].known=0;
        if (reg==0xdff09eu) readback[1].known=0;
    }
}
void paula_mirror_observe_read(uint32_t address,uint32_t value,unsigned width)
{
    if (width!=2u || !__atomic_load_n(&enabled,__ATOMIC_RELAXED) ||
        !paula_diag_active()) return;
    unsigned i;
    if (address==0xdff002u) i=0;
    else if (address==0xdff010u) i=1;
    else return;
    const uint16_t known=readback[i].known;
    const uint16_t expected=readback[i].expected & known;
    const uint16_t actual=(uint16_t)value & known;
    if (actual!=expected)
        paula_diag_event(0,i?PD_READBACK_ADK:PD_READBACK_DMA,actual,
                         ((uint32_t)known<<16)|expected);
}
#endif

static void mirror_shadow_word(uint32_t address, uint16_t value)
{
    const uint32_t r = address & 0xffeu;
    uint16_t *global = 0;
    unsigned bit = 0;
    if (r == 0x096u) { global = &latest.dma; bit = 1u; }
    else if (r == 0x09au) { global = &latest.intena; bit = 2u; }
    else if (r == 0x09cu) { global = &latest.intreq; bit = 4u; }
    else if (r == 0x09eu) { global = &latest.adkcon; bit = 8u; }
    if (global) {
        if (value & 0x8000u) *global |= value & 0x7fffu;
        else *global &= (uint16_t)~(value & 0x7fffu);
        latest.seen_global |= bit;
        return;
    }
    if (r < 0x0a0u || r > 0x0dau) return;
    const unsigned ch = (r - 0x0a0u) >> 4;
    const unsigned reg = (r - 0x0a0u) & 15u;
    if (ch >= 4u || (reg & 1u) || reg > 10u) return;
    const unsigned index = reg >> 1;
    latest.reg[ch][index] = value;
    latest.seen[ch] |= (uint8_t)(1u << index);
}


#ifdef PAULA_SAMPLE_AUDIT
#ifdef PAULA_MIRROR_HOST_TEST
extern uint8_t paula_mirror_host_read(uint32_t address);
#define AUDIT_PHYSICAL_READ(a) paula_mirror_host_read(a)
#else
#include "../../pistorm/ps_protocol.h"
#define AUDIT_PHYSICAL_READ(a) ps_read_8_int(a)
#endif
#endif
/* Large buffers live in one boot-time allocation; no allocation in either
 * audio rendering or CPU0 dispatch. Small metadata stays in static BSS. */
static uint8_t *shadow;
/* 0 = missing, 1 = queued, 2 = loading, 3 = ready */
/* Low two bits are state, upper bits are the invalidation generation.
 * A single atomic CAS prevents a stale DMA snapshot becoming ready. */
static uint64_t page_meta[PAGE_COUNT];
/* Diagnostic only: renderer miss since the last successful publication. */
static uint8_t page_miss_seen[PAGE_COUNT];
/* Only CPU1 accesses this flag. The producer/worker never touches it. */
static unsigned render_miss;
void paula_mirror_render_begin(void) { render_miss=0; }
int paula_mirror_render_missed(void) { return render_miss!=0; }

static uint16_t requests[REQUEST_CAPACITY];
uint32_t paula_request_head, paula_request_tail;
#define request_head paula_request_head
#define request_tail paula_request_tail
static uint32_t misses, pages_ready, invalid_addresses;
#ifdef CM5_PAULA_CACHE_TEST
/* Only CPU0 may use the diagnostic interface. The renderer is absent. */
static uint32_t test_page, test_offset, test_status;
#endif
#ifdef PAULA_EARLY_PREFETCH
/* Separate CPU0-owned request ring. The original ring remains single
 * producer (audio core), and both share the per-page atomic claim. */
static uint16_t early_requests[REQUEST_CAPACITY];
uint32_t paula_early_head, paula_early_tail;
static void early_prefetch(uint32_t reg, uint16_t before_dma);
#endif

static uint32_t pending_requests(void)
{
    const uint32_t tail=__atomic_load_n(&request_tail,__ATOMIC_ACQUIRE);
    uint32_t n=__atomic_load_n(&request_head,__ATOMIC_ACQUIRE)-tail;
#ifdef PAULA_EARLY_PREFETCH
    const uint32_t early_tail=__atomic_load_n(&paula_early_tail,__ATOMIC_ACQUIRE);
    n+=__atomic_load_n(&paula_early_head,__ATOMIC_ACQUIRE)-early_tail;
#endif
    return n;
}

static uint64_t mirror_ticks(void)
{
#if defined(__aarch64__)
    uint64_t v;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    return v;
#elif defined(PAULA_MIRROR_HOST_TEST) && defined(PAULA_SAMPLE_HISTORY)
    extern uint64_t paula_mirror_host_ticks(void);
    return paula_mirror_host_ticks();
#else
    return 0;
#endif
}

#ifdef PAULA_SAMPLE_HISTORY
/* CPU0 publishes an immutable initial image for each ready page generation
 * and a FIFO of subsequent completed CPU writes. The audio worker alone
 * modifies replay_shadow. Keep the live cache for diagnostic comparisons
 * and as a safe fallback if history overflows. No extra physical reads. */
#define HISTORY_CAPACITY 32768u
#define HISTORY_BURST 512u
typedef struct {
    uint64_t ticks, meta;
    uint32_t address;
    uint8_t count, bytes[16];
} history_write;
static history_write *history_queue;
static uint8_t *history_base, *replay_shadow;
static uint64_t replay_meta[PAGE_COUNT];
static uint32_t history_head, history_tail, history_failed;
#ifdef PAULA_EARLY_PREFETCH
static uint64_t history_base_ticks[PAGE_COUNT], replay_base_ticks[PAGE_COUNT];
static uint8_t replay_late_seen[PAGE_COUNT];
static uint64_t history_clock;
#endif

static void history_fail(void)
{
    if (!__atomic_exchange_n(&history_failed,1u,__ATOMIC_ACQ_REL))
        paula_probe_add(PP_HISTORY_FAILURES,1u);
}

static void history_enqueue(const history_write *write)
{
    if (!write->count || __atomic_load_n(&history_failed,__ATOMIC_ACQUIRE)) return;
    const uint32_t h=history_head;
    if (h-__atomic_load_n(&history_tail,__ATOMIC_ACQUIRE)>=HISTORY_CAPACITY) {
        /* Never block CPU0 or silently lose a write. Revert to the original
         * live sample view for the rest of this boot. */
        history_fail();
        return;
    }
    history_queue[h & (HISTORY_CAPACITY-1u)]=*write;
    __atomic_store_n(&history_head,h+1u,__ATOMIC_RELEASE);
    paula_probe_add(PP_HISTORY_QUEUED_BYTES,write->count);
}

/* The baseline is written only while the page is loading. Atomic byte
 * reads and a second generation check protect against invalidation/refill
 * while copying. The consumer never publishes a partially copied page. */
static int history_prepare(unsigned page,uint64_t meta)
{
    if ((meta&3u)!=3u) return 0;
    if (replay_meta[page]==meta) return 1;
    const uint32_t start=page*PAULA_MIRROR_PAGE_SIZE;
    for (unsigned i=0;i<PAULA_MIRROR_PAGE_SIZE;++i)
        replay_shadow[start+i]=__atomic_load_n(&history_base[start+i],__ATOMIC_RELAXED);
#ifdef PAULA_EARLY_PREFETCH
    const uint64_t baseline=__atomic_load_n(&history_base_ticks[page],__ATOMIC_RELAXED);
#endif
    if (__atomic_load_n(&page_meta[page],__ATOMIC_ACQUIRE)!=meta) return 0;
#ifdef PAULA_EARLY_PREFETCH
    replay_base_ticks[page]=baseline;
    replay_late_seen[page]=0;
#endif
    replay_meta[page]=meta;
    return 1;
}

int paula_history_advance(uint64_t ticks)
{
#ifdef PAULA_EARLY_PREFETCH
    history_clock=ticks;
#endif
    if (!__atomic_load_n(&enabled,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&history_failed,__ATOMIC_ACQUIRE)) return 1;
    uint32_t t=history_tail;
    unsigned n=0, applied=0;
    while (n<HISTORY_BURST && t!=__atomic_load_n(&history_head,__ATOMIC_ACQUIRE)) {
        const history_write *w=&history_queue[t & (HISTORY_CAPACITY-1u)];
        if ((int64_t)(ticks-w->ticks)<0) break;
        const unsigned page=w->address/PAULA_MIRROR_PAGE_SIZE;
        const uint64_t meta=__atomic_load_n(&page_meta[page],__ATOMIC_ACQUIRE);
        if (meta==w->meta && history_prepare(page,meta)) {
            for (unsigned i=0;i<w->count;++i)
                replay_shadow[w->address+i]=w->bytes[i];
            applied+=w->count;
        }
        ++t; ++n;
    }
    __atomic_store_n(&history_tail,t,__ATOMIC_RELEASE);
    if (applied) paula_probe_add(PP_HISTORY_APPLIED_BYTES,applied);
    if (__atomic_load_n(&history_failed,__ATOMIC_ACQUIRE)) return 1;
    /* The producer cannot recycle the slot at t until it is consumed. */
    return t==__atomic_load_n(&history_head,__ATOMIC_ACQUIRE) ||
           (int64_t)(ticks-history_queue[t & (HISTORY_CAPACITY-1u)].ticks)<0;
}
#endif

#ifdef PAULA_PCM_CAPTURE
/* Snapshot the programmed next buffer at AUD0 acknowledgement. Cache only:
 * no extra physical bus transactions. Bound each channel to 512 bytes and
 * stop before the stream fills; snapshots are not proof of DMA ownership. */
static void history_snapshot(void)
{
    if (!paula_diag_active() || paula_probe_get(PD_COUNT0)>PD_CAPACITY-520u) return;
    for (unsigned ch=0;ch<4;++ch) {
        if (!(latest.dma & (1u<<ch))) continue;
        uint32_t a=((uint32_t)latest.reg[ch][0]<<16)|latest.reg[ch][1];
        uint32_t len=(uint32_t)latest.reg[ch][2]*2u;
        if (!len || len>512u || (a&1u) || a>=PAULA_MIRROR_CHIP_LIMIT ||
            len>PAULA_MIRROR_CHIP_LIMIT-a) continue;
        unsigned ready=1;
        for (uint32_t page=a/PAULA_MIRROR_PAGE_SIZE;page<=(a+len-1u)/PAULA_MIRROR_PAGE_SIZE;++page)
            if ((__atomic_load_n(&page_meta[page],__ATOMIC_ACQUIRE)&3u)!=3u) ready=0;
        if (!ready) { paula_diag_event(0,PD_HISTORY_SKIP+ch,a,len); continue; }
        paula_diag_event(0,PD_HISTORY_META+ch,a,len);
        for (uint32_t i=0;i<len;i+=4u) {
            uint32_t word=0;
            for (unsigned j=0;j<4;++j) {
                word<<=8;
                if (i+j<len) word|=__atomic_load_n(&shadow[a+i+j],__ATOMIC_ACQUIRE);
            }
            paula_diag_event(0,PD_HISTORY_DATA+ch,a+i,word);
        }
    }
}
#endif

static int is_audio_register(uint32_t address)
{
    const uint32_t r = address & 0xfffu;
    return (r >= 0xa0u && r <= 0xdbu) ||
           (r >= 0x96u && r <= 0x97u) ||
           (r >= 0x9au && r <= 0x9fu);
}

int paula_mirror_enable(void *(*allocate)(size_t))
{
    /* Called once on CPU0 before 68k execution and worker release. The
     * allocation is retained for this boot. Do not clear the large byte
     * arrays: metadata prevents access until each page/record is written. */
    size_t bytes = PAULA_MIRROR_CHIP_LIMIT;
#ifdef PAULA_SAMPLE_HISTORY
    bytes += 2u * PAULA_MIRROR_CHIP_LIMIT + sizeof(history_write)*HISTORY_CAPACITY;
#endif
    if (!shadow) {
        uint8_t *storage = allocate ? allocate(bytes) : 0;
        if (!storage) return 0;
        shadow = storage;
#ifdef PAULA_SAMPLE_HISTORY
        history_base = storage + PAULA_MIRROR_CHIP_LIMIT;
        replay_shadow = history_base + PAULA_MIRROR_CHIP_LIMIT;
        history_queue = (history_write *)(replay_shadow + PAULA_MIRROR_CHIP_LIMIT);
#endif
    }
    paula_probe_set(PP_MIRROR_HEAP_BYTES,(uint32_t)bytes);
    __atomic_store_n(&enabled, 0u, __ATOMIC_RELEASE);
    event_head = event_tail = event_lock = 0;
#if defined(PAULA_HDMI) && defined(PAULA_DIAGNOSTICS)
    readback_reset();
#endif
    __atomic_store_n(&cia_state,0u,__ATOMIC_RELAXED);
#ifdef PAULA_SAMPLE_HISTORY
    history_head=history_tail=history_failed=0;
    for (unsigned i=0;i<PAGE_COUNT;++i) replay_meta[i]=0;
#endif
    request_head = request_tail = 0;
#ifdef PAULA_EARLY_PREFETCH
    paula_early_head=paula_early_tail=0;
    history_clock=0;
#endif
    captured = dropped = misses = pages_ready = invalid_addresses = 0;
#ifdef CM5_PAULA_CACHE_TEST
    test_page = test_offset = test_status = 0;
#endif
    for (unsigned i = 0; i < sizeof(latest); ++i)
        ((unsigned char *)&latest)[i] = 0;
    for (unsigned i = 0; i < PAGE_COUNT; ++i) {
        page_meta[i] = 0;
        page_miss_seen[i] = 0;
    }
    __atomic_store_n(&enabled, 1u, __ATOMIC_RELEASE);
    paula_probe_flag(PP_FLAG_ARMED,1);
    return 1;
}

#ifdef CM5_PAULA_CAPTURE_TEST
void paula_cm5_capture_reset(void)
{
    if (!__atomic_load_n(&enabled,__ATOMIC_ACQUIRE)) return;
    paula_cm5_reset_trace();
    paula_probe_init(0,0);
    /* Existing allocation is retained; no reset-time allocation or bus I/O. */
    paula_mirror_enable(0);
}
#endif

#ifdef CM5_PAULA_HDMI
void paula_cm5_mirror_disable(void)
{
    __atomic_store_n(&enabled,0,__ATOMIC_RELEASE);
    paula_probe_flag(PP_FLAG_ARMED,0);
}
#endif

/* Caller holds event_lock. All events use the same replay timeline. */
static void mirror_enqueue_locked(uint32_t address, uint32_t value, unsigned width)
{
    latest.ticks = mirror_ticks();

    const uint32_t w = event_head;
    const uint32_t r = __atomic_load_n(&event_tail, __ATOMIC_ACQUIRE);
    if (w - r >= PAULA_MIRROR_EVENT_CAPACITY) {
        __atomic_add_fetch(&dropped, 1u, __ATOMIC_RELAXED);
        paula_probe_add(PP_DROPPED,1);
        paula_probe_add(PP_CAPTURE_FULL_DROPS,1);
    } else {
        paula_mirror_event *e =
            &events[w & (PAULA_MIRROR_EVENT_CAPACITY - 1u)];
        e->ticks = mirror_ticks();
        e->address = address;
        e->value = (uint16_t)value;
        e->width = (uint8_t)width;
        e->reserved = 0;
        __atomic_store_n(&event_head, w + 1u, __ATOMIC_RELEASE);
        __atomic_add_fetch(&captured, 1u, __ATOMIC_RELAXED);
        paula_probe_add(PP_CAPTURED,1);
        paula_probe_set(PP_LAST_ADDR,address);
        paula_probe_set(PP_LAST_VALUE,(uint16_t)value | ((width & 255u)<<16));
        paula_probe_set(PP_LAST_TICKS_LO,(uint32_t)e->ticks);
        paula_probe_set(PP_LAST_TICKS_HI,(uint32_t)(e->ticks>>32));
        paula_probe_set(PP_PENDING,w+1u-r);
    }
}

static void mirror_cia_update(unsigned state)
{
    if (!__atomic_load_n(&enabled,__ATOMIC_RELAXED)) return;
    const unsigned old=__atomic_load_n(&cia_state,__ATOMIC_RELAXED);
    __atomic_store_n(&cia_state,state,__ATOMIC_RELEASE);
    const unsigned on=paula_led_enabled(state);
    if (on==paula_led_enabled(old)) return;
    if (__atomic_exchange_n(&event_lock,1u,__ATOMIC_ACQUIRE)) {
        __atomic_add_fetch(&dropped,1u,__ATOMIC_RELAXED);
        paula_probe_add(PP_DROPPED,1);
        paula_probe_add(PP_CAPTURE_LOCK_DROPS,1);
        return;
    }
#ifdef PAULA_DIAGNOSTICS
    paula_diag_event(0,PAULA_LED_EVENT,on,1);
#endif
    mirror_enqueue_locked(PAULA_LED_EVENT,on,1);
    __atomic_store_n(&event_lock,0u,__ATOMIC_RELEASE);
}
void paula_mirror_cia_seed(unsigned pra,unsigned ddra)
{
#if defined(PAULA_HDMI) && defined(PAULA_DIAGNOSTICS)
    /* The existing boot and guest hardware RESET notification. */
    readback_reset();
#endif
    mirror_cia_update(paula_led_state(pra,ddra));
}
void paula_mirror_cia_write(uint32_t address,unsigned value)
{
    if (address!=PAULA_CIA_PRA && address!=PAULA_CIA_DDRA) return;
    mirror_cia_update(paula_led_write(__atomic_load_n(&cia_state,__ATOMIC_RELAXED),address,value));
}

void paula_mirror_capture(uint32_t address, uint32_t value, unsigned width)
{
    address &= 0xffffffu;
    if ((address & 0xfff000u) != 0xdff000u ||
        !is_audio_register(address) ||
        !__atomic_load_n(&enabled, __ATOMIC_RELAXED))
        return;

#if defined(PAULA_HDMI) && defined(PAULA_DIAGNOSTICS)
    /* Track completed CPU writes even when replay enqueue fails. */
    readback_write(address,(uint16_t)value,width);
#endif

    /* Never make a physical bus write wait for the audio renderer. */
    if (__atomic_exchange_n(&event_lock, 1u, __ATOMIC_ACQUIRE)) {
        __atomic_add_fetch(&dropped, 1u, __ATOMIC_RELAXED);
        paula_probe_add(PP_DROPPED,1);
        paula_probe_add(PP_CAPTURE_LOCK_DROPS,1);
        return;
    }

    /* The Classic byte bus replicates a byte onto both data lanes.
     * Preserve the original width in the event, but reconstruct the word
     * actually presented to Paula for the latest-register shadow. */
    const uint16_t word = width == 1u
        ? (uint16_t)((value & 255u) * 0x0101u) : (uint16_t)value;
#ifdef PAULA_DIAGNOSTICS
    /* Ignore master interrupt toggles and non-audio IRQ acknowledgements.
     * Keep all channel registers and DMA/ADK control writes. */
    const uint32_t reg = address & 0xffeu;
    if ((reg >= 0xa0u && reg <= 0xdau) || reg == 0x96u ||
        reg == 0x9eu || ((reg == 0x9au || reg == 0x9cu) && (word & 0x0780u)))
        paula_diag_event(0, address, word, width);
#endif
#ifdef PAULA_EARLY_PREFETCH
    const uint16_t before_dma=latest.dma;
#endif
    mirror_shadow_word(address, word);
#ifdef PAULA_EARLY_PREFETCH
    early_prefetch(address & 0xffeu,before_dma);
#endif
#ifdef PAULA_PCM_CAPTURE
    if ((address&0xffeu)==0x9cu && (word&0x8080u)==0x0080u)
        history_snapshot();
#endif
    mirror_enqueue_locked(address,value,width);
    __atomic_store_n(&event_lock, 0u, __ATOMIC_RELEASE);
}

int paula_mirror_peek(paula_mirror_event *event)
{
    const uint32_t r = event_tail;
    if (r == __atomic_load_n(&event_head, __ATOMIC_ACQUIRE))
        return 0;
    *event = events[r & (PAULA_MIRROR_EVENT_CAPACITY - 1u)];
    return 1;
}

void paula_mirror_pop(void)
{
    const uint32_t r = event_tail;
    if (r != __atomic_load_n(&event_head, __ATOMIC_ACQUIRE))
    {
        __atomic_store_n(&event_tail, r + 1u, __ATOMIC_RELEASE);
        paula_probe_add(PP_CONSUMED,1);
        paula_probe_set(PP_PENDING,
            __atomic_load_n(&event_head,__ATOMIC_ACQUIRE)-(r+1u));
    }
}

uint32_t paula_mirror_dropped(void)
{
    return __atomic_load_n(&dropped, __ATOMIC_RELAXED);
}

uint32_t paula_mirror_captured(void)
{
    return __atomic_load_n(&captured, __ATOMIC_RELAXED);
}

uint32_t paula_mirror_pending(void)
{
    return __atomic_load_n(&event_head, __ATOMIC_ACQUIRE) -
           __atomic_load_n(&event_tail, __ATOMIC_ACQUIRE);
}

int paula_mirror_snapshot_take(paula_mirror_snapshot *snapshot)
{
    if (!snapshot || !__atomic_load_n(&enabled, __ATOMIC_ACQUIRE))
        return 0;
    /* A bounded try-lock, never a wait on the physical bus producer. */
    if (__atomic_exchange_n(&event_lock, 1u, __ATOMIC_ACQUIRE))
        return 0;

    const uint32_t h = __atomic_load_n(&event_head, __ATOMIC_ACQUIRE);
    const uint32_t t = __atomic_load_n(&event_tail, __ATOMIC_RELAXED);
    *snapshot = latest;
    snapshot->led_on=paula_led_enabled(__atomic_load_n(&cia_state,__ATOMIC_ACQUIRE));
    snapshot->skipped = h - t;
    snapshot->dropped = __atomic_load_n(&dropped, __ATOMIC_RELAXED);

    /* CPU1 is the only consumer. Writes appended after releasing the lock
     * have a greater sequence number and remain available for replay. */
    __atomic_store_n(&event_tail, h, __ATOMIC_RELEASE);
    paula_probe_add(PP_CONSUMED, snapshot->skipped);
    paula_probe_set(PP_PENDING, 0u);
    __atomic_store_n(&event_lock, 0u, __ATOMIC_RELEASE);
    return 1;
}

static void request_page(unsigned page)
{
    if (page >= PAGE_COUNT) return;
    uint64_t old = __atomic_load_n(&page_meta[page], __ATOMIC_ACQUIRE);
    for (;;) {
        if ((old & 3u) != 0u) return;
        if (__atomic_compare_exchange_n(&page_meta[page], &old, old | 1u,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            break;
    }

    /* At most one outstanding request per page. The worker removes its
     * request before changing the page back to missing/ready. */
    const uint32_t w = request_head;
    requests[w & (REQUEST_CAPACITY - 1u)] = (uint16_t)page;
    __atomic_store_n(&request_head, w + 1u, __ATOMIC_RELEASE);
    paula_probe_add(PP_CACHE_REQUESTS,1);
    paula_probe_set(PP_CACHE_PENDING,pending_requests());
}

#ifdef PAULA_EARLY_PREFETCH
/* At most one outstanding request for a page across both rings. A CPU0
 * request only queues work, never reads Chip RAM inside the bus handler. */
static void early_request_page(unsigned page)
{
    uint64_t old=__atomic_load_n(&page_meta[page],__ATOMIC_ACQUIRE);
    while ((old&3u)==0u) {
        if (__atomic_compare_exchange_n(&page_meta[page],&old,old|1u,0,
                                        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
            uint32_t h=paula_early_head;
            early_requests[h & (REQUEST_CAPACITY-1u)]=(uint16_t)page;
            __atomic_store_n(&paula_early_head,h+1u,__ATOMIC_RELEASE);
            paula_probe_add(PP_CACHE_REQUESTS,1);
            paula_probe_add(PP_CACHE_PREFETCH_PAGES,1);
            paula_probe_add(PP_EARLY_REQUESTS,1);
            paula_probe_set(PP_CACHE_PENDING,pending_requests());
            return;
        }
    }
}

static void early_channel(unsigned ch)
{
    /* Do not use partial initial pointers or a length not yet programmed.
     * Like the delayed prefetch, bound work to the first 1024 bytes. */
    if ((latest.seen[ch]&7u)!=7u) return;
    const uint32_t a=((uint32_t)latest.reg[ch][0]<<16)|latest.reg[ch][1];
    if ((a&1u) || a>=PAULA_MIRROR_CHIP_LIMIT) return;
    uint32_t len=latest.reg[ch][2] ? (uint32_t)latest.reg[ch][2]*2u : 131072u;
    if (len>1024u) len=1024u;
    if (len>PAULA_MIRROR_CHIP_LIMIT-a) len=PAULA_MIRROR_CHIP_LIMIT-a;
    for (unsigned page=a/PAULA_MIRROR_PAGE_SIZE;
         page<=(a+len-1u)/PAULA_MIRROR_PAGE_SIZE;++page)
        early_request_page(page);
}

static void early_prefetch(uint32_t reg,uint16_t before_dma)
{
    if (reg>=0xa0u && reg<=0xd4u &&
        ((reg&15u)==2u || (reg&15u)==4u))
        early_channel((reg-0xa0u)>>4);
    else if (reg==0x96u && (latest.dma&0x0200u)) {
        for (unsigned ch=0;ch<4u;++ch) {
            const unsigned mask=0x0200u|(1u<<ch);
            if ((latest.dma&mask)==mask && (before_dma&mask)!=mask)
                early_channel(ch);
        }
    }
}
#endif

uint8_t paula_mirror_read_byte(uint32_t address)
{
    if (!shadow) return 0; /* unavailable until boot allocation */
    paula_probe_add(PP_SAMPLE_READS,1);
    if (address >= PAULA_MIRROR_CHIP_LIMIT) {
        ++invalid_addresses;
        paula_probe_add(PP_CACHE_INVALID_ADDR,1);
        return 0;
    }
    const unsigned page = address / PAULA_MIRROR_PAGE_SIZE;
    if ((__atomic_load_n(&page_meta[page], __ATOMIC_ACQUIRE) & 3u) != 3u) {
        render_miss=1;
        __atomic_store_n(&page_miss_seen[page],1u,__ATOMIC_RELAXED);
        request_page(page);
        ++misses;
        paula_probe_add(PP_CACHE_MISSES,1);
        paula_probe_add(PP_CACHE_ZERO_RETURNS,1);
        return 0;
    }
    /* Warm the next page just before the current page ends. This keeps
     * sample streaming lazy instead of prefetching an entire DMA buffer. */
    if ((address & PAGE_MASK) >= PAGE_MASK - 63u && page + 1u < PAGE_COUNT)
        request_page(page + 1u);
    uint8_t value=__atomic_load_n(&shadow[address], __ATOMIC_ACQUIRE);
#ifdef PAULA_SAMPLE_HISTORY
    if (!__atomic_load_n(&history_failed,__ATOMIC_ACQUIRE)) {
        const uint64_t meta=__atomic_load_n(&page_meta[page],__ATOMIC_ACQUIRE);
        if (history_prepare(page,meta)) {
            value=replay_shadow[address];
#ifdef PAULA_EARLY_PREFETCH
            /* One warning per generation, not one atomic increment per
             * sample. A baseline from the future is not necessarily wrong
             * (e.g. immutable MOD data), but is not historically proven. */
            if (!replay_late_seen[page] &&
                (int64_t)(history_clock-replay_base_ticks[page])<0) {
                replay_late_seen[page]=1;
                paula_probe_add(PP_EARLY_LATE_BASELINES,1);
            }
#endif
        }
        else {
            render_miss=1;
            request_page(page);
            ++misses;
            paula_probe_add(PP_CACHE_MISSES,1);
            paula_probe_add(PP_CACHE_ZERO_RETURNS,1);
            return 0;
        }
    }
#endif
#ifdef PAULA_SAMPLE_AUDIT
    if (paula_diag_active() && paula_probe_get(PP_AUDIT_READS)<1024u) {
        paula_probe_add(PP_AUDIT_READS,1);
        paula_diag_event(1,PD_AUDIT_READ,address,value);
    }
#endif
    return value;
}

#if defined(PAULA_HDMI) && defined(PAULA_DIAGNOSTICS) && !defined(PAULA_SAMPLE_AUDIT) && !defined(PAULA_PCM_CAPTURE)
/* CPU0 after a completed physical guest read. CPU0 also owns live-cache
 * writes and page loading, so compare only fully published ready pages.
 * Do not compare replay_shadow: it intentionally represents older time.
 * A mismatch does not reveal the writer or the time of its write. */
void paula_mirror_observe_chip_read(uint32_t address, uint64_t hi, uint64_t lo, unsigned width)
{
    if (address >= PAULA_MIRROR_CHIP_LIMIT ||
        (width!=1u && width!=2u && width!=4u && width!=8u && width!=16u) ||
        width > PAULA_MIRROR_CHIP_LIMIT-address ||
        !__atomic_load_n(&enabled,__ATOMIC_RELAXED) || !paula_diag_active()) return;
    for (unsigned i=0;i<width;++i) {
        const uint32_t a=address+i;
        if ((__atomic_load_n(&page_meta[a/PAULA_MIRROR_PAGE_SIZE],__ATOMIC_ACQUIRE)&3u)!=3u)
            continue;
        const unsigned shift=((width==16u?8u:width)-1u-(i&7u))*8u;
        const uint8_t physical=(uint8_t)((i>=8u?lo:hi)>>shift);
        const uint8_t cached=__atomic_load_n(&shadow[a],__ATOMIC_ACQUIRE);
        if (cached!=physical)
            paula_diag_event(0,PD_READBACK_CHIP,a,((uint32_t)cached<<8)|physical);
    }
}
#endif

void paula_mirror_prefetch(uint32_t address, uint32_t length)
{
    if (!shadow || address >= PAULA_MIRROR_CHIP_LIMIT || length == 0)
        return;
    if (length > PAULA_MIRROR_CHIP_LIMIT - address)
        length = PAULA_MIRROR_CHIP_LIMIT - address;
    const unsigned first = address / PAULA_MIRROR_PAGE_SIZE;
    const unsigned last = (address + length - 1u) / PAULA_MIRROR_PAGE_SIZE;
    for (unsigned page = first; page <= last; ++page) {
        if ((__atomic_load_n(&page_meta[page],__ATOMIC_ACQUIRE)&3u)==0u)
            paula_probe_add(PP_CACHE_PREFETCH_PAGES,1);
        request_page(page);
    }
}

void paula_mirror_invalidate(uint32_t address, unsigned width)
{
    address &= 0xffffffu;
    if (!__atomic_load_n(&enabled, __ATOMIC_RELAXED) ||
        address >= PAULA_MIRROR_CHIP_LIMIT || !width)
        return;
    unsigned first = address / PAULA_MIRROR_PAGE_SIZE;
    unsigned last = (address + width - 1u) / PAULA_MIRROR_PAGE_SIZE;
    if (last >= PAGE_COUNT) last = PAGE_COUNT - 1u;
    for (unsigned page = first; page <= last; ++page) {
        paula_probe_add(PP_CACHE_INVALIDATIONS,1);
        uint64_t old = __atomic_load_n(&page_meta[page], __ATOMIC_ACQUIRE);
        for (;;) {
            if ((old & 3u) == 0u) break;
            const uint64_t next = ((old + 4u) & ~3ULL) |
                                  ((old & 3u) == 3u ? 0u : (old & 3u));
            if (__atomic_compare_exchange_n(&page_meta[page], &old, next,
                                            0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                if ((old & 3u) == 3u) {
                    __atomic_sub_fetch(&pages_ready, 1u, __ATOMIC_RELAXED);
                    paula_probe_set(PP_CACHE_READY,
                        __atomic_load_n(&pages_ready,__ATOMIC_RELAXED));
                }
                break;
            }
        }
    }
}

#ifdef CM5_PAULA_CACHE_TEST
uint32_t paula_cm5_cache_status(void)
{
    if (test_status!=PC2_PENDING && test_status!=PC2_READY) return test_status;
    const unsigned state=__atomic_load_n(&page_meta[test_page/PAULA_MIRROR_PAGE_SIZE],
                                         __ATOMIC_ACQUIRE)&3u;
    return state==3u ? PC2_READY : state==0u ? PC2_FAILED : PC2_PENDING;
}

void paula_cm5_cache_command(uint32_t command)
{
    const uint32_t action=command&0xf0000000u;
    const uint32_t address=command&0x0fffffffu;
    /* CPU0 is both producer and consumer in D2; only one request can
     * be pending. Permit cancellation of exactly that request. */
    if (paula_cm5_cache_status()==PC2_PENDING) {
        if (action!=PC2_DROP || address!=test_page) return;
        uint64_t meta=__atomic_load_n(&page_meta[address/PAULA_MIRROR_PAGE_SIZE],
                                      __ATOMIC_ACQUIRE);
        if ((meta&3u)!=1u) return;
        __atomic_store_n(&request_tail,request_head,__ATOMIC_RELEASE);
        __atomic_store_n(&page_meta[address/PAULA_MIRROR_PAGE_SIZE],
                         (meta+4u)&~3ULL,__ATOMIC_RELEASE);
        paula_probe_set(PP_CACHE_PENDING,0);
        test_status=PC2_IDLE;
        return;
    }
    if (!__atomic_load_n(&enabled,__ATOMIC_ACQUIRE) ||
        address<PAULA_MIRROR_PAGE_SIZE || address>=PAULA_MIRROR_CHIP_LIMIT ||
        (address&PAGE_MASK) || (action!=PC2_LOAD && action!=PC2_DROP)) {
        test_status=PC2_REJECTED;
        return;
    }
    test_page=address;
    test_offset=0;
    if (action==PC2_DROP) {
        paula_mirror_invalidate(address,PAULA_MIRROR_PAGE_SIZE);
        test_status=PC2_IDLE;
    } else {
        /* Same demand queue and page publication as the live renderer.
         * No bus accesses occur inside the probe write handler. */
        paula_mirror_prefetch(address,PAULA_MIRROR_PAGE_SIZE);
        test_status=PC2_PENDING;
    }
}

void paula_cm5_cache_select(uint32_t offset) { test_offset=offset; }

uint32_t paula_cm5_cache_data(void)
{
    if (paula_cm5_cache_status()!=PC2_READY ||
        test_offset>PAULA_MIRROR_PAGE_SIZE-4u || (test_offset&3u)) return 0;
    uint32_t word=0;
    for (unsigned i=0;i<4;++i)
        word=(word<<8)|__atomic_load_n(&shadow[test_page+test_offset+i],__ATOMIC_ACQUIRE);
    return word;
}
#endif

/* CPU0 is the sole writer and physical page loader. A queued or missing
 * page will be fetched from the bus after this completed CPU write; do
 * not publish a partially known page. Ready pages stay ready. Atomic
 * byte stores match the renderer's atomic byte loads. */
void paula_mirror_write(uint32_t address, uint64_t hi, uint64_t lo, unsigned width)
{
    if (!__atomic_load_n(&enabled, __ATOMIC_RELAXED) ||
        address >= PAULA_MIRROR_CHIP_LIMIT)
        return;
    if (width != 1u && width != 2u && width != 4u &&
        width != 8u && width != 16u) {
        paula_mirror_invalidate(address, width);
        return;
    }
#ifdef CM5_PAULA_CAPTURE_TEST
    /* Posted Split-Bus writes: this is logical write evidence, not a
     * claim that the FPGA has completed the physical transaction. */
    if (paula_diag_active()) {
        for (unsigned i=0;i<width && address+i<PAULA_MIRROR_CHIP_LIMIT;) {
            unsigned start=i;
            uint32_t word=0;
            do {
                unsigned shift=((width==16u?8u:width)-1u-(i&7u))*8u;
                word=(word<<8)|(uint8_t)((i>=8u?lo:hi)>>shift);
                ++i;
            } while (i-start<4u && i<width && address+i<PAULA_MIRROR_CHIP_LIMIT);
            paula_diag_event(0,PD_CM5_CHIP_WRITE|(i-start),address+start,word);
        }
    }
#endif
    unsigned count = 0;
#ifdef PAULA_EARLY_PREFETCH
    unsigned pending_bytes=0;
#endif
#ifdef PAULA_SAMPLE_HISTORY
    history_write write={0};
    const uint64_t timestamp=mirror_ticks();
    const int preserve=!__atomic_load_n(&history_failed,__ATOMIC_ACQUIRE);
#endif
#ifdef PAULA_SAMPLE_AUDIT
    /* CPU0, after the completed physical write. Sample one eligible write
     * per 256; at most 16 extra byte transactions per selected write. */
    const int auditing=paula_diag_active();
    const int selected=auditing && ((paula_probe_get(PP_AUDIT_WRITES)&255u)==0u);
#endif
    for (unsigned i = 0; i < width && address + i < PAULA_MIRROR_CHIP_LIMIT; ++i) {
        const uint32_t a = address + i;
        const uint64_t meta=__atomic_load_n(&page_meta[a / PAULA_MIRROR_PAGE_SIZE],
                                            __ATOMIC_ACQUIRE);
        if ((meta & 3u) != 3u) {
#ifdef PAULA_EARLY_PREFETCH
            if ((meta&3u)!=0u) ++pending_bytes;
#endif
            continue;
        }
        const unsigned shift = ((width == 16u ? 8u : width) - 1u - (i & 7u)) * 8u;
        const uint64_t part = i >= 8u ? lo : hi;
        __atomic_store_n(&shadow[a], (uint8_t)(part >> shift), __ATOMIC_RELEASE);
        ++count;
#ifdef PAULA_SAMPLE_HISTORY
        if (preserve) {
            if (write.count && (a!=write.address+write.count ||
                a/PAULA_MIRROR_PAGE_SIZE!=write.address/PAULA_MIRROR_PAGE_SIZE ||
                write.meta!=meta)) {
                history_enqueue(&write);
                write.count=0;
            }
            if (!write.count) {
                write.ticks=timestamp; write.meta=meta; write.address=a;
            }
            write.bytes[write.count++]=(uint8_t)(part >> shift);
        }
#endif
#ifdef PAULA_SAMPLE_AUDIT
        if (selected) {
            const uint8_t expected=(uint8_t)(part >> shift);
            const uint8_t physical=(uint8_t)AUDIT_PHYSICAL_READ(a);
            const uint8_t cached=__atomic_load_n(&shadow[a],__ATOMIC_ACQUIRE);
            paula_probe_add(PP_AUDIT_BYTES,1);
            if (physical!=expected) paula_probe_add(PP_AUDIT_PHYS_MISMATCH,1);
            if (cached!=physical) paula_probe_add(PP_AUDIT_CACHE_MISMATCH,1);
            paula_diag_event(0,PD_AUDIT_PHYS,a,((uint32_t)expected<<16)|((uint32_t)physical<<8)|cached);
        }
#endif
    }
#ifdef PAULA_SAMPLE_AUDIT
    if (auditing && count) paula_probe_add(PP_AUDIT_WRITES,1);
#endif
#ifdef PAULA_SAMPLE_HISTORY
    if (preserve) history_enqueue(&write);
#endif
#ifdef PAULA_EARLY_PREFETCH
    if (pending_bytes) paula_probe_add(PP_EARLY_PENDING_WRITE_BYTES,pending_bytes);
#endif
    if (count) paula_probe_add(PP_CACHE_WRITE_BYTES, count);
}

uint32_t paula_mirror_misses(void) { return misses; }
uint32_t paula_mirror_pages_ready(void)
{
    return __atomic_load_n(&pages_ready, __ATOMIC_RELAXED);
}

int paula_mirror_service_pending(void)
{
    return __atomic_load_n(&enabled, __ATOMIC_ACQUIRE) &&
           paula_mirror_pending_hint();
}

#ifdef PAULA_MIRROR_HOST_TEST
extern uint8_t paula_mirror_host_read(uint32_t address);
#define PHYSICAL_READ(a) paula_mirror_host_read(a)
#else
#include "../../pistorm/ps_protocol.h"
#if PISTORM_WRITE_BUFFER
#error "POC7 requires the unbuffered Classic bus; CPU1 is reserved for audio"
#endif
#define PHYSICAL_READ(a) ps_read_8_int(a)
#endif

static void paula_mirror_service_one(void)
{
    if (!paula_mirror_service_pending()) return;

    /* Prefer demand reads from the renderer over speculative early reads.
     * Both queues are consumed only at the existing CPU0 dispatch point. */
    uint32_t *tail=&request_tail;
    const uint16_t *queue=requests;
#ifdef PAULA_EARLY_PREFETCH
    const int early=request_tail==__atomic_load_n(&request_head,__ATOMIC_ACQUIRE);
    if (early) {
        tail=&paula_early_tail;
        queue=early_requests;
        if (*tail==__atomic_load_n(&paula_early_head,__ATOMIC_ACQUIRE)) return;
    }
#endif
    const unsigned page = queue[*tail & (REQUEST_CAPACITY - 1u)];
    uint64_t meta = __atomic_load_n(&page_meta[page], __ATOMIC_ACQUIRE);
    for (;;) {
        if ((meta & 3u) != 1u) {
            __atomic_store_n(tail,*tail+1u,__ATOMIC_RELEASE);
            paula_probe_set(PP_CACHE_PENDING,pending_requests());
            return;
        }
        const uint64_t loading = (meta & ~3ULL) | 2u;
        if (__atomic_compare_exchange_n(&page_meta[page], &meta, loading,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            break;
    }
    const uint64_t expected = (meta & ~3ULL) | 2u;
    paula_probe_flag(PP_FLAG_CACHE_WORKER,1);
    const uint32_t address = page * PAULA_MIRROR_PAGE_SIZE;

    /* Only CPU0 invokes this function, at an ordinary guest dispatch point.
     * On CM5 with PPC enabled the outer service holds the existing guest
     * bus ticket until all cache and history metadata is published. */
#if defined(CM5_PAULA_CACHE_TEST) || defined(CM5_PAULA_HDMI)
    uint8_t page_data[PAULA_MIRROR_PAGE_SIZE];
#ifdef PAULA_MIRROR_HOST_TEST
    extern int paula_cm5_host_read_page(uint32_t, uint8_t *);
#define CM5_READ_PAGE paula_cm5_host_read_page
#else
    extern int bcm2712_paula_read_page(uint32_t, uint8_t *);
#define CM5_READ_PAGE bcm2712_paula_read_page
#endif
    const int read_ok=CM5_READ_PAGE(address,page_data);
    if (!read_ok) {
        /* Never publish any partial page, including legitimate zero bytes
         * returned by the ordinary bus API on timeout. */
        __atomic_store_n(tail,*tail+1u,__ATOMIC_RELEASE);
        paula_probe_set(PP_CACHE_PENDING,pending_requests());
        paula_probe_flag(PP_FLAG_CACHE_WORKER,0);
        paula_probe_add(PP_CACHE_STALE,1);
        __atomic_store_n(&page_meta[page],expected&~3ULL,__ATOMIC_RELEASE);
        return;
    }
#endif
    for (unsigned i = 0; i < PAULA_MIRROR_PAGE_SIZE; ++i) {
#if defined(CM5_PAULA_CACHE_TEST) || defined(CM5_PAULA_HDMI)
        const uint8_t value=page_data[i];
#else
        const uint8_t value = (uint8_t)PHYSICAL_READ(address + i);
#endif
        __atomic_store_n(&shadow[address + i], value, __ATOMIC_RELAXED);
#ifdef PAULA_SAMPLE_HISTORY
        __atomic_store_n(&history_base[address+i],value,__ATOMIC_RELAXED);
#endif
    }

#ifdef PAULA_EARLY_PREFETCH
    __atomic_store_n(&history_base_ticks[page],mirror_ticks(),__ATOMIC_RELAXED);
#endif
    /* Release the request slot before the page may be queued again. */
    __atomic_store_n(tail,*tail+1u,__ATOMIC_RELEASE);
    paula_probe_set(PP_CACHE_PENDING,pending_requests());
    paula_probe_add(PP_CACHE_FETCHES,1);
    paula_probe_flag(PP_FLAG_CACHE_WORKER,0);

    /* Reserve the count before publication, so an immediate invalidation
     * cannot transiently underflow pages_ready. */
    __atomic_add_fetch(&pages_ready, 1u, __ATOMIC_RELAXED);
    uint64_t compare = expected;
    if (__atomic_compare_exchange_n(&page_meta[page], &compare, expected | 1u,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        paula_probe_set(PP_CACHE_READY,
            __atomic_load_n(&pages_ready,__ATOMIC_RELAXED));
#ifdef PAULA_EARLY_PREFETCH
        if (early) paula_probe_add(PP_EARLY_FETCHES,1);
#endif
        if (__atomic_exchange_n(&page_miss_seen[page],0u,__ATOMIC_RELAXED))
            paula_probe_add(PP_CACHE_MISS_READY,1);
        return;
    }

    __atomic_sub_fetch(&pages_ready, 1u, __ATOMIC_RELAXED);
    paula_probe_set(PP_CACHE_READY,
        __atomic_load_n(&pages_ready,__ATOMIC_RELAXED));
    paula_probe_add(PP_CACHE_STALE,1);
    /* A CPU write changed the generation. Discard the stale snapshot. */
    for (;;) {
        if ((compare & 3u) != 2u) return;
        const uint64_t missing = compare & ~3ULL;
        if (__atomic_compare_exchange_n(&page_meta[page], &compare, missing,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return;
    }
}

/* Keep the lock at the transaction boundary, not inside the page reader:
 * a guest write to a loading page is deliberately not copied into the cache.
 * Releasing before ready publication could therefore lose a PPC write.
 * CPU1 never acquires the bus ticket. The CM5 PPC startup/read restrictions
 * remain in force; this prepares the cache for a later coexistence stage. */
#if defined(CM5_PAULA_HDMI) && !defined(PAULA_MIRROR_HOST_TEST)
#include "globals.h"
#include "ps_bus_lock.h"
#define SERVICE_PPC_ENABLED() (globals.ppc_enable)
#define SERVICE_BUS_LOCK() ps_bus_lock()
#define SERVICE_BUS_UNLOCK() ps_bus_unlock()
#elif defined(CM5_PAULA_HDMI) && defined(PAULA_PPC_LOCK_HOST_TEST)
extern int paula_host_ppc_enabled(void);
extern void paula_host_bus_lock(void);
extern void paula_host_bus_unlock(void);
#define SERVICE_PPC_ENABLED() paula_host_ppc_enabled()
#define SERVICE_BUS_LOCK() paula_host_bus_lock()
#define SERVICE_BUS_UNLOCK() paula_host_bus_unlock()
#endif

void paula_mirror_service(void)
{
#ifdef SERVICE_PPC_ENABLED
    if (SERVICE_PPC_ENABLED()) {
        if (!paula_mirror_service_pending()) return;
        SERVICE_BUS_LOCK();
        /* Recheck pending after acquiring; one page maximum. Every return
         * from the inner transaction comes through the same unlock. */
        paula_mirror_service_one();
        SERVICE_BUS_UNLOCK();
        return;
    }
#endif
    paula_mirror_service_one();
}
