#ifndef FENESTRA_Z63_SDK_OPENGATE_H
#define FENESTRA_Z63_SDK_OPENGATE_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

/*
 * z63.opengate Port-internal service wrappers. Plugins only pass and receive
 * numeric values: a file-type code, a plan kind, a frame rate code, a width
 * and a height. The stock rate row and the sample-description object stay
 * behind the Port's own routes; no address crosses this header.
 */
struct FxZ63PortState;

/* (a) file-type allow check: 1 only when the type is an Open Gate type, the
 * switch is on for it and the rate policy admits the kind/rate pair. */
int z63_svc_opengate_file_allowed(struct FxZ63PortState *port, uint32_t file_type,
                                  uint32_t kind, uint32_t rate);
/* (b) ProRes bitrate row: the stock bps scaled from the stock 16:9 height to
 * the full-height frame of the same plan; unchanged bps when the plan is not
 * a known ProRes Open Gate row. */
uint64_t z63_svc_opengate_prores_row_bps(struct FxZ63PortState *port, uint32_t file_type,
                                         uint32_t kind, uint64_t stock_bps);
/* (c) recording height: the full-height frame written for file_type/kind, or
 * 0 when the pair is not an Open Gate plan. */
uint32_t z63_svc_opengate_record_height(struct FxZ63PortState *port, uint32_t file_type,
                                        uint32_t kind);
/* (d) the existing N-RAW Open Gate interface: choose/clear a frame-size row
 * under the same guards the menu uses (switch on, not recording). */
FxResult z63_svc_opengate_select(struct FxZ63PortState *port, uint32_t file_type,
                                 uint32_t kind, uint32_t rate);
FxResult z63_svc_opengate_clear(struct FxZ63PortState *port);
FxResult z63_svc_opengate_status(struct FxZ63PortState *port, uint32_t file_type,
                                 FxZ63OpenGateStatus *status);

#endif
