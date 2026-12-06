/* SPDX-License-Identifier: MIT
 * CPU-observed register event splitting on the existing replay clock.
 * AI-generated Stage 8B; see documentation/paula.md for provenance.
 */
#ifndef EMU68_PAULA_TIMED_FRAME_H
#define EMU68_PAULA_TIMED_FRAME_H
#include "paula_replay.h"
#include "paula_mirror.h"
#include "paula_live.h"

#define PAULA_REPLAY_EVENT_BURST 128u

typedef void (*paula_timed_apply)(void *,const paula_mirror_event *);

static inline int paula_timed_history(uint64_t ticks)
{
#ifdef PAULA_SAMPLE_HISTORY
    return paula_history_advance(ticks);
#else
    (void)ticks;
    return 1;
#endif
}

/* The caller waits for end+latency before entering. Events at end belong
 * to the next frame. Source transitions at an interior boundary precede
 * that boundary's writes. Late-published events apply at the cursor, never
 * rewind history. The caller must reset/recover after a failed frame. */
static inline int paula_timed_frame(uint64_t start,uint64_t end,
                                    void *context,paula_timed_apply apply,
                                    float *left,float *right)
{
    paula_mirror_event event;
    unsigned processed=0;
    int have=paula_mirror_peek(&event);
    uint64_t cursor=start;
    double fraction=0.0;
    int split=0;
    if (!paula_replay_due(end,start) || end==start) return 0;
    /* Keep frame-boundary behaviour identical to the established path. */
    while (have && paula_replay_due(start,event.ticks)) {
        if (processed==PAULA_REPLAY_EVENT_BURST) return 0;
        apply(context,&event); paula_mirror_pop(); ++processed;
        have=paula_mirror_peek(&event);
    }
    if (!paula_timed_history(start)) return 0;
    while (have && !paula_replay_due(event.ticks,end)) {
        if (processed==PAULA_REPLAY_EVENT_BURST) return 0;
        if (!split) { paula_live_frame_begin(); split=1; }
        if (!paula_replay_due(cursor,event.ticks)) {
            const double next=(double)(event.ticks-start)/(double)(end-start);
            paula_live_frame_advance(fraction,next);
            cursor=event.ticks;
            fraction=next;
        }
        /* Same-timestamp writes retain FIFO order. Only advance the sample
         * history to the boundary after earlier source reads have finished. */
        do {
            if (processed==PAULA_REPLAY_EVENT_BURST) return 0;
            apply(context,&event); paula_mirror_pop(); ++processed;
            have=paula_mirror_peek(&event);
        } while (have && paula_replay_due(cursor,event.ticks));
        if (!paula_timed_history(cursor)) return 0;
    }
    if (split) {
        paula_live_frame_advance(fraction,1.0);
        paula_live_frame_finish(left,right);
    } else {
        /* Fast path: no interior event; preserve legacy arithmetic/order. */
        paula_live_render(left,right,1u);
    }
    return 1;
}
#endif
