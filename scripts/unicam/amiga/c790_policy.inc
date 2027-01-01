/* SPDX-License-Identifier: MIT
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * Controlled dry-run. Only the private PAL screen can request native;
 * no capture, HDMI/HVS switching, bridge programming or RTG driver hooks. */
#include "c790_switch_policy.h"
#include "c790_hvs_owner.h"
#define POLICY_PHASES 5u
#define POLICY_RECORDS 300u
#define POLICY_LIMIT_SECONDS 40u
#define POLICY_POLL_CAP 1500u
struct policy_record {
    struct c790_link_sample link;
    struct c790_hvs_sample before,after;
    uint32_t start,end;
    unsigned phase,front,stable,ready,run,baseline,owner_stable;
};
struct policy_stats {
    struct policy_record *record;
    unsigned used,polls,complete,ready_phases,baseline_phases,on,off,unlocked,moved;
    uint32_t rate,elapsed,max_read,first_ready[POLICY_PHASES];
    unsigned owner_polls[3],owner_changes,failed_phases;
    struct c790_clock_sample zero,last;
    struct c790_switch_policy gate;
};
static int policy_time(struct policy_stats *s,settle_clock_fn clock,int advance)
{
    struct c790_clock_sample t=clock();
    uint32_t delta;
    if(!c790_settle_delta(s->last,t,s->rate,&delta) || (advance&&!delta) ||
       !c790_settle_delta(s->zero,t,s->rate,&s->elapsed))
        return 0;
    s->last=t;
    return s->elapsed<s->rate*POLICY_LIMIT_SECONDS;
}
static void policy_edge(struct policy_stats *s,unsigned prior)
{
    if(prior!=s->gate.ready) {
        if(s->gate.ready) ++s->on;
        else ++s->off;
    }
}
static void policy_front(struct policy_stats *s,int native)
{
    const unsigned prior=s->gate.ready;
    c790_switch_front(&s->gate,native,s->elapsed,s->rate);
    policy_edge(s,prior);
}
/* All API calls outside LockIBase. Only pointer identity of known owned
 * screens is observed. Use real elapsed holds instead of DOS tick counts. */
