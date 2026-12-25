/* Port callbacks for rewritten video rate services (h265_quality, prores_grades). */
#include "fenestra.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "recording_state.h"
#include "h265_quality_port.h"
#include "prores_grades_port.h"
#include "rewrite_port.h"

_Static_assert((int)FX_Z63_RECORDING_IDLE == (int)RWPR_PHASE_IDLE &&
               (int)FX_Z63_RECORDING_PREPARE == (int)RWPR_PHASE_PREPARE &&
               (int)FX_Z63_RECORDING_ACTIVE == (int)RWPR_PHASE_RECORDING &&
               (int)FX_Z63_RECORDING_FINISHING == (int)RWPR_PHASE_FINISHING, "phase numbers");

uint32_t rwhq_port_recording_session(void) { return fx_z63_recording_session(); }
RwprPhase rwpr_port_recording_phase(void) { return (RwprPhase)fx_z63_recording_phase(); }

uint32_t rwhq_port_hook_installed(void)
{
    return fw_route(Z63_RWHQ_COPY_SITE, Z63_RWHQ_COPY_STOCK) == FW_ROUTE_READY ? 1u : 0u;
}
