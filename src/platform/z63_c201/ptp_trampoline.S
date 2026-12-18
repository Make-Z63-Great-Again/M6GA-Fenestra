/* C2.01 stock instruction windows materialized from the verified EG. */
.text
.global fx_z63_ptp_original_lookup
.type fx_z63_ptp_original_lookup,%function
fx_z63_ptp_original_lookup:
#include "fx_z63_ptp_original_lookup.inc"
    b FX_Z63_PTP_LOOKUP_RESUME
.global fx_z63_ptp_original_session
.type fx_z63_ptp_original_session,%function
fx_z63_ptp_original_session:
#include "fx_z63_ptp_original_session.inc"
    b FX_Z63_PTP_SESSION_RESUME
.global fx_z63_ptp_original_operations
.type fx_z63_ptp_original_operations,%function
fx_z63_ptp_original_operations:
#include "fx_z63_ptp_original_operations.inc"
    b FX_Z63_PTP_OPERATIONS_RESUME
