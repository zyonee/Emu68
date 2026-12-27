/* AI-assisted local BCM2712 bring-up diagnostic; no guest or bus access. */
#ifndef CM5_BOOT_TRACE_H
#define CM5_BOOT_TRACE_H

#define CM5_TRACE_ROWS 23u
#define CM5_TRACE_COLS 78u
#define CM5_TRACE_LINES 256u

struct cm5_trace_cursor {
    unsigned line;
    unsigned col;
};

typedef void (*cm5_trace_clear_fn)(void *, unsigned);
typedef void (*cm5_trace_glyph_fn)(void *, unsigned, unsigned, char);

/* Row zero is a permanent heading; numbered rows form a circular log.
 * Only printable ASCII reaches the existing Topaz glyph renderer. */
static inline void cm5_trace_putc(struct cm5_trace_cursor *s, char ch,
                                  cm5_trace_clear_fn clear,
                                  cm5_trace_glyph_fn glyph, void *ctx)
{
    if (ch == '\n') {
        s->col = 0;
        return;
    }
    if (ch == '\r' || ch == '\0')
        return;
    if ((unsigned char)ch < 32u || (unsigned char)ch > 126u)
        ch = '?';
    if (!s->col) {
        if (s->line >= CM5_TRACE_LINES)
            return;
        ++s->line;
        unsigned row = 1u + (s->line - 1u) % CM5_TRACE_ROWS;
        clear(ctx, row);
        unsigned n = s->line;
        for (unsigned i = 4; i > 0; --i) {
            glyph(ctx, row, i - 1, (char)('0' + n % 10u));
            n /= 10u;
        }
        glyph(ctx, row, 4, ' ');
        s->col = 5u;
    }
    glyph(ctx, 1u + (s->line - 1u) % CM5_TRACE_ROWS, s->col++, ch);
    if (s->col == CM5_TRACE_COLS)
        s->col = 0;
}
#endif
