#ifndef FENESTRA_Z63_C201_PTP_H
#define FENESTRA_Z63_C201_PTP_H
#include "fenestra_native_ptp.h"
#include "port.h"

#define FX_Z63_PTP_DEBUG_BRIDGE 10u

/* 0x2005 is ambiguous on the wire: the stock fallback and the native
 * FX_PTP_CLOSED both produce it. Record which path owned 0x95E0..0x95E3. */
enum {
    FX_Z63_PTP_ROUTE_NONE = 0u,
    FX_Z63_PTP_ROUTE_STOCK = 1u,         /* not ready: original lookup owns it */
    FX_Z63_PTP_ROUTE_NATIVE_CLOSED = 2u, /* native lookup, ptp.enabled == 0 */
    FX_Z63_PTP_ROUTE_NATIVE_OPEN = 3u,   /* native lookup, endpoint enabled */
};

void fx_z63_ptp_init(FxPtp *);
void fx_z63_ptp_probe(FxZ63PortState *);
int fx_z63_ptp_ready(void);
void fx_z63_ptp_poll(void);
const FxNativePtpDescriptor *fx_z63_ptp_lookup(uint32_t opcode);
FxPtp *fx_z63_ptp_state(void);
int fx_z63_ptp_active(void);
#endif
