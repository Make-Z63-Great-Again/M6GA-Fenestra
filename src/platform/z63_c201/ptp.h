#ifndef FENESTRA_Z63_C201_PTP_H
#define FENESTRA_Z63_C201_PTP_H
#include "fenestra_native_ptp.h"
#include "port.h"

#define FX_Z63_PTP_DEBUG_BRIDGE 10u

void fx_z63_ptp_init(FxPtp *);
void fx_z63_ptp_probe(FxZ63PortState *);
int fx_z63_ptp_ready(void);
void fx_z63_ptp_poll(void);
FxPtp *fx_z63_ptp_state(void);
int fx_z63_ptp_active(void);
#endif
