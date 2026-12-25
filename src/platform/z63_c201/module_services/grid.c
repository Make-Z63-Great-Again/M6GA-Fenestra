/* camera.display.grid v1 on Nikon Z6III C2.01; service logic is src/services/grid.c.
 *
 * Two verified C2.01 property-getter call sites:
 *   0x404388bc  bl 0x403ffcd0
 *   0x40438eac  bl 0x403ffcd0 */
#include "services.h"
#include "firmware.h"
#include "services/grid.h"

#define SITE0      UINT64_C(0x404388bc)
#define STOCK0     UINT32_C(0x97ff1d05)
#define SITE1      UINT64_C(0x40438eac)
#define STOCK1     UINT32_C(0x97ff1b89)
#define MODE_ADDR  UINT64_C(0xa0343bdb0)
#define PHOTO_PROP UINT32_C(0x2001801)
#define VIDEO_PROP UINT32_C(0x2001869)

extern uint32_t fx_z63_grid_stock_property(uint32_t id);

uint32_t fx_grid_place(void)
{
    const uint32_t a = fw_route(SITE0, STOCK0);
    const uint32_t b = fw_route(SITE1, STOCK1);
    return a ? a : b;
}

uint32_t fx_z63_grid_property(uint32_t id)
{
    if (!fx_z63_service_master_allowed()) return fx_z63_grid_stock_property(id);
    const uint32_t mode = FW_AT(uint8_t, MODE_ADDR) != 0u ? 1u : 0u;
    const uint32_t want_prop = mode ? VIDEO_PROP : PHOTO_PROP;
    uint32_t val = 0u;
    if (id == want_prop && fx_grid_override(mode, &val)) return val;
    return fx_z63_grid_stock_property(id);
}

const FxZ63ModuleService fx_z63_grid_service = {.call = fx_grid_call, .stop = fx_grid_stop};
