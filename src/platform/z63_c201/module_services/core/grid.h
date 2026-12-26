/* camera.display.grid v1 (port_grid.h), camera-agnostic part. */
#ifndef FENESTRA_GRID_SERVICE_H
#define FENESTRA_GRID_SERVICE_H
#include "fenestra_platform.h"
#include "port_grid.h"

int fx_grid_override(uint32_t mode, uint32_t *out_value);
int fx_grid_is_extension(uint32_t mode, uint32_t value);
void fx_grid_select_from_menu(uint32_t mode, uint32_t value);
FxResult fx_grid_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_grid_stop(void);

/* From the Port. */
uint32_t fx_grid_place(void);
int fx_grid_set_unlock(int enable);
int fx_grid_is_unlocked(void);
uint32_t fx_grid_read_stock(uint32_t mode);

#endif
