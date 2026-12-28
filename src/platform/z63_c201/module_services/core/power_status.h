/* camera.power.status: the part that knows no camera. */
#ifndef FENESTRA_SERVICES_POWER_STATUS_H
#define FENESTRA_SERVICES_POWER_STATUS_H
#include "fenestra_services.h"
#include "../port_abi/port_power_status.h"

typedef struct { uint32_t source, percent, exhausted; } PowerReading;

/* what the camera's Port provides */
void power_status_read(PowerReading *out);

/* the service; `user` is the binding's token, never 0 */
FxResult power_status_attach(uint64_t user);
void power_status_detach(uint64_t user);
void power_status_stop(void);
FxResult power_status_call(uint64_t user, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);

/* 1: do not begin this write. Counts it. */
enum { POWER_WRITE_FILE, POWER_WRITE_SETTINGS };
int power_status_refuses(uint32_t kind);
uint32_t power_status_holds(void); /* Observe current holds without counting a refused write. */
#endif
