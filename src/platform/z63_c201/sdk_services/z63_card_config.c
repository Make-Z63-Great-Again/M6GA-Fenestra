#include "z63_card_config.h"
#include "../port.h"
#include "../item51.h"
#include "../item51_runtime.h"
#include "../save_diag.h"
#include "fenestra_weak.h"
#include "../../../card_boot_native.h"
#include "fenestra_text.h"
#include "fenestra_memory.h"

#include <stdatomic.h>

extern int fx_card_port_card_mounted(void);
FX_WEAK_DECL(const char *, fx_z63_worker_owner_id, (const FxPlatformOwner *));

/* A:\FENESTRA\P_<ID>.CFG; the prefix keeps it apart from the Port's own files. */
static int plugin_path(const FxPlatformOwner *owner, char out[64])
{
    static const char prefix[] = "A:\\FENESTRA\\P_", suffix[] = ".CFG";
    const char *id = FX_WEAK_HOOK_PRESENT(fx_z63_worker_owner_id)
        ? fx_z63_worker_owner_id(owner) : 0;
    uint32_t n = 0u, k = 0u;
    if (!id || !id[0])
        return 0;
    for (; prefix[n]; ++n)
        out[n] = prefix[n];
    for (; k < FX_MODULE_ID_BYTES && id[k]; ++k) {
        char c = id[k];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        else if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                   c == '_' || c == '-'))
            return 0;
        out[n++] = c;
    }
    for (k = 0u; k < sizeof(suffix); ++k)
        out[n++] = suffix[k];
    return 1;
}

static FxResult read_record_exact(const char *path, uint8_t out[FX_Z63_CARD_CONFIG_RECORD_BYTES])
{
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0)
        return FX_EMPTY;
    uint32_t total = 0u;
    FxResult result = FX_OK;
    while (total < FX_Z63_CARD_CONFIG_RECORD_BYTES) {
        uint32_t chunk = 0u;
        uint32_t rc = fx_card_boot_read_native(
            0, fd, out + total,
            (uint32_t)(FX_Z63_CARD_CONFIG_RECORD_BYTES - total), &chunk);
        if (rc != 0u) {
            result = FX_IO;
            break;
        }
        if (chunk == 0u)
            break;
        if (chunk > FX_Z63_CARD_CONFIG_RECORD_BYTES - total) {
            result = FX_INTEGRITY;
            break;
        }
        total += chunk;
    }
    uint8_t extra = 0u;
    uint32_t extra_read = 0u;
    uint32_t extra_rc = 0u;
    if (result == FX_OK && total == FX_Z63_CARD_CONFIG_RECORD_BYTES) {
        extra_rc = fx_card_boot_read_native(0, fd, &extra, 1u, &extra_read);
        (void)extra;
    }
    uint32_t closed = fx_card_boot_close(0, fd);
    if (result != FX_OK)
        return result;
    if (extra_rc != 0u || closed != 0u)
        return FX_IO;
    if (total == 0u)
        return FX_EMPTY;
    if (total != FX_Z63_CARD_CONFIG_RECORD_BYTES || extra_read != 0u)
        return FX_INTEGRITY;
    return FX_OK;
}

FxResult z63_svc_card_config_resource(uint32_t op, FxPlatformOwner *owner,
                                      uint64_t token,
                                      const FxServiceRequest *q,
                                      FxServiceReply *a)
{
    (void)token;
    FxZ63PortState *port = fx_z63_port_state();
    if (op == FX_RESOURCE_ATTACH)
        return port && fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
        return FX_OK;
    if (op != FX_RESOURCE_CALL || !owner || !q || !a || q->arg[3] ||
        q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t subop = (uint32_t)q->arg[2];
    if (subop != FX_Z63_CARD_CONFIG_READ && subop != FX_Z63_CARD_CONFIG_WRITE)
        return FX_ARGUMENT;
    if (q->bytes != (uint32_t)sizeof(FxZ63CardConfigRecord))
        return FX_ARGUMENT;
    FxZ63CardConfigRecord request;
    memcpy(&request, q->data, sizeof(request));
    if ((request.path != FX_Z63_CARD_CONFIG_PATH_LUT_CFG &&
         request.path != FX_Z63_CARD_CONFIG_PATH_PLUGIN) ||
        request.step || request.rc)
        return FX_ARGUMENT;
    if (subop == FX_Z63_CARD_CONFIG_WRITE) {
        if (request.bytes != FX_Z63_CARD_CONFIG_RECORD_BYTES)
            return FX_ARGUMENT;
    } else if (request.bytes != 0u) {
        return FX_ARGUMENT;
    }
    if (!port || !fx_z63_port_admits_modules())
        return FX_INTERRUPTED;
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted())
        return FX_TIMEOUT;
    if (fx_z63_item51_record_busy())
        return FX_BUSY;

    char own[64];
    const char *path = FX_Z63_LUT3D_CFG_PATH;
    if (request.path == FX_Z63_CARD_CONFIG_PATH_PLUGIN) {
        if (!plugin_path(owner, own))
            return FX_CAPABILITY;
        path = own;
    }
    FxZ63CardConfigRecord reply;
    memset(&reply, 0, sizeof(reply));
    reply.path = request.path;
    FxResult result;
    if (subop == FX_Z63_CARD_CONFIG_READ) {
        result = read_record_exact(path, reply.record);
        if (result == FX_OK) {
            reply.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
        } else if (result == FX_EMPTY) {
            reply.bytes = 0u;
            reply.step = 1u;
        } else {
            reply.step = 2u;
        }
    } else {
        FxZ63SaveDiag diag;
        memset(&diag, 0, sizeof(diag));
        int stored = fx_z63_cfg_store(path, request.record,
                                      FX_Z63_CARD_CONFIG_RECORD_BYTES, &diag);
        reply.step = diag.step;
        reply.rc = diag.rc;
        reply.bytes = diag.bytes;
        if (stored != 0) {
            result = FX_IO;
        } else {
            uint8_t verify[FX_Z63_CARD_CONFIG_RECORD_BYTES];
            FxResult readback = read_record_exact(path, verify);
            if (readback != FX_OK ||
                memcmp(verify, request.record,
                       FX_Z63_CARD_CONFIG_RECORD_BYTES) != 0) {
                reply.step = 6u;
                result = FX_INTEGRITY;
            } else {
                reply.bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
                memcpy(reply.record, request.record,
                       FX_Z63_CARD_CONFIG_RECORD_BYTES);
                result = FX_OK;
            }
        }
    }
    a->bytes = 0u;
    memcpy(a->data, &reply, sizeof(reply));
    a->bytes = (uint32_t)sizeof(reply);
    return result;
}
