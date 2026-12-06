/* SPDX-License-Identifier: MIT */
#ifndef EMU68_PAULA_LIVE_H
#define EMU68_PAULA_LIVE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void paula_live_init(void);
void paula_live_analog_configure(unsigned mode);
void paula_live_filter_configure(unsigned mode);
void paula_live_filter_hardware(unsigned on);
/* Return nonzero if this was the internal filter event. */
int paula_live_filter_event(uint32_t address, uint16_t value, unsigned width);
void paula_live_reset(void);
void paula_live_write(uint32_t address, uint16_t value);
void paula_live_mixer_apply(void);
void paula_live_render(float *left, float *right, unsigned frames);
/* Worker only: one begin, consecutive nonempty segments, one finish.
 * A partial frame must be discarded by live_reset before rendering again. */
void paula_live_frame_begin(void);
void paula_live_frame_advance(double begin, double end);
void paula_live_frame_finish(float *left, float *right);
/* Bounded, nonblocking lookahead from the actual DMA playheads. */
void paula_live_prefetch(void);
#ifdef __cplusplus
}
#endif
#endif
