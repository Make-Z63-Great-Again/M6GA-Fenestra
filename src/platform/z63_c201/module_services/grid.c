#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "grid.h"

#define PHOTO_PROP UINT32_C(0x2001801)
#define VIDEO_PROP UINT32_C(0x2001869)

static uint32_t stock_property(uint32_t id) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_GRID_STOCK_PROPERTY)(id);
#else
    (void)id;
    return 0u;
#endif
}

uint32_t fx_grid_place(void) {
    const uint32_t a = fw_route(Z63_GRID_SITE0, Z63_GRID_STOCK0);
    const uint32_t b = fw_route(Z63_GRID_SITE1, Z63_GRID_STOCK1);
    return a ? a : b;
}

uint32_t fx_z63_grid_property(uint32_t id) {
    if (!fx_z63_service_master_allowed()) return stock_property(id);
    const uint32_t mode = FW_AT(uint8_t, Z63_GRID_MODE_ADDR) != 0u ? 1u : 0u;
    const uint32_t want_prop = mode ? VIDEO_PROP : PHOTO_PROP;
    uint32_t val = 0u;
    if (id == want_prop && fx_grid_override(mode, &val)) return val;
    return stock_property(id);
}

const FxZ63ModuleService fx_z63_grid_service = {.call = fx_grid_call, .stop = fx_grid_stop};
