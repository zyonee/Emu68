/* SPDX-License-Identifier: MIT
 * Stage 8D: portable, buffered PDC1 exporter. AI-generated; see documentation/paula.md.
 * All serialized integers are unsigned big-endian words, PCM signed 24-bit
 * values sign-extended to 32 bits. CRC32 covers header and payload, not trailer.
 */
#ifndef PAULA_CAPTURE_FORMAT_H
#define PAULA_CAPTURE_FORMAT_H
#include "paula_probe.h"
#define PDC_MAGIC 0x50444331u /* PDC1 */
#define PDC_END 0x454e4421u /* END! */
#define PDC_VERSION 1u
#define PDC_HEADER_WORDS 12u
#define PDC_BUFFER_BYTES 4096u
struct pdc_writer {
    void *context;
    int (*write)(void *, const uint8_t *, unsigned); /* full write or false */
    uint8_t buffer[PDC_BUFFER_BYTES];
    unsigned used;
    uint32_t crc, table[256];
};
static inline void pdc_init(struct pdc_writer *w)
{
    w->used=0; w->crc=0xffffffffu;
    for (unsigned i=0;i<256;++i) {
        uint32_t c=i;
        for (unsigned j=0;j<8;++j) c=(c>>1)^((c&1u)?0xedb88320u:0u);
        w->table[i]=c;
    }
}
static inline int pdc_flush(struct pdc_writer *w)
{
    if (w->used && !w->write(w->context,w->buffer,w->used)) return 0;
    w->used=0;
    return 1;
}
static inline int pdc_word(struct pdc_writer *w,uint32_t v,int checksum)
{
    for (unsigned i=0;i<4;++i) {
        uint8_t b=(uint8_t)(v>>(24-8*i));
        w->buffer[w->used++]=b;
        if (checksum) w->crc=(w->crc>>8)^w->table[(w->crc^b)&255u];
    }
    return w->used<PDC_BUFFER_BYTES || pdc_flush(w);
}
static inline int pdc_valid_snapshot(const uint32_t *s)
{
    return s[PP_MAGIC]==PAULA_PROBE_MAGIC && s[PP_VERSION]==PAULA_PROBE_VERSION &&
           s[PP_WORDS]==PAULA_PROBE_WORDS && s[PD_MAGIC]==PD_SIGNATURE;
}
static inline int pdc_begin(struct pdc_writer *w,const uint32_t *before,
                            const uint32_t *after)
{
    if (!pdc_valid_snapshot(before) || !pdc_valid_snapshot(after) ||
        before[PD_CONTROL] || after[PD_CONTROL] ||
        after[PD_COUNT0]>PD_CAPACITY || after[PD_COUNT1]>PD_CAPACITY ||
        after[PD_PCM_COUNT]>PD_PCM_LIMIT ||
        (after[PD_PCM_COUNT] && after[PP_SAMPLE_RATE]!=48000u)) return 0;
    const uint32_t h[PDC_HEADER_WORDS]={PDC_MAGIC,PDC_VERSION,PDC_HEADER_WORDS,
        PAULA_PROBE_WORDS,5,2,24,after[PD_COUNT0],after[PD_COUNT1],
        after[PD_PCM_COUNT],after[PP_SAMPLE_RATE],after[PP_COUNTER_FREQ]};
    pdc_init(w);
    for (unsigned i=0;i<PDC_HEADER_WORDS;++i) if (!pdc_word(w,h[i],1)) return 0;
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i) if (!pdc_word(w,before[i],1)) return 0;
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i) if (!pdc_word(w,after[i],1)) return 0;
    return 1;
}
static inline int pdc_finish(struct pdc_writer *w)
{
    return pdc_word(w,PDC_END,0) && pdc_word(w,w->crc^0xffffffffu,0) && pdc_flush(w);
}
#endif