static unsigned policy_run(struct Screen *wb,struct Screen *pal,
    struct policy_stats *s,c790_link_sample_fn link,settle_clock_fn clock,
    c790_hvs_sample_fn hvs)
{
    s->zero=s->last=clock();s->rate=s->zero.rate;
    if(s->rate<1000u || s->rate>UINT32_MAX/600u) return 8;
    unsigned previous_owner=C790_HVS_UNKNOWN,previous_baseline=0;
    for(unsigned phase=0;phase<POLICY_PHASES;++phase) {
        const unsigned goal=(phase&1)?FRONT_PAL:FRONT_WB;
        const uint32_t hold=(goal==FRONT_PAL?5u:3u)*s->rate;
        policy_front(s,0); /* revoke BEFORE a requested screen change */
        if(phase) ScreenToFront(goal==FRONT_PAL?pal:wb);
        const uint32_t start=s->elapsed;
        unsigned last_front=FRONT_OTHER,seen=0,qualified=0,last_poll=0,base_ok=0;
        struct c790_settle_candidate baseline={0};
        unsigned last_owner=C790_HVS_UNKNOWN;
        for(;;) {
            if(s->polls>=POLICY_POLL_CAP) return 6;
            if(!policy_time(s,clock,0)) return 8;
            ++s->polls;
            const unsigned front=front_sample(wb,pal);
            const struct c790_hvs_sample owner=hvs?hvs():(struct c790_hvs_sample){0};
            const unsigned state=owner.owner<=C790_HVS_BLANK?owner.owner:C790_HVS_UNKNOWN;
            if(hvs) {
                ++s->owner_polls[state];
                if(s->polls>1 && state!=previous_owner) ++s->owner_changes;
                previous_owner=state;
            }
            const int native=goal==FRONT_PAL && front==FRONT_PAL &&
                (!hvs || (previous_baseline && state==C790_HVS_BLANK));
            policy_front(s,native);
            if(hvs && state!=C790_HVS_RTG) {
                baseline.count=0;base_ok=0;
            }
            if(baseline.count && (s->elapsed<baseline.last ||
               s->elapsed-baseline.last>s->rate/2u)) {baseline.count=0;base_ok=0;}
            if(!seen && front==goal) seen=1;
            if(!seen && s->elapsed-start>=s->rate) return 5;
            if(seen && front!=goal) return 5;
            if(!last_poll || front!=last_front || (hvs && state!=last_owner) ||
               s->polls-last_poll>=5u) {
                if(s->used>=POLICY_RECORDS) return 6;
                struct policy_record *r=&s->record[s->used];
                r->phase=phase;r->front=front;r->start=s->elapsed;r->before=owner;
                if(front!=FRONT_OTHER) {
                    if(!link(&r->link)) return 7;
                    r->after=hvs?hvs():(struct c790_hvs_sample){0};
                    r->stable=front==front_sample(wb,pal);
                    if(!policy_time(s,clock,0)) return 8;
                    if(!c790_link_locked(&r->link)) ++s->unlocked;
                    if(!r->stable) ++s->moved;
                }
                r->owner_stable=!hvs || (state!=C790_HVS_UNKNOWN &&
                    state==r->after.owner && owner.version==r->after.version &&
                    owner.head==r->after.head);
                r->end=s->elapsed;
                if(r->end-r->start>s->max_read) s->max_read=r->end-r->start;
                const unsigned prior=s->gate.ready;
                r->ready=c790_switch_sample(&s->gate,&r->link,
                    native && r->stable && r->owner_stable && r->end-r->start<=s->rate/2u,
                    s->elapsed,s->rate);
                policy_edge(s,prior);
                r->run=s->gate.input.count;
                /* The controlled experiment requires real 800-family
                 * baseline evidence before each PAL trip. A stale PAL
                 * signal on the Workbench cannot create a new epoch. */
                base_ok=c790_settle_update(&baseline,&r->link,
                    goal==FRONT_WB && front==FRONT_WB && r->stable &&
                    r->link.width==800u && r->end-r->start<=s->rate/2u &&
                    (!hvs || (state==C790_HVS_RTG && r->owner_stable)),
                    s->elapsed,s->rate);
                r->baseline=base_ok;
                if(r->ready && !qualified) {
                    qualified=1;s->first_ready[phase]=r->end-start;
                }
                ++s->used;last_poll=s->polls;last_front=front;last_owner=state;
                if(!r->stable && front!=FRONT_OTHER) return 5;
            }
            if(s->elapsed-start>=hold) {
                if(!seen) return 9;
                if((goal==FRONT_PAL && (!qualified || !s->gate.ready)) ||
                   (goal==FRONT_WB && !base_ok)) {
                    if(!hvs) return 9;
                    ++s->failed_phases;
                }
                /* In SCREENOWNER a classification failure is diagnostic:
                 * continue observing the remaining controlled phases, but
                 * never qualify PAL without the preceding RTG baseline. */
                if(goal==FRONT_WB) previous_baseline=base_ok;
                if(base_ok) ++s->baseline_phases;
                if(qualified) ++s->ready_phases;
                ++s->complete;
                break;
            }
            Delay(1);
            if(!policy_time(s,clock,1)) return 8;
        }
    }
    return s->failed_phases?9:0;
}
static int screen_policy_run(c790_link_sample_fn link,settle_clock_fn clock,
    c790_hvs_sample_fn hvs)
{
    struct Screen *wb=NULL,*pal=NULL;
    struct policy_stats s={0};
    ULONG wmode=INVALID_ID,pmode=INVALID_ID;
    unsigned stage=1;
    if(!link || !clock) return 20;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",39);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",39);
    cgx=OpenLibrary("cybergraphics.library",41);
    if(!IntuitionBase || !GfxBase || !cgx) goto out;
    stage=2;
    wb=LockPubScreen("Workbench");
    if(!wb || !wb->RastPort.BitMap || front_sample(wb,NULL)!=FRONT_WB ||
       !cgx_attr(wb->RastPort.BitMap,0x80000008u)) goto out;
    wmode=GetVPModeID(&wb->ViewPort);
    if(wmode==(ULONG)INVALID_ID) goto out;
    stage=3;
    pal=OpenScreenTags(NULL,SA_Type,CUSTOMSCREEN,SA_Behind,TRUE,
        SA_DisplayID,(ULONG)(PAL_MONITOR_ID|HIRES_KEY),SA_Width,640,
        SA_Height,256,SA_Depth,3,SA_Quiet,TRUE,SA_ShowTitle,FALSE,TAG_DONE);
    if(!pal) goto out;
    stage=4;
    pmode=GetVPModeID(&pal->ViewPort);
    if(pmode!=(PAL_MONITOR_ID|HIRES_KEY) || !pal->RastPort.BitMap ||
       cgx_attr(pal->RastPort.BitMap,0x80000008u)) goto out;
    for(unsigned i=0;i<8;++i) {
        SetRGB4(&pal->ViewPort,i,(i&2)?0:15,(i&4)?0:15,(i&1)?0:15);
        SetAPen(&pal->RastPort,i);
        RectFill(&pal->RastPort,80*i,0,80*i+79,255);
    }
    WaitBlit();
    stage=6;
    s.record=calloc(POLICY_RECORDS,sizeof *s.record);
    if(!s.record) goto out;
    stage=policy_run(wb,pal,&s,link,clock,hvs);
