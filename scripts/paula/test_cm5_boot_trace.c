/* AI-assisted regression test for the bounded splash text cursor. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/bcm2712/boot_trace.h"

struct screen {
    char rows[CM5_TRACE_ROWS + 1][CM5_TRACE_COLS];
    unsigned clears;
    unsigned glyphs;
};

static void clear(void *ctx, unsigned row)
{
    struct screen *s = ctx;
    assert(row >= 1u && row <= CM5_TRACE_ROWS);
    memset(s->rows[row], ' ', CM5_TRACE_COLS);
    ++s->clears;
}

static void glyph(void *ctx, unsigned row, unsigned col, char ch)
{
    struct screen *s = ctx;
    assert(row >= 1u && row <= CM5_TRACE_ROWS && col < CM5_TRACE_COLS);
    assert(ch >= 32 && ch <= 126);
    s->rows[row][col] = ch;
    ++s->glyphs;
}

int main(void)
{
    struct cm5_trace_cursor cursor = {0};
    struct screen s = {0};
    cm5_trace_putc(&cursor, '\n', clear, glyph, &s);
    cm5_trace_putc(&cursor, '\r', clear, glyph, &s);
    assert(!s.clears && !s.glyphs);
    cm5_trace_putc(&cursor, 'A', clear, glyph, &s);
    cm5_trace_putc(&cursor, (char)0xff, clear, glyph, &s);
    assert(!memcmp(s.rows[1], "0001 A?", 7));
    for (unsigned i = 7; i < CM5_TRACE_COLS; ++i)
        cm5_trace_putc(&cursor, 'X', clear, glyph, &s);
    assert(cursor.line == 1 && cursor.col == 0);
    cm5_trace_putc(&cursor, 'B', clear, glyph, &s);
    assert(!memcmp(s.rows[2], "0002 B", 6));
    for (unsigned i = 3; i <= CM5_TRACE_LINES; ++i) {
        cm5_trace_putc(&cursor, '\n', clear, glyph, &s);
        cm5_trace_putc(&cursor, 'C', clear, glyph, &s);
        assert(cursor.line == i);
    }
    assert(s.clears == CM5_TRACE_LINES);
    assert(!memcmp(s.rows[1u + (CM5_TRACE_LINES - 1u) % CM5_TRACE_ROWS],
                   "0256 C", 6));
    cm5_trace_putc(&cursor, '\n', clear, glyph, &s);
    unsigned total = s.glyphs;
    for (unsigned i = 0; i < 10000; ++i)
        cm5_trace_putc(&cursor, 'Z', clear, glyph, &s);
    assert(s.glyphs == total && s.clears == CM5_TRACE_LINES);
    for (unsigned i = 0; i < CM5_TRACE_COLS; ++i)
        assert(s.rows[0][i] == 0);
    puts("CM5 splash trace: ASCII bounds, wrapping, numbered circular rows and 256-line cap passed");
}
