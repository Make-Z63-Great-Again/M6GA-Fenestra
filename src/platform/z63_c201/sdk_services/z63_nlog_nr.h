#ifndef FENESTRA_Z63_SDK_NLOG_NR_H
#define FENESTRA_Z63_SDK_NLOG_NR_H

#include <stdint.h>
#include "fenestra_platform.h"

struct FxZ63PortState;

/* z63.nlog_nr service: apply/restore through the existing N-Log NR runtime.
 * The runtime keeps the saved stock value and enforces its own feature,
 * record-busy and readback checks. */
FxResult z63_svc_nlog_nr_apply(struct FxZ63PortState *port, uint32_t level);
FxResult z63_svc_nlog_nr_restore(struct FxZ63PortState *port);

#endif
