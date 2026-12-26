#ifdef FX_Z63_SHUTDOWN_CLEANUP
/* Block-local LOADTIME fields. Warm resume reuses the installed pages. */
#include "../../card_port_timing.h"
    const FxZ63InstallTiming *cold = s->warm_count || !hz ? 0 : fx_z63_install_timing(s->loader_start);
    if (s->warm_count) {
        put(t, "early=warm");
    } else if (!cold) {
        put(t, "early=unavailable");
    } else {
        field(t, "install_uptime_ms=", ms(cold->install, hz));
        field(t, " pre_claim_ms=", ms(cold->claim - cold->install, hz));
        field(t, " claim_ms=", ms(cold->claimed - cold->claim, hz));
        field(t, " routes_ms=", ms(cold->routes - cold->claimed, hz));
        field(t, " attach_uptime_ms=", ms(cold->attach, hz));
        field(t, " attach_to_loader_ms=", ms(s->loader_start - cold->attach, hz));
    }
    put(t, "\r\n");
#endif
