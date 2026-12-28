/* Independent fork, CM5-P3 opt-in and reset state policy regression. */
#include <assert.h>
#include <stdio.h>
#include "paula_ppc_policy.h"
#include "hdmi_audio_live.h"

int main(void)
{
    assert(cm5_paula_ppc_allowed(false));
    assert(cm5_paula_page_ppc_allowed(false));
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
    assert(cm5_paula_ppc_allowed(true));
#else
    assert(!cm5_paula_ppc_allowed(true));
#endif
#if defined(CM5_PAULA_HDMI) && defined(CM5_PAULA_PPC_EXPERIMENTAL)
    assert(cm5_paula_page_ppc_allowed(true));
#else
    assert(!cm5_paula_page_ppc_allowed(true));
#endif
    for (unsigned ppc=0; ppc<=1; ++ppc) {
        for (unsigned ack=0; ack<=1; ++ack) {
            for (unsigned state=CM5_LIVE_IDLE; state<=CM5_LIVE_STOPPED; ++state) {
                enum cm5_live_reset_action expect =
                    state==CM5_LIVE_RUN ? CM5_RESET_PAUSE : CM5_RESET_IGNORE;
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
                if (ppc && ((state==CM5_LIVE_RUN && !ack) ||
                            state==CM5_LIVE_PAUSE || state==CM5_LIVE_PAUSED))
                    expect = CM5_RESET_DISARM;
#endif
                assert(cm5_live_reset_policy(state,ppc,ack)==expect);
            }
        }
    }
    puts("CM5-P5: cold reset, fresh PPC acknowledgement and no-PPC policy passed");
    return 0;
}
