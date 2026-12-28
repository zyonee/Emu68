/* Independent fork: CM5 guest reset transaction (also compiled by host tests).
 * CPU0 is the only reset caller. PPC acknowledgement must be fresh and CPU3
 * must remain parked until reset_end returns; CPU1 acknowledges only after
 * releasing renderer/cache references and closing its PCM session. */
static void cm5_reset_fail(void)
{
    if (globals.ppc_enable) cm5_boot_flag(CM5_BF_RESET_DISARM);
    cm5_live_disarm();
}

void cm5_live_guest_reset_begin(bool ppc_paused)
{
    const enum cm5_live_reset_action action =
        cm5_live_reset_policy(cm5_live_state(),globals.ppc_enable,ppc_paused);
    if (action==CM5_RESET_DISARM) {
        cm5_reset_fail();
        kprintf("[PAULA] PPC reset pause not confirmed; audio disabled until full Emu68 reboot\n");
        return;
    }
    if (action!=CM5_RESET_PAUSE) return;
    if (globals.ppc_enable) cm5_boot_flag(CM5_BF_RESET_PPC_ACK);
    if (!change(CM5_LIVE_RUN,CM5_LIVE_PAUSE)) {
        cm5_reset_fail();
        return;
    }
    cm5_live_signal();
    const uint64_t start=bcm2712_cntpct();
    while (cm5_live_state()==CM5_LIVE_PAUSE &&
           bcm2712_cntpct()-start<bcm2712_cntfrq())
        cm5_reset_yield();
    if (cm5_live_state()!=CM5_LIVE_PAUSED) {
        cm5_reset_fail();
        return;
    }
    if (globals.ppc_enable) cm5_boot_flag(CM5_BF_RESET_AUDIO_ACK);
    paula_cm5_mirror_disable();
}

bool cm5_live_reset_active(void)
{ return cm5_live_state()==CM5_LIVE_RUN; }

bool cm5_live_reset_pending(void)
{ return cm5_live_state()==CM5_LIVE_PAUSED; }

/* After hardware reset and overlay/JIT restoration, before CPU3 resumes.
 * No reset-time allocation. Keep mixer preferences but clear old queues. */
void cm5_live_guest_reset_end(bool ppc_paused, bool link_ready)
{
    if (cm5_live_state()!=CM5_LIVE_PAUSED) return;
    if (globals.ppc_enable && (!ppc_paused || !link_ready)) {
        cm5_reset_fail();
        return;
    }
    if (globals.ppc_enable) cm5_boot_flag(CM5_BF_RESET_LINK_READY);
    paula_cm5_probe_reset_runtime();
    if (!paula_mirror_enable(NULL)) {
        cm5_reset_fail();
        return;
    }
    paula_mirror_cia_seed(0,0); /* CIA reset: input direction, reset-low latch. */
    if (!change(CM5_LIVE_PAUSED,CM5_LIVE_RUN)) {
        cm5_reset_fail();
        return;
    }
    if (globals.ppc_enable) cm5_boot_flag(CM5_BF_RESET_REARMED);
    cm5_live_signal();
}