out:
    policy_front(&s,0);
    if(pal) {
        if(front_sample(wb,pal)==FRONT_PAL) ScreenToFront(wb);
        if(!CloseScreen(pal)) stage=10;
    }
    if(wb) UnlockPubScreen("Workbench",wb);
    if(cgx) CloseLibrary(cgx);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    cgx=NULL;GfxBase=NULL;IntuitionBase=NULL;
    printf("%s result=%u WB=%08lx PAL=%08lx phases=%u/5 ready_phases=%u baseline_phases=%u on=%u off=%u samples=%u polls=%u unlocked=%u moved=%u elapsed_ms=%lu max_read_ms=%lu ready=%u\n",
           hvs?"SCREENOWNER":"SCREENPOLICY",stage,(unsigned long)wmode,(unsigned long)pmode,s.complete,s.ready_phases,s.baseline_phases,
           s.on,s.off,s.used,s.polls,s.unlocked,s.moved,
           settle_ms(s.elapsed,s.rate),settle_ms(s.max_read,s.rate),s.gate.ready);
    if(hvs)
        printf("HVS polls_unknown=%u polls_rtg=%u polls_blank=%u transitions=%u failed_phases=%u\n",
               s.owner_polls[0],s.owner_polls[1],s.owner_polls[2],s.owner_changes,s.failed_phases);
    for(unsigned phase=0;phase<POLICY_PHASES;++phase)
        printf("PHASE %u requested=%s first_ready_ms=%lu\n",phase+1,
               phase&1?"PAL":"Workbench",settle_ms(s.first_ready[phase],s.rate));
    for(unsigned i=0;i<s.used;++i) {
        const struct policy_record *r=&s.record[i];
        const struct c790_link_sample *l=&r->link;
        printf("POLICY phase=%u ms=%lu read_ms=%lu front=%s stable=%u locked=%u input=%lux%lu interval=%lu htotal=%lu vraw=%lu sys=%02lx/%02lx run=%u baseline=%u would_show=%u\n",
               r->phase+1,settle_ms(r->start,s.rate),settle_ms(r->end-r->start,s.rate),
               r->front==FRONT_WB?"Workbench":r->front==FRONT_PAL?"PAL":"unknown",
               r->stable,(unsigned)c790_link_locked(l),(unsigned long)l->width,
               (unsigned long)l->height,(unsigned long)l->interval,(unsigned long)l->htotal,
               (unsigned long)l->vraw,(unsigned long)l->first,(unsigned long)l->last,r->run,r->baseline,r->ready);
        if(hvs)
            printf("OWNER phase=%u ms=%lu version=%08lx head=%08lx/%08lx word=%08lx state=%s after_version=%08lx after_head=%08lx/%08lx after_word=%08lx after_state=%s stable=%u\n",
                   r->phase+1,settle_ms(r->start,s.rate),
                   (unsigned long)r->before.version,(unsigned long)r->before.head,
                   (unsigned long)r->before.head_after,(unsigned long)r->before.word,
                   c790_hvs_name(r->before.owner),(unsigned long)r->after.version,
                   (unsigned long)r->after.head,(unsigned long)r->after.head_after,
                   (unsigned long)r->after.word,c790_hvs_name(r->after.owner),r->owner_stable);
    }
    free(s.record);
    return stage?20:0;
}

int c790_screen_policy(c790_link_sample_fn link,settle_clock_fn clock)
{
    return screen_policy_run(link,clock,NULL);
}
int c790_screen_owner(c790_link_sample_fn link,settle_clock_fn clock,
    c790_hvs_sample_fn hvs)
{
    return hvs?screen_policy_run(link,clock,hvs):20;
}
