/* SPDX-License-Identifier: MIT */
#ifndef EMU68_PAULA_LED_H
#define EMU68_PAULA_LED_H
#include <stdint.h>
/* Canonical CIA-A register addresses and a virtual, internal event address.
 * The latter cannot be mistaken for an AUDx register. */
#define PAULA_CIA_PRA 0xbfe001u
#define PAULA_CIA_DDRA 0xbfe201u
#define PAULA_LED_EVENT 0x01000000u
#define PAULA_LED_AUTO 0u
#define PAULA_LED_OFF 1u
#define PAULA_LED_ON 2u
/* Active-low PA1, with input/high-impedance treated as bypassed.
 * Retain the output latch even while the pin is configured as input. */
static inline unsigned paula_led_enabled(unsigned state)
{
    return (state & 3u)==2u;
}
static inline unsigned paula_led_state(unsigned pra, unsigned ddra)
{
    return ((pra>>1)&1u) | (ddra&2u);
}
static inline unsigned paula_led_write(unsigned state, uint32_t address, unsigned value)
{
    if (address==PAULA_CIA_PRA) return (state&2u)|((value>>1)&1u);
    if (address==PAULA_CIA_DDRA) return (state&1u)|(value&2u);
    return state;
}
#endif
