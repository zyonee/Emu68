/* CM5-P5.1: actual bounded PPC acknowledgement polling with mock clock. */
#include <assert.h>
#include <stdio.h>
#include "ppc_reset_pause.h"

static uint64_t now, elapsed, ack_at, exit_at;
static uint64_t ticks(void) { return now; }
static bool paused(void) { return elapsed>=ack_at; }
static bool running(void) { return elapsed<exit_at; }
static void relax(void) { ++now; ++elapsed; }

static enum ppc_reset_pause_result run(uint64_t start, uint64_t limit,
                                      uint64_t exit, uint64_t ack)
{
    now=start; elapsed=0; exit_at=exit; ack_at=ack;
    return ppc_reset_wait(limit,ticks,paused,running,relax);
}
int main(void)
{
    assert(run(0,200,40,50)==PPC_RESET_ACK && elapsed==50);
    assert(run(0,200,100,800)==PPC_RESET_TIMEOUT_CLEANUP && elapsed==200);
    assert(run(0,5000,100,800)==PPC_RESET_ACK && elapsed==800);
    assert(run(0,5000,UINT64_MAX,UINT64_MAX)==PPC_RESET_TIMEOUT_RUNNING &&
           elapsed==5000);
    assert(run(0,5000,50,5001)==PPC_RESET_TIMEOUT_CLEANUP && elapsed==5000);
    assert(run(UINT64_MAX-30,200,25,100)==PPC_RESET_ACK && elapsed==100);
    assert(run(UINT64_MAX-30,200,25,UINT64_MAX)==PPC_RESET_TIMEOUT_CLEANUP &&
           elapsed==200);
    puts("CM5-P5.1: bounded PPC polling, slow cleanup, missing ACK, running/cleanup timeout and timer wrap passed");
}
