#ifndef FENESTRA_Z63_ITEM51_RUNTIME_H
#define FENESTRA_Z63_ITEM51_RUNTIME_H

#include <stdint.h>

struct FxZ63PortState;

int fx_z63_item51_apply_log_type(struct FxZ63PortState *port, uint32_t type);
int fx_z63_item51_log_restore(struct FxZ63PortState *port);

#endif
