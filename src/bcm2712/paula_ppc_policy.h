#ifndef BCM2712_PAULA_PPC_POLICY_H
#define BCM2712_PAULA_PPC_POLICY_H
/* Independent fork experiment; default policy remains fail-closed. */
#include <stdbool.h>

static inline bool cm5_paula_ppc_allowed(bool ppc_enabled)
{
#ifdef CM5_PAULA_PPC_EXPERIMENTAL
    (void)ppc_enabled;
    return true;
#else
    return !ppc_enabled;
#endif
}

/* The capture-only diagnostic must never become a concurrent producer test. */
static inline bool cm5_paula_page_ppc_allowed(bool ppc_enabled)
{
#ifdef CM5_PAULA_HDMI
    return cm5_paula_ppc_allowed(ppc_enabled);
#else
    return !ppc_enabled;
#endif
}

#endif
