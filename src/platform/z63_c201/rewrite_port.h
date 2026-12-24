#ifndef FX_Z63_REWRITE_PORT_H
#define FX_Z63_REWRITE_PORT_H
#include "fenestra_weak.h"

/* 1 while View Assist shows the user's LUT instead of a Log curve's table. */
int fx_z63_rewrite_user_lut_shown(void);

/* module_services/video_rates.c. The tick comes from the settings worker; shutdown is before the routes go. */
FX_WEAK_DECL(void, fx_z63_rewrite_tick, (void));
FX_WEAK_DECL(void, fx_z63_rewrite_shutdown, (void));
#endif
