/* camera.video.desqueeze: one plugin publishes the rows the monitor should
 * show; losing the plugin returns the monitor to stock. */
#include "z63_desqueeze.h"

#include "../desqueeze_hook.h"
#include "fenestra_memory.h"

static _Atomic uint32_t s_lock;
static uint64_t s_lease;

FxResult z63_svc_desqueeze_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                    uint64_t *cookie, const FxServiceRequest *request,
                                    FxServiceReply *reply)
{
    if (!owner || !token || !cookie) return FX_ARGUMENT;
    if (atomic_exchange_explicit(&s_lock, 1u, memory_order_acquire)) return FX_BUSY;
    FxResult result = FX_OK;
    const int mine = s_lease == token && *cookie == token;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie || s_lease) {
            result = FX_BUSY;
        } else {
            s_lease = token;
            *cookie = token;
        }
    } else if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (mine) {
            fx_z63_desq_set_rows(0u);
            s_lease = 0u;
            *cookie = 0u;
        }
    } else if (op != FX_RESOURCE_CALL || !request || !reply) {
        result = FX_ARGUMENT;
    } else if (!mine) {
        result = FX_STALE;
    } else if (request->arg[3]) {
        result = FX_ARGUMENT;
    } else if (request->arg[2] == FX_Z63_DESQUEEZE_SET && request->bytes == 4u) {
        uint32_t rows;
        memcpy(&rows, request->data, sizeof(rows));
        result = fx_z63_desq_rows_valid(rows) ? FX_OK : FX_ARGUMENT;
        if (result == FX_OK) fx_z63_desq_set_rows(rows);
    } else if (request->arg[2] == FX_Z63_DESQUEEZE_CLEAR && !request->bytes) {
        fx_z63_desq_set_rows(0u);
    } else {
        result = FX_ARGUMENT;
    }
    if (reply) reply->bytes = 0u;
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
    return result;
}
