#ifndef EMU68_PPC_RESET_PAUSE_H
#define EMU68_PPC_RESET_PAUSE_H
#include <stdint.h>
#include <stdbool.h>

enum ppc_reset_pause_result {
    PPC_RESET_ACK, PPC_RESET_NOT_RUNNING, PPC_RESET_NO_CONTEXT,
    PPC_RESET_TIMEOUT_RUNNING, PPC_RESET_TIMEOUT_CLEANUP
};
#ifdef __cplusplus
extern "C" {
#endif
enum ppc_reset_pause_result PPC_PauseForResetBounded(unsigned timeout_ms);
#ifdef __cplusplus
}
#endif

/* Poll a fresh acknowledgement; only a positive acquire from CPU3 grants
 * permission to reset shared state. An observed JIT exit alone is not enough. */
static inline enum ppc_reset_pause_result ppc_reset_wait(
    uint64_t limit, uint64_t (*ticks)(void), bool (*paused)(void),
    bool (*running)(void), void (*relax)(void))
{
    const uint64_t start=ticks();
    while (!paused()) {
        if (ticks()-start >= limit)
            return running() ? PPC_RESET_TIMEOUT_RUNNING : PPC_RESET_TIMEOUT_CLEANUP;
        relax();
    }
    return PPC_RESET_ACK;
}
#endif
