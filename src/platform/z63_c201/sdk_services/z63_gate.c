#include "z63_gate.h"
#include "../fenestra_gate.h"

#include <stdatomic.h>

int z63_svc_gate_get(FxZ63PortState *port, uint32_t id_code)
{
    return fx_z63_fenestra_gate_feature_enabled(port, id_code);
}

int z63_svc_gate_set(FxZ63PortState *port, uint32_t id_code, int on)
{
    return fx_z63_fenestra_gate_set_feature(port, id_code, on);
}

int z63_svc_gate_persist(FxZ63PortState *port)
{
    if (!port)
        return Z63_GATE_ERR_INVALID;
    /* GATE.CFG lives on the card: persisting before APP_READY would do
     * card I/O during early boot, which is forbidden without exception. */
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return Z63_GATE_ERR_STATE;
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    const z63_fenestra_adapter_t *adapter = &port->fenestra_adapter;
    if (!adapter->initialized || !adapter->host.state_save)
        return Z63_GATE_ERR_STORE;
    int rc = adapter->host.state_save(adapter->host.ctx,
                                      adapter->gate.master_on,
                                      adapter->gate.enabled_mask);
    return rc < 0 ? Z63_GATE_ERR_STORE : Z63_GATE_OK;
}

int z63_svc_gate_restore_factory(FxZ63PortState *port)
{
    return fx_z63_fenestra_gate_restore_factory(port);
}
