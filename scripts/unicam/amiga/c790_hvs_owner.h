/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Read-only candidate observation of VideoCore.card VC7 display-list
 * selection. Offsets and fixed list indices follow upstream src/vc7.h
 * and VC7_SetSwitch/VC7_InitHVS. This is not capture authorization.
 */
#ifndef C790_HVS_OWNER_H
#define C790_HVS_OWNER_H
#include <stdint.h>
#define C790_HVS_BASE 0xf4580000u
#define C790_HVS_RTG_HEAD 0x200u
#define C790_HVS_BLANK_HEAD 0x280u
enum c790_hvs_owner { C790_HVS_UNKNOWN, C790_HVS_RTG, C790_HVS_BLANK };
struct c790_hvs_sample {
    uint32_t version,head,word,head_after;
    unsigned owner;
};
typedef struct c790_hvs_sample (*c790_hvs_sample_fn)(void);

/* All addresses are constant or chosen from a fixed stepping-specific
 * allowlist. Do not follow an unknown head into display-list RAM. */
static inline struct c790_hvs_sample c790_hvs_read(
    uint32_t (*read)(uint32_t),uint32_t expected_version)
{
    struct c790_hvs_sample s={0};
    if(!read) return s;
    s.version=read(C790_HVS_BASE);
    if(s.version!=expected_version) return s;
    const unsigned step=s.version&0xffu;
    if(step!=0x53u && step!=0x54u) return s;
    const uint32_t headreg=C790_HVS_BASE+(step==0x54u?0x110u:0x3cu);
    s.head=read(headreg);
    if(s.head==C790_HVS_RTG_HEAD)
        s.word=read(C790_HVS_BASE+0x4800u);
    else if(s.head==C790_HVS_BLANK_HEAD)
        s.word=read(C790_HVS_BASE+0x4a00u);
    s.head_after=read(headreg);
    if(s.head!=s.head_after) return s;
    if(s.head==C790_HVS_RTG_HEAD && (s.word&0xc0000000u)==0x40000000u)
        s.owner=C790_HVS_RTG;
    if(s.head==C790_HVS_BLANK_HEAD && s.word==0x80000000u)
        s.owner=C790_HVS_BLANK;
    return s;
}

static inline const char *c790_hvs_name(unsigned owner)
{
    return owner==C790_HVS_RTG?"RTG":owner==C790_HVS_BLANK?"blank":"unknown";
}
#endif
