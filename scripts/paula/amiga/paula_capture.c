/* SPDX-License-Identifier: MIT
 * AI-generated Stage 8D buffered guest capture utility. Shell only.
 * Uses the existing probe ABI; no additional firmware feature required.
 */
#include <exec/types.h>
#include <exec/semaphores.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include "paula_host.h"
#include "capture_format.h"
#define PROBE ((volatile uint32_t *)PAULA_PROBE_BASE)
static const char version[] __attribute__((used))="\0$VER: PaulaCapture 2.0 (6.12.2026)";
static struct pdc_writer writer;
static struct SignalSemaphore capture_lock;
static char lock_name[]="zyonee.PaulaCapture.8D";
/* Serialize new exporters through capture AND export; older utilities do
 * not cooperate, so their concurrent use is expressly unsupported. */
static int claim_capture(void)
{
    int claimed=0;
    InitSemaphore(&capture_lock);
    capture_lock.ss_Link.ln_Name=lock_name;
    Forbid();
    if (!FindSemaphore(lock_name)) { AddSemaphore(&capture_lock); claimed=1; }
    Permit();
    return claimed;
}
static uint32_t before[PAULA_PROBE_WORDS],after[PAULA_PROBE_WORDS];
static int interrupted(void)
{
    return (SetSignal(0,SIGBREAKF_CTRL_C)&SIGBREAKF_CTRL_C)!=0;
}
static int write_chunk(void *context,const uint8_t *p,unsigned n)
{
    BPTR file=*(BPTR *)context;
    /* A short write is a failed capture, never a successful truncated file. */
    return !interrupted() && Write(file,(APTR)p,(LONG)n)==(LONG)n;
}
static void snapshot(uint32_t *s)
{
    for (unsigned i=0;i<PAULA_PROBE_WORDS;++i) s[i]=PROBE[i];
}
static int compatible(void)
{
    if (!host_advertises_mixer()) return 0;
    return PROBE[PP_MAGIC]==PAULA_PROBE_MAGIC &&
           PROBE[PP_VERSION]==PAULA_PROBE_VERSION && PROBE[PP_WORDS]==PAULA_PROBE_WORDS &&
           PROBE[PD_MAGIC]==PD_SIGNATURE;
}
static int stable(void)
{
    return !PROBE[PD_CONTROL] && PROBE[PD_COUNT0]==after[PD_COUNT0] &&
        PROBE[PD_COUNT1]==after[PD_COUNT1] && PROBE[PD_LOST0]==after[PD_LOST0] &&
        PROBE[PD_LOST1]==after[PD_LOST1] && PROBE[PD_PCM_COUNT]==after[PD_PCM_COUNT];
}
static int export_data(void)
{
    if (!pdc_begin(&writer,before,after)) return 0;
    for (unsigned stream=0;stream<2;++stream) {
        for (uint32_t i=0;i<5u*after[PD_COUNT0+stream];++i) {
            PROBE[PD_SELECT]=((uint32_t)stream<<31)|i;
            if (!pdc_word(&writer,PROBE[PD_DATA],1)) return 0;
        }
    }
    for (uint32_t i=0;i<2u*after[PD_PCM_COUNT];++i) {
        PROBE[PD_PCM_SELECT]=i;
        uint32_t v=PROBE[PD_PCM_DATA];
        if (v>0x007fffffu && v<0xff800000u) return 0;
        if (!pdc_word(&writer,v,1)) return 0;
    }
    return stable() && !interrupted() && pdc_finish(&writer);
}
int main(void)
{
    LONG args[2]={0,0};
    struct RDArgs *rd=ReadArgs("FILE/A,SECONDS/N",args,NULL);
    if (!rd) { PrintFault(IoErr(),"PaulaCapture"); return 20; }
    const char *path=(const char *)args[0];
    LONG seconds=args[1]?*(LONG *)args[1]:10;
    BPTR file=0,existing=0;
    int rc=20,started=0,claimed=0;
    if (seconds<1 || seconds>60) { puts("SECONDS must be 1..60."); goto done; }
    if (!compatible()) { puts("Requires Paula HDMI 8C.1 or later with PAULA_DIAGNOSTICS=ON."); goto done; }
    if (!(PROBE[PP_FLAGS]&PP_FLAG_RENDERING)) { puts("Paula HDMI renderer is not running."); goto done; }
    if (!(claimed=claim_capture())) { puts("Another PaulaCapture is running."); goto done; }
    /* Do not overwrite an existing capture, including one made by old tools. */
    existing=Lock((STRPTR)path,ACCESS_READ);
    if (existing) { UnLock(existing); puts("Output already exists; choose a new filename."); goto done; }
    /* An explicit named file keeps status text out of the binary stream. */
    if (PROBE[PD_CONTROL]) { puts("A diagnostic trace is already running."); goto done; }
    printf("Recording for %ld seconds (Ctrl-C cancels).\n",(long)seconds);
    Forbid();
    if (!PROBE[PD_CONTROL]) {
        snapshot(before);
        PROBE[PD_CONTROL]=1;
        started=PROBE[PD_CONTROL]!=0;
    }
    Permit();
    if (!started) { puts("Could not start capture."); goto done; }
    for (LONG i=0;i<seconds*5;++i) {
        Delay(10);
        if (interrupted()) { puts("Capture cancelled."); goto done; }
    }
    PROBE[PD_CONTROL]=0; started=0;
    snapshot(after);
    printf("Exporting %lu + %lu trace records, %lu PCM frames...\n",
        (unsigned long)after[PD_COUNT0],(unsigned long)after[PD_COUNT1],
        (unsigned long)after[PD_PCM_COUNT]);
    /* Check again before creating the file. No atomic exclusive-create in
     * the classic DOS API; callers must use a unique regular file path. */
    existing=Lock((STRPTR)path,ACCESS_READ);
    if (existing) { UnLock(existing); puts("Output already exists."); goto done; }
    file=Open((STRPTR)path,MODE_NEWFILE);
    if (!file) { PrintFault(IoErr(),"PaulaCapture"); goto done; }
    writer.context=&file; writer.write=write_chunk;
    if (!export_data()) { puts("Export failed or cancelled; output is incomplete."); goto done; }
    if (!Close(file)) { file=0; puts("Output close failed; verify or discard file."); goto done; }
    file=0; rc=0;
    printf("Capture complete: %s\n",path);
    printf("Lost trace records: %lu / %lu. PCM capacity: %u frames.\n",
        (unsigned long)after[PD_LOST0],(unsigned long)after[PD_LOST1],PD_PCM_LIMIT);
    if (after[PD_PCM_COUNT]==PD_PCM_LIMIT) puts("PCM reached its five-second capacity.");
done:
    if (started) PROBE[PD_CONTROL]=0;
    if (file) Close(file);
    if (claimed) RemSemaphore(&capture_lock);
    FreeArgs(rd);
    return rc;
}
